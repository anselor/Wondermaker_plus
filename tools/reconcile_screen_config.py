"""Plan WM+ executable-config updates without replacing machine configuration.

Planning is read-only. Publication is explicit and never restarts services.
The managed include is last, before SAVE_CONFIG, matching the vendor parser's
linear include semantics. Hardware sections and custom macros are never copied
from repository baselines.
"""
import configparser
import glob
import hashlib
import json
import os
import re
from pathlib import Path

import preload_bundle as bundle
import config_factory
from config_publication import (  # noqa: F401  re-exported
    FILENAME, MESH_FILE, DESTINATIONS, RollbackUnconfirmed, _atomic, publish, recover_interrupted, restore)

HEADER = '# WM+ managed screen runtime configuration (v1).\n'
OWNERSHIP = '# WM+ generated option hashes: '
FILE_DIGEST = '# WM+ generated file sha256: '
BLOCK = ('\n# >>> WM+ screen runtime include\n[include ' + FILENAME + ']\n'
         '# <<< WM+ screen runtime include\n')
SAVE_MARKER = b'#*# <---------------------- SAVE_CONFIG ---------------------->'
MESH_HEADER = b'# WM+ transient power-loss recovery mesh v1\n'
MESH_INCLUDE = '[include wmp-plr-mesh-v?.cfg]\n'


def owned_options(section):
    if section in {'filament_switch_sensor filament%d' % n for n in range(4)}:
        return ('runout_gcode', 'insert_gcode', 'pause_on_runout')
    if section.startswith(('gcode_macro ', 'delayed_gcode ')) or section == 'homing_override':
        return ('gcode', 'rename_existing', 'axes')
    if section == 'idle_timeout':
        return ('gcode',)
    return ()


def option_hash(value):
    return hashlib.sha256(value.encode('utf-8')).hexdigest()


def generated_ownership(text):
    """Read per-option provenance; absent/invalid evidence never grants ownership."""
    records = [line[len(OWNERSHIP):] for line in text.splitlines() if line.startswith(OWNERSHIP)]
    if len(records) != 1:
        return None
    try:
        values = json.loads(records[0])
        if not isinstance(values, dict):
            return None
        for options in values.values():
            if not isinstance(options, dict) or any(not isinstance(value, str) or not re.fullmatch('[a-f0-9]{64}', value) for value in options.values()):
                return None
        return values
    except (ValueError, TypeError):
        return None


def generated_digest(text):
    """The whole-file digest WM+ records in its generated file, or None."""
    lines = text.split('\n', 2)
    if len(lines) < 3 or lines[0] + '\n' != HEADER or not lines[1].startswith(FILE_DIGEST):
        return None
    value = lines[1][len(FILE_DIGEST):]
    return value if re.fullmatch('[a-f0-9]{64}', value) else None


def plan(root, directory):
    root, directory = Path(root), Path(directory).absolute()
    main, managed = directory/'printer.cfg', directory/FILENAME
    mesh = directory/MESH_FILE
    reads = {}
    read_targets = {}
    include_matches = {}
    provenance_files = set()

    def read(path):
        path = Path(path).absolute()
        if os.path.commonpath((str(path), str(directory))) != str(directory):
            raise ValueError('Configuration include outside printer directory: ' + str(path))
        if path in (main, managed, mesh) and path.is_symlink():
            raise ValueError('Refuse linked writable configuration: ' + str(path))
        resolved = str(path.resolve())
        data = path.read_bytes()
        if str(path.resolve()) != resolved or (path in read_targets and resolved != read_targets[path]):
            raise ValueError('Configuration include target changed while planning: ' + str(path))
        if path in reads and data != reads[path]:
            raise ValueError('Configuration changed while planning: ' + str(path))
        reads[path] = data
        read_targets[path] = resolved
        text = data.decode('utf-8')
        if str(path.relative_to(directory)) in provenance_files:
            return text
        for raw in text.splitlines():
            match = configparser.RawConfigParser.SECTCRE.match(raw.split('#', 1)[0])
            header = match and match.group('header')
            if header and header.startswith('include '):
                pattern = os.path.normpath(str(path.parent / header[8:].strip()))
                if os.path.commonpath((pattern, str(directory))) != str(directory):
                    raise ValueError('Configuration include outside printer directory: ' + pattern)
                matches = sorted(glob.glob(pattern))
                if pattern in include_matches and matches != include_matches[pattern]:
                    raise ValueError('Configuration include membership changed while planning: ' + pattern)
                include_matches[pattern] = matches
        return text

    main_text = read(main)
    if managed.exists():
        if not read(managed).startswith(HEADER):
            raise ValueError(FILENAME + ' exists but was not written by WM+; rename it, then install again')
    elif managed.is_symlink():
        raise ValueError('Refuse linked ' + FILENAME)
    if main_text.count(BLOCK) > 1:
        raise ValueError('printer.cfg contains the WM+ screen runtime include block twice; delete one copy, then install again')
    without = main_text.replace(BLOCK, '')
    if '# >>> WM+ screen runtime include' in without or '# <<< WM+ screen runtime include' in without:
        raise ValueError('The WM+ screen runtime include block in printer.cfg is edited or incomplete; delete both of its marker lines and the include between them, then install again')

    actual = bundle.read_active_config(main, read_file=read)

    def underlying(path):
        text = read(path)
        return '' if path == managed else without if path == main else text

    base = bundle.read_active_config(main, read_file=underlying)
    expected = bundle.read_active_config(root/'config/live/printer.cfg',
                                        include_paths=[root/name for name in bundle.CONFIG_BASELINES])
    output = configparser.RawConfigParser()
    warnings = []
    omitted = bundle.optional_filament_hook_omissions(base)
    for section in sorted(omitted):
        if section.startswith('filament_switch_sensor '):
            warnings.append('Omitted optional filament runout hooks: ' + section + ' is not configured')
    for section in expected.sections():
        options = owned_options(section)
        if section in omitted or not options:
            continue
        if section.startswith('filament_switch_sensor ') and not base.has_option(section, 'switch_pin'):
            raise ValueError('Missing printer-owned sensor pin: ' + section)
        if base.has_option(section, 'rename_existing') and not expected.has_option(section, 'rename_existing'):
            raise ValueError('Unexpected existing command rename: ' + section)
        output.add_section(section)
        for option in options:
            if expected.has_option(section, option):
                value = expected.get(section, option)
                if not base.has_option(section, option) or bundle.config_contract_value(section, option, base.get(section, option)) != bundle.config_contract_value(section, option, value):
                    output.set(section, option, value)
        # Variable/timer values in the user's own files stay there. The
        # generated file is WM+'s: it always carries the shipped defaults.
        for option in expected.options(section):
            if option not in options and not base.has_option(section, option):
                output.set(section, option, expected.get(section, option))
        if not output.options(section):
            output.remove_section(section)
    for section in ('wmp_recovery', 'wm_material', 'wmp_case_light'):
        if not base.has_section(section):
            output.add_section(section)

    # Three-way ownership: previous generated value, current value, new value.
    # Store only hashes of values we actually supply, never user-retained values.
    ownership = {section: {option: option_hash(value) for option, value in output.items(section)
                          if expected.has_option(section, option) and value == expected.get(section, option)
                          and (option in owned_options(section) or not base.has_option(section, option))}
                 for section in output.sections()}
    # The generated file is WM+'s own. It is always replaced; a copy that is
    # not what WM+ wrote is kept next to it first (owner rule, 2026-12-05).
    keep_copy = False
    if managed in reads:
        previous_text = reads[managed].decode('utf-8')
        recorded = generated_digest(previous_text)
        if recorded is not None:
            keep_copy = recorded != hashlib.sha256(previous_text.split('\n', 2)[2].encode()).hexdigest()
        else:
            # Releases before the file digest: an option WM+ cannot prove it
            # wrote, and that differs from what it writes now, is not ours.
            provenance = generated_ownership(previous_text) or {}
            previous = configparser.RawConfigParser(strict=False)
            previous.read_string(previous_text)
            for section in previous.sections():
                for option, value in previous.items(section):
                    if provenance.get(section, {}).get(option) == option_hash(value):
                        continue
                    if output.has_option(section, option) and output.get(section, option) == value:
                        continue
                    if base.has_option(section, option) and base.get(section, option) == value and not output.has_option(section, option):
                        continue
                    keep_copy = True

    import io
    stream = io.StringIO()
    output.write(stream)
    if output.has_section('idle_timeout'):
        stream = io.StringIO(stream.getvalue().replace(
            '[idle_timeout]\n', '# WM+ owns this gcode: it turns the motors off when idle, since print end leaves them locked.\n[idle_timeout]\n', 1))
    material_include = '[include wm_material*.cfg]\n\n' if not base.has_section('wm_material') else ''
    rest = (OWNERSHIP + json.dumps(ownership, sort_keys=True, separators=(',', ':')) + '\n'
            + '# Generated behavior only; machine settings remain in their original files.\n'
            + ''.join('# ' + warning + '\n' for warning in warnings) + '\n' + material_include + MESH_INCLUDE + '\n' + stream.getvalue())
    generated = (HEADER + FILE_DIGEST + hashlib.sha256(rest.encode()).hexdigest() + '\n' + rest).encode()
    original_body, marker, calibration = without.encode().partition(SAVE_MARKER)
    # Put the block before any trailing blank lines: SAVE_CONFIG writes one
    # blank line before its marker, and uninstall leaves it in place, so
    # appending after it would add a blank line on every install cycle.
    kept = original_body.rstrip(b'\r\n')
    tail = original_body[len(kept):]
    line_end = b'\r\n' if tail.startswith(b'\r\n') else b'\n'
    if kept and tail.startswith(line_end):
        kept, tail = kept + line_end, tail[len(line_end):]
    updated_main = kept + BLOCK.encode() + tail + marker + calibration
    # SAVE_CONFIG may insert blank lines after our already-final include. Keep
    # those bytes when no executable configuration follows the owned block.
    # New sections/includes after it still require moving it to the end.
    current_body = main_text.partition(SAVE_MARKER.decode())[0]
    if BLOCK in current_body and not current_body.split(BLOCK, 1)[1].strip():
        updated_main = reads[main]
    changes = []
    if not output.sections() and managed not in reads and BLOCK not in main_text:
        return {'changes': [], 'include_matches': include_matches, 'read_targets': {str(path.relative_to(directory)): target for path, target in read_targets.items()}, 'read_hashes': {str(path.relative_to(directory)): hashlib.sha256(data).hexdigest() for path, data in reads.items()}, 'managed_sections': [], 'keep_copies': []}
    # Drop the obsolete per-print profile from the vendor autosave block.
    body, marker, saved = updated_main.partition(SAVE_MARKER)
    legacy = re.search(rb'(?m)^#\*# \[bed_mesh wmp_print\][ \t]*\r?\n(?:#\*#(?! \[)[^\n]*(?:\n|$))*', saved)
    if mesh.exists() or mesh.is_symlink():
        if not read(mesh).encode().startswith(MESH_HEADER):
            raise ValueError('Unmanaged file at reserved recovery mesh path')
    if marker and legacy:
        updated_main = body + marker + saved[:legacy.start()] + saved[legacy.end():]
    for path, data in ((managed, generated), (main, updated_main)):
        old = reads.get(path)
        if old != data:
            changes.append({'file': path.name, 'before': old, 'after': data})
    return {'changes': changes,
            'include_matches': include_matches,
            'read_targets': {str(path.relative_to(directory)): target for path, target in read_targets.items()},
            'read_hashes': {str(path.relative_to(directory)): hashlib.sha256(data).hexdigest() for path, data in reads.items()},
            'managed_sections': output.sections(), 'warnings': warnings,
            'keep_copies': [FILENAME] if keep_copy and any(change['file'] == FILENAME and change['before'] is not None
                                                        for change in changes) else [],
            'provenance_files': sorted(provenance_files)}


def removal_plan(root, directory, material_only=False):
    """Disable provably owned behavior; preserve custom sections and calibration.

    This plans from current bytes, without an install receipt or stock snapshot.
    Remaining legacy/custom dependencies keep their helpers installed.
    """
    root, directory = Path(root), Path(directory).absolute()
    main, managed, material = (directory/name for name in ('printer.cfg', FILENAME, 'wm_material.cfg'))
    reads, targets, matches = {}, {}, {}
    def read(path):
        path = Path(path).absolute()
        # Klipper may include an in-directory link to a vendor dependency such
        # as timelapse.cfg. Match installation's lexical include boundary: these
        # dependencies are read-only, while our three writable files cannot link.
        if os.path.commonpath((str(path), str(directory))) != str(directory):
            raise ValueError('Configuration include outside printer directory: ' + str(path))
        if path in (main, managed, material) and path.is_symlink():
            raise ValueError('Refuse linked writable configuration: ' + str(path))
        resolved = str(path.resolve())
        data = path.read_bytes()
        if str(path.resolve()) != resolved or (path in targets and resolved != targets[path]):
            raise ValueError('Configuration include target changed while planning removal: ' + str(path))
        if path in reads and reads[path] != data:
            raise ValueError('Configuration changed while planning removal: ' + str(path))
        reads[path], targets[path] = data, resolved
        text = data.decode('utf-8')
        for line in text.splitlines():
            header = configparser.RawConfigParser.SECTCRE.match(line.split('#', 1)[0])
            if header and header.group('header').startswith('include '):
                pattern = os.path.normpath(str(path.parent/header.group('header')[8:].strip()))
                if os.path.commonpath((pattern, str(directory))) != str(directory):
                    raise ValueError('Configuration include outside printer directory: ' + pattern)
                found = sorted(glob.glob(pattern))
                if pattern in matches and found != matches[pattern]:
                    raise ValueError('Configuration include membership changed while planning removal: ' + pattern)
                matches[pattern] = found
        return text
    bundle.read_active_config(main, read_file=read)
    for path in (managed, material):
        if path.exists(): read(path)
    expected = bundle.read_active_config(root/'config/live/printer.cfg',
                                        include_paths=[root/name for name in bundle.CONFIG_BASELINES])
    candidate, retained, legacy_removed = {}, [], set()
    # Earlier releases modified these files inline. Restore only executable
    # options matching published evidence, never geometry, MCU IDs or tuning.
    stock, legacy = config_factory.inputs(root)
    if not material_only:
        catalog=json.loads((root/config_factory.CATALOG).read_text(encoding='utf-8'))
        for name in ('crowsnest.conf','moonraker.conf'):
            path=directory/name
            factory=root/'config/stock'/name
            if path.exists() and factory.exists() and not path.is_symlink():
                data=path.read_bytes()
                if hashlib.sha256(data).hexdigest() in catalog.get('files',{}).get(name,[]) and data!=factory.read_bytes():
                    if read(path).encode('utf-8')!=data:
                        raise ValueError('Legacy configuration changed while planning: '+name)
                    candidate[path]=factory.read_bytes()
    for path, data in reads.items():
        if path.name == MESH_FILE:
            continue
        if path in (managed, material) or path.name not in DESTINATIONS or path.parent != directory or path.suffix!='.cfg':
            continue
        factory_file = root/'config/stock'/path.name
        if factory_file.exists() and data == factory_file.read_bytes():
            continue
        local_stock = config_factory.parser('')
        for section in stock.sections():
            local_stock.add_section(section)
            for key, value in stock.items(section):
                local_stock.set(section, key, value)
        if factory_file.exists():
            own = config_factory.parser(factory_file.read_text(encoding='utf-8'))
            for section in own.sections():
                if local_stock.has_section(section):
                    local_stock.remove_section(section)
                local_stock.add_section(section)
                for key, value in own.items(section):
                    local_stock.set(section, key, value)
        restored = config_factory.restore_behavior(data.decode('utf-8'), local_stock, legacy,
                                                   material_only=material_only).encode('utf-8')
        if restored != data:
            if path.is_symlink():
                raise ValueError('Refuse linked writable configuration: ' + str(path))
            candidate[path] = restored
            original_parser=config_factory.parser(data.decode('utf-8'))
            original_sections=set(original_parser.sections())
            remaining_sections=set(config_factory.parser(restored.decode('utf-8')).sections())
            for section in original_sections-remaining_sections:
                if not section.startswith(('gcode_macro ','delayed_gcode ')):
                    continue
                if original_parser.has_option(section,'rename_existing'):
                    # Removing a wrapper exposes the builtin command again;
                    # its private renamed alias is what disappears.
                    legacy_removed.add('gcode_macro '+original_parser.get(section,'rename_existing').strip())
                else:
                    legacy_removed.add(section)
    kept_definitions, removable_definitions = set(), {}
    helpers = {'wm_material', 'wmp_recovery', 'wmp_case_light'}
    provenance=generated_ownership(reads[managed].decode('utf-8')) if managed in reads else None
    provenance=provenance or {}
    factory_variants=json.loads((root/config_factory.CATALOG).read_text(encoding='utf-8')).get('factory_sections',{})
    def known_body(section,key,value):
        canonical=bundle.config_contract_value(section,key,value)
        return ((expected.has_option(section,key)
                 and canonical==bundle.config_contract_value(section,key,expected.get(section,key)))
                or any(option_hash(form) in legacy.get(section,{}).get(key,[])
                       for form in bundle.legacy_contract_values(section,key,value))
                or provenance.get(section,{}).get(key)==option_hash(value))
    def transform(path, remove_helpers=False):
        text = (reads[path] if path == managed else candidate.get(path, reads[path])).decode('utf-8')
        chunks = re.split(r'(?m)(?=^[ \t]*\[[^\]\r\n]+\][ \t]*(?:[#;].*)?$)', text)
        output = []
        for chunk in chunks:
            header = configparser.RawConfigParser.SECTCRE.match(chunk)
            section = header.group('header') if header else None
            remove = False
            if section in helpers:
                remove = remove_helpers and (not material_only or section == 'wm_material')
            elif section and not material_only and path == managed and (expected.has_section(section) or section in legacy or section in provenance):
                previous = config_factory.parser(chunk)
                options = dict(previous.items(section))
                # Private _WMP_ macros exist only for WM+; an unproven body is an
                # older WM+ version, never operator content. Disabling keeps it
                # in the file as comments.
                remove = bool(owned_options(section)) and (
                    section.startswith(('gcode_macro _WMP_', 'delayed_gcode _wmp_', 'delayed_gcode _WMP_'))
                    or all(known_body(section,key,value)
                           for key, value in options.items() if key in owned_options(section)))
                if remove and section.startswith(('gcode_macro ', 'delayed_gcode ')):
                    removable_definitions[section] = section.split(' ', 1)[1]
                if section in kept_definitions:
                    remove = False
                if not remove: retained.append(section)
            if remove:
                output.append('# Disabled WM+ section; original settings retained below.\n'
                              + ''.join('# ' + line for line in chunk.splitlines(keepends=True)))
            else:
                output.append(chunk)
        return ''.join(output).encode('utf-8')
    if managed in reads:
        if not reads[managed].startswith(HEADER.encode()):
            raise ValueError('Refuse removal from unowned ' + FILENAME)
        candidate[managed] = transform(managed)
    def proposed(path):
        path = Path(path).absolute()
        return (candidate[path].decode('utf-8') if candidate[path] is not None else '') if path in candidate else read(path)
    active = bundle.read_active_config(main, read_file=proposed)
    dependencies = []
    if removable_definitions:
        stock_paths = sorted((root/'config/stock').glob('*.cfg'))
        stock = (bundle.read_active_config(root/'config/stock/printer.cfg', include_paths=stock_paths)
                 if stock_paths else configparser.RawConfigParser())
        dynamic_callers = set()
        # Preserve definitions, not rewritten callers. Read all retained config
        # so custom includes and edited package macros have the same protection.
        # Unchanged stock dynamic commands already worked without this include.
        while True:
            needed = set()
            active_names = {section.casefold() for section in active.sections()}
            for section in active.sections():
                values = [value for key, value in active.items(section)
                          if key == 'gcode' or key.endswith('_gcode')]
                text = '\n'.join(values)
                commands = re.sub(r'{%.*?%}', '', text, flags=re.DOTALL)
                for definition, name in removable_definitions.items():
                    target = re.escape(name)
                    literal_call = (not expected.has_option(definition, 'rename_existing')
                                    and re.search(r'^\s*' + target + r'(?:\s|$)', commands, re.IGNORECASE | re.MULTILINE))
                    explicit_target = re.search(r'(?:\b(?:MACRO|ID)\s*=\s*|gcode_macro\s+)'
                                                + target + r'(?![A-Za-z0-9_])', text, re.IGNORECASE)
                    named_value = any(value.strip().strip('\'"').casefold() == name.casefold()
                                      for _, value in active.items(section))
                    if definition.casefold() not in active_names and (literal_call or explicit_target or named_value):
                        needed.add(definition)
                stock_text = '\n'.join(value for key, value in stock.items(section)
                    if key == 'gcode' or key.endswith('_gcode')) if stock.has_section(section) else None
                if text == stock_text or option_hash(bundle.config_contract_value(section,'gcode',text)) in factory_variants.get(section,{}).get('gcode',[]):
                    continue
                # A dynamic call the vendor macro already makes worked without WM+.
                stock_lines = {line.strip() for line in (stock_text or '').splitlines()}
                for line in commands.splitlines():
                    command = line.strip()
                    if not command or command.startswith(('#', ';', '{%', '{ action_', '{action_')):
                        continue
                    if command in stock_lines:
                        continue
                    first = command.split(None, 1)[0]
                    if ('{' in first or (first.upper() in ('UPDATE_DELAYED_GCODE', 'SET_GCODE_VARIABLE')
                            and re.search(r'\b(?:ID|MACRO)\s*=\s*[^\s]*\{', command, re.IGNORECASE))):
                        dynamic_callers.add(section)
                        needed.update(removable_definitions)
                        break
            new = needed - kept_definitions
            if not new:
                break
            kept_definitions.update(new)
            candidate[managed] = transform(managed)
            active = bundle.read_active_config(main, read_file=proposed)
        dependencies.extend(section + ' (dynamic command target; definitions retained)'
                            for section in sorted(dynamic_callers))
    for section in active.sections():
        if section in helpers or section == 'bed_mesh wmp_print': continue
        text = section + '\n' + '\n'.join(value for _, value in active.items(section))
        if re.search(r'\b(?:_?WMP_[A-Z0-9_]+|wm_material|wmp_recovery|wmp_case_light)\b', text, re.IGNORECASE):
            dependencies.append(section)
    if not dependencies:
        for path in (managed, material):
            if path in reads:
                candidate[path] = transform(path, remove_helpers=True)
                if path == managed and not material_only:
                    candidate[path] = candidate[path].replace(b'[include wm_material*.cfg]\n', b'').replace(MESH_INCLUDE.encode(), b'')
        mesh = directory/MESH_FILE
        if not material_only and mesh.is_file() and not mesh.is_symlink() and read(mesh).encode().startswith(MESH_HEADER):
            candidate[mesh] = None
    # Keep the include if custom executable sections remain. A comment-only file
    # can stay on disk as evidence but need not remain in the active include tree.
    if managed in candidate:
        parsed = configparser.RawConfigParser(strict=False)
        parsed.read_string(candidate[managed].decode('utf-8'))
        if not parsed.sections():
            candidate[main] = candidate.get(main, reads[main]).replace(BLOCK.encode(), b'')
            candidate[managed] = None
    # A private material file with only the removed loader is an installed
    # artifact, not a factory file. Its settings remain in the durable receipt.
    if not material_only and material in candidate:
        parsed=configparser.RawConfigParser(strict=False)
        parsed.read_string(candidate[material].decode('utf-8'))
        if not parsed.sections():
            # Only remove a direct include where this transaction can remove
            # the caller too; otherwise retain the inert file for that caller.
            callers=[path for path,data in reads.items() if path!=material
                     and re.search(r'(?m)^\s*\[include wm_material\.cfg\]\s*$',data.decode('utf-8'))]
            if all(path.parent==directory and path.name in DESTINATIONS for path in callers):
                for path in callers:
                    content=candidate.get(path,reads[path])
                    if content is not None:
                        candidate[path]=re.sub(rb'(?m)^\s*\[include wm_material\.cfg\][ \t]*\r?\n?',b'',content)
                candidate[material]=None
    # Helper sections in another user/legacy include also need their modules.
    final_active = bundle.read_active_config(main, read_file=proposed)
    dependencies.extend(section for section in helpers if final_active.has_section(section))
    # Package commands need not have a WMP_ prefix. Do not silently leave a
    # retained user macro calling a legacy definition removed from another file.
    legacy_conflicts=[]
    final_names={section.casefold() for section in final_active.sections()}
    final_names.update(('gcode_macro '+final_active.get(section,'rename_existing').strip()).casefold()
                       for section in final_active.sections() if section.startswith('gcode_macro ')
                       and final_active.has_option(section,'rename_existing'))
    for definition in legacy_removed:
        if definition.casefold() in final_names:
            continue
        name=definition.split(' ',1)[1]
        target=re.escape(name)
        for section in final_active.sections():
            text='\n'.join(value for key,value in final_active.items(section) if key=='gcode' or key.endswith('_gcode'))
            call=re.search(r'^\s*'+target+r'(?:\s|$)',text,re.IGNORECASE|re.MULTILINE)
            reference=re.search(r'(?:\b(?:MACRO|ID)\s*=\s*|gcode_macro\s+)'+target+r'(?![A-Za-z0-9_])',text,re.IGNORECASE)
            if call or reference:
                legacy_conflicts.append(section+' requires removed legacy command '+name)
    dependencies.extend(legacy_conflicts)
    changes = [{'file': path.name, 'before': reads[path], 'after': data}
               for path, data in candidate.items() if reads[path] != data]
    changes.sort(key=lambda change:change['after'] is None)
    return {'changes': changes, 'include_matches': matches,
            'read_targets': {str(path.relative_to(directory)): value for path, value in targets.items()},
            'read_hashes': {str(path.relative_to(directory)): hashlib.sha256(value).hexdigest() for path, value in reads.items()},
            'managed_sections': [], 'retained_sections': sorted(set(retained)),
            'legacy_conflicts': sorted(set(legacy_conflicts)),
            'retained_dependencies': sorted(set(dependencies))}


def remote_script(root, directory, reviewed=None, *, action='publish', backup=None):
    """Ship source via stdin; planning uses only a disposable baseline directory."""
    root = Path(root)
    if (action not in ('publish', 'restore', 'recover', 'remove-plan', 'material-remove-plan')
            or (action == 'restore' and reviewed is None)
            or (action == 'recover' and (reviewed is not None or backup is None))):
        raise ValueError('Invalid configuration transaction action')
    sources = {name: (root / 'tools' / (name + '.py')).read_text(encoding='utf-8')
               for name in ('kept_copy', 'preload_bundle', 'config_factory', 'config_publication', 'reconcile_screen_config')}
    script = '''import json, pathlib, sys, tempfile, types
for name, source in %r.items():
    module = types.ModuleType(name)
    sys.modules[name] = module
    exec(compile(source, name + '.py', 'exec'), module.__dict__)
r = sys.modules['reconcile_screen_config']
directory = pathlib.Path(%r)
''' % (sources, str(directory))
    if action == 'recover':
        return script + '''try:
    r.recover_interrupted(directory, %r)
    print(json.dumps({'state': 'rolled-back', 'backup': %r}))
except Exception as error:
    print(json.dumps({'state': 'rollback-unconfirmed', 'error': str(error)}))
''' % (str(backup), str(backup))
    if reviewed is not None:
        script += '''planned = json.loads(%r)
for change in planned['changes']:
    for key in ('before', 'after'):
        if change[key] is not None:
            change[key] = bytes.fromhex(change[key])
''' % json.dumps(reviewed)
        if action == 'restore':
            return script + '''try:
    r.restore(directory, planned, %r)
    print(json.dumps({'state': 'rolled-back'}))
except Exception as error:
    print(json.dumps({'state': 'rollback-unconfirmed', 'error': str(error)}))
''' % (str(backup) if backup is not None else None)
        return script + '''
try:
    backup = r.publish(directory, planned, %r)
    print(json.dumps({'state': 'published', 'backup': str(backup) if backup else None,
                      'kept': planned.get('kept_copies', [])}))
except Exception as error:
    print(json.dumps({'state': 'failed', 'rollback_confirmed': not isinstance(error, r.RollbackUnconfirmed), 'error': str(error)}))
''' % (str(backup) if backup is not None else None)
    baselines = {name: (root / name).read_text(encoding='utf-8') for name in bundle.CONFIG_BASELINES}
    if action in ('remove-plan', 'material-remove-plan'):
        baselines[config_factory.CATALOG] = (root/config_factory.CATALOG).read_text(encoding='utf-8')
        baselines.update({path.relative_to(root).as_posix(): path.read_text(encoding='utf-8')
                          for path in (root/'config/stock').glob('*') if path.suffix in ('.cfg','.conf')})
    return script + '''with tempfile.TemporaryDirectory(prefix='wmp-config-plan-') as temporary:
    root = pathlib.Path(temporary)
    for name, text in %r.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding='utf-8')
    planned = r.removal_plan(root, directory, material_only=%r) if %r else r.plan(root, directory)
texts = {name: (directory / name).read_text(encoding='utf-8') for name in planned['read_hashes']
         if name not in planned.get('provenance_files', [])}
for change in planned['changes']:
    if change['after'] is None:
        texts.pop(change['file'],None)
    else:
        texts[change['file']] = change['after'].decode('utf-8')
    for key in ('before', 'after'):
        if change[key] is not None:
            change[key] = change[key].hex()
print(json.dumps({'plan': planned, 'texts': texts}))
''' % (baselines, action == 'material-remove-plan', action in ('remove-plan', 'material-remove-plan'))
