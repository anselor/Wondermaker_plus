"""Exact prebuilt screen payload verification. Never loads the candidate library."""
import base64
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import struct
import subprocess

try:
    from kept_copy import keep_copy
except ImportError:  # on the printer kept_copy's source is sent ahead of this module
    pass

BUNDLE = 'client-preload/openace-compat/screen1113'
CURRENT_BUNDLE = 'client-preload/unified-screen1113'


def bundle_relative(root):
    # A present but incomplete new package must fail, never silently downgrade.
    path=Path(root)/CURRENT_BUNDLE
    return CURRENT_BUNDLE if path.exists() or path.is_symlink() else BUNDLE


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def elf_contract(path):
    data=Path(path).read_bytes()
    if len(data)<64 or data[:6]!=b'\x7fELF\x02\x01':raise ValueError('bundle must be ELF64 little endian')
    kind,machine=struct.unpack_from('<HH',data,16)
    if kind!=3 or machine!=183:raise ValueError('bundle must be an AArch64 shared object')
    phoff=struct.unpack_from('<Q',data,32)[0];size,count=struct.unpack_from('<HH',data,54)
    if size<56 or count>128 or phoff+size*count>len(data):raise ValueError('invalid ELF program headers')
    loads=[];dynamic=None
    for n in range(count):
        tag,flags,offset,address,_,filesz,_,_=struct.unpack_from('<IIQQQQQQ',data,phoff+n*size)
        if offset+filesz>len(data):raise ValueError('invalid ELF segment')
        if tag==1:loads.append((address,offset,filesz))
        if tag==2:dynamic=(offset,filesz)
    if dynamic is None:raise ValueError('missing ELF dynamic table')
    tags={};needed=[]
    for pos in range(dynamic[0],dynamic[0]+dynamic[1]-15,16):
        tag,value=struct.unpack_from('<QQ',data,pos)
        if tag==0:break
        if tag==1:needed.append(value)
        else:tags[tag]=value
    strings=None
    for address,offset,length in loads:
        if address<=tags.get(5,-1)<address+length:
            start=offset+tags[5]-address;end=start+tags.get(10,0)
            if end>offset+length:raise ValueError('invalid ELF string table')
            strings=data[start:end]
    if strings is None:raise ValueError('missing ELF string table')
    names=[]
    for index in needed:
        end=strings.find(b'\0',index)
        if end<index:raise ValueError('invalid ELF dependency')
        names.append(strings[index:end].decode('ascii'))
    return dict(machine='AArch64',nodelete=bool(tags.get(0x6ffffffb,0)&8),needed=sorted(names))


def load_bundle(root):
    """Check the committed screen package: descriptor, artifact bytes and ELF loader facts."""
    root=Path(root);directory=root/bundle_relative(root)
    if directory.is_symlink():raise ValueError('screen package directory must not be a symlink')
    p=directory/'bundle.json'
    if not p.exists():
        if bundle_relative(root)==CURRENT_BUNDLE:raise ValueError('current screen package is incomplete')
        return None  # Existing C-only package remains valid.
    value=json.loads(p.read_text(encoding='utf-8'))
    if type(value) is not dict or not {'profile','artifact'}<=set(value):
        raise ValueError('unsupported screen bundle descriptor')
    profile=value['profile'];artifact=value['artifact']
    if type(profile) is not dict or set(profile)!={'firmware','sha256','size'} or profile['firmware']!='1.1.13':raise ValueError('unsupported native profile')
    if type(artifact) is not dict or set(artifact)!={'file','sha256','size','machine','nodelete','needed'}:raise ValueError('invalid screen artifact fields')
    if not isinstance(artifact['file'],str) or not re.fullmatch(r'[A-Za-z0-9_.-]+',artifact['file']):raise ValueError('invalid bundle artifact path')
    if type(artifact['nodelete']) is not bool or type(artifact['needed']) is not list or any(type(name) is not str for name in artifact['needed']):raise ValueError('invalid ELF dependency metadata')
    for expected in (profile['sha256'],artifact['sha256']):
        if not isinstance(expected,str) or not re.fullmatch('[0-9a-f]{64}',expected):raise ValueError('invalid bundle digest')
    for length in (profile['size'],artifact['size']):
        if type(length) is not int or length<=0:raise ValueError('invalid bundle length')
    binary=directory/artifact['file']
    if binary.is_symlink() or not binary.is_file() or binary.stat().st_size!=artifact['size'] or digest(binary)!=artifact['sha256']:
        raise ValueError('screen artifact bytes do not match bundle.json; copy the complete package again')
    actual=elf_contract(binary)
    if actual!={key:artifact[key] for key in actual} or not actual['nodelete']:raise ValueError('screen ELF dependency/NODELETE contract changed')
    return value


def stale_build_warning(root):
    """Warn, never refuse, when screen.so was built from older UI sources."""
    import importlib.util
    root=Path(root)
    try:
        manifest=json.loads((root/CURRENT_BUNDLE/'candidate-manifest.json').read_text(encoding='utf-8'))
        built=manifest['ui_build_id']
        spec=importlib.util.spec_from_file_location('wmp_build_id',root/'client-preload/unified-ui/native/build_id.py')
        module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
        current=module.build_id(root)
    except (OSError,ValueError,KeyError,TypeError,AttributeError,ImportError) as error:
        return 'screen build identity unavailable: '+str(error)
    if built!=current:
        return ('screen.so was built from UI sources %s; this checkout is %s. '
                'Rebuild with client-preload/unified-ui/native/build-arm.sh and tools/package_screen.py '
                'if the screen code changed.' % (built,current))
    return None


def exact_profile(bundle,client):
    p=Path(client)
    return p.is_file() and p.stat().st_size==bundle['profile']['size'] and digest(p)==bundle['profile']['sha256']


def validate_dependencies(bundle,code,output):
    if code or re.search(r'not found|undefined symbol|not a dynamic executable|statically linked',output,re.I):
        raise ValueError('screen dependencies/relocations unavailable: '+output[-4000:])
    for name in bundle['artifact']['needed']:
        if not re.search(re.escape(name)+r'\s+=>\s+/',output):raise ValueError('screen dependency unresolved: '+name)


def verify_dependencies(bundle,artifact):
    # glibc ldd trace/relocation mode, never dlopen or execute the candidate.
    result=subprocess.run(['ldd','-r',str(artifact)],capture_output=True,text=True,timeout=30,
                          env={k:v for k,v in os.environ.items() if k not in ('LD_PRELOAD','LD_LIBRARY_PATH')})
    validate_dependencies(bundle,result.returncode,result.stdout+'\n'+result.stderr)


def select_delivery(root,client):
    """True when the package matches this client and its libraries resolve."""
    bundle=load_bundle(root)
    if bundle is None or not exact_profile(bundle,client):
        return False
    verify_dependencies(bundle,Path(root)/bundle_relative(root)/bundle['artifact']['file'])
    return True


def preflight_script(root,client,*,ownership_paths=None):
    """Disposable remote check of the local package bytes against the printer client."""
    root=Path(root);bundle=load_bundle(root)
    if bundle is None:
        return ''
    files={}
    location=bundle_relative(root)
    for relative in (location+'/bundle.json',location+'/'+bundle['artifact']['file']):
        files[relative]=base64.b64encode((root/relative).read_bytes()).decode('ascii')
    current=location==CURRENT_BUNDLE
    return Path(__file__).read_text(encoding='utf-8')+'''\nimport tempfile\nwith tempfile.TemporaryDirectory(prefix='wmp-screen-check-') as temporary:\n for relative, encoded in %r.items():\n  target=Path(temporary)/relative;target.parent.mkdir(parents=True,exist_ok=True);target.write_bytes(base64.b64decode(encoded))\n bundle=load_bundle(temporary)\n enabled=select_delivery(temporary,%r)\n if not enabled and %r:raise ValueError('The WM+ screen package is for touchscreen client 1.1.13; this printer runs a different client. Install vendor firmware 1.1.13 or a WM+ release for this firmware.')\n ownership_paths = %r\n if enabled and ownership_paths is not None:\n  check_screen_ownership(*ownership_paths, bundle['artifact']['sha256'])\n print('screen bundle exact1113 dependency check passed' if enabled else 'screen unavailable on this profile; existing C fixes retained')\n'''%(files,client,current,ownership_paths)


CONFIG_BASELINES = ('config/live/macros.cfg', 'config/live/change_macros.cfg',
                    'config/live/offset_calibrate.cfg', 'config/live/fz-wipe-nozzle.cfg',
                    'config/live/printer.cfg', 'config/live/case_light.cfg',
                    'config/live/extruder0.cfg', 'config/live/extruder1.cfg',
                    'config/live/extruder2.cfg', 'config/live/extruder3.cfg')


def read_active_config(filename, include_paths=None, read_file=None, expand_include=None):
    """Read includes in vendor Klipper order without importing printer modules."""
    import configparser
    import glob
    parser=configparser.RawConfigParser(strict=False, inline_comment_prefixes=(';', '#'))
    visiting=set()
    allowed=None if include_paths is None else {str(Path(p).absolute()) for p in include_paths}
    def visit(path):
        # A read_file callback reads printer paths: POSIX, never prefixed with the local drive.
        path=Path(path).absolute() if read_file is None else PurePosixPath(path)
        if path in visiting:raise ValueError('recursive configuration include: '+str(path))
        visiting.add(path)
        buffer=[]
        def flush():
            if buffer:
                parser.read_string('\n'.join(buffer), source=str(path))
                buffer.clear()
        for raw in (path.read_text(encoding='utf-8') if read_file is None else read_file(path)).splitlines():
            line=raw.split('#',1)[0]
            match=configparser.RawConfigParser.SECTCRE.match(line)
            header=match and match.group('header')
            if header and header.startswith('include '):
                flush()
                pattern=str(path.parent/header[8:].strip())
                matches=sorted((expand_include or glob.glob)(pattern))
                if allowed is not None:
                    matches=[p for p in matches if str(Path(p).absolute()) in allowed]
                if allowed is None and not matches and not glob.has_magic(pattern):
                    raise ValueError('missing configuration include: '+pattern)
                for included in matches:visit(included)
            else:buffer.append(line)
        flush()
        visiting.remove(path)
    visit(filename)
    return parser


def config_contract_value(section, option, value):
    # These fixed templates have no multiline string literals. A comment
    # removed by the target parser leaves an empty line; a callback-only merge
    # may omit it. Preserve every nonempty line (including Jinja/G-code order).
    sensor = section in {f'filament_switch_sensor filament{i}' for i in range(4)}
    delayed = section in {f'delayed_gcode delayed_pause{i}' for i in range(4)}
    recovery_begin = section == 'gcode_macro _WMP_RECOVERY_BEGIN'
    if (sensor and option in ('runout_gcode', 'insert_gcode')) or ((delayed or recovery_begin) and option == 'gcode'):
        return '\n'.join(line for line in value.strip().splitlines() if line.strip())
    return value.strip()


def legacy_contract_values(section, option, value):
    """Forms a catalog hash may have been taken from: the current contract value
    and the plain stripped value used before blank lines were dropped (0dcf174)."""
    return {config_contract_value(section, option, value), value.strip()}


def optional_filament_hook_omissions(actual):
    """Only absent optional sensors with no retained consumer may be omitted."""
    omitted = set()
    for head in range(4):
        sensor = 'filament_switch_sensor filament%d' % head
        timer = 'delayed_gcode delayed_pause%d' % head
        if actual.has_section(sensor):
            continue
        for section in actual.sections():
            for option, value in actual.items(section):
                if section == timer:
                    if option == 'initial_duration' and float(value) > 0:
                        raise ValueError('Missing sensor required by active timer: ' + sensor + ' / ' + timer)
                    continue
                if sensor in value or re.search(r'\bID\s*=\s*delayed_pause%d\b' % head, value, re.IGNORECASE):
                    raise ValueError('Missing sensor required by retained configuration: ' + sensor + ' / ' + section + ' / ' + option)
        omitted.update((sensor, timer))
    return omitted


def verify_config_contract(expected, actual):
    """Compare the executable contract shared by preflight and publication."""
    for section in ('wm_material','wmp_recovery','wmp_case_light'):
        if not actual.has_section(section):raise ValueError('required active configuration missing: '+section)
    omitted = optional_filament_hook_omissions(actual)
    checked=[]
    for section in expected.sections():
        if section in omitted:
            continue
        filament_sensor = section in {f'filament_switch_sensor filament{i}' for i in range(4)}
        if not (section.startswith(('gcode_macro ', 'delayed_gcode ')) or section=='homing_override' or filament_sensor):
            continue
        if not actual.has_section(section):raise ValueError('required active macro missing: '+section)
        # Sensor callbacks are executable behavior too. Pins, debounce timing,
        # heater calibration and all other machine settings remain untouched.
        options = ('runout_gcode', 'insert_gcode', 'pause_on_runout') if filament_sensor else ('gcode','rename_existing','axes')
        for option in options:
            if expected.has_option(section,option):
                want=config_contract_value(section,option,expected.get(section,option))
                if not actual.has_option(section,option) or config_contract_value(section,option,actual.get(section,option))!=want:
                    raise ValueError('screen/macro mismatch: '+section+' / '+option)
        for option in expected.options(section):
            if option.startswith('variable_') and not actual.has_option(section,option):
                raise ValueError('macro variable missing: '+section+' / '+option)
        checked.append(section)
    return checked


def _sync_publication_file(path):
    with open(path, 'rb') as stream:
        os.fsync(stream.fileno())


def _sync_publication_directory(path):
    fd = os.open(str(path), os.O_RDONLY | os.O_DIRECTORY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)


def _save_publication_journal(stage, rows):
    import tempfile
    fd, temporary = tempfile.mkstemp(prefix='.publication-', dir=stage)
    try:
        with os.fdopen(fd, 'w') as stream:
            json.dump(rows, stream)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, stage/'publication.json')
        _sync_publication_directory(stage)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def restore_publication(stage):
    """Restore our publication only; preserve later edits and verify backups."""
    import shutil
    stage=Path(stage);journal=stage/'publication.json'
    if not journal.exists():
        raise ValueError('preload publication journal missing; restoration unconfirmed')
    if journal.is_symlink():raise ValueError('linked preload journal')
    rows=json.loads(journal.read_text(encoding='utf-8'))
    if not isinstance(rows,list) or not rows:raise ValueError('invalid preload journal')
    seen=set()
    def current(row):
        target=Path(row['target'])
        if target.is_symlink() or str(target.resolve())!=row['resolved_target']:
            raise ValueError('preload destination link changed: '+str(target))
        if target.exists() and not target.is_file():raise ValueError('non-regular preload destination')
        return digest(target) if target.exists() else None
    for row in rows:
        if not isinstance(row,dict) or set(row)!={'target','backup','before','after','resolved_target'}:
            raise ValueError('preload journal lacks verified restoration data')
        if not Path(row['target']).is_absolute() or row['target'] in seen:
            raise ValueError('invalid preload restoration destination')
        seen.add(row['target'])
        if not isinstance(row['after'],str) or not re.fullmatch('[0-9a-f]{64}',row['after']):
            raise ValueError('invalid preload publication hash')
        if row['backup'] is None:
            if row['before'] is not None:raise ValueError('missing preload backup')
        else:
            if not isinstance(row['backup'],str) or not re.fullmatch(r'previous-[0-9]+',row['backup']):
                raise ValueError('invalid preload backup path')
            saved=stage/row['backup']
            if saved.is_symlink() or digest(saved)!=row['before']:
                raise ValueError('preload backup mismatch: '+row['backup'])
        if current(row) not in (row['before'],row['after']):
            raise ValueError('concurrent edit; refusing preload rollback: '+row['target'])
    for row in reversed(rows):
        target=Path(row['target'])
        actual=current(row)
        if actual==row['before']:continue
        if actual!=row['after']:raise ValueError('preload changed during restoration: '+str(target))
        if row['backup'] is None:
            target.unlink()
        else:
            # A killed restore can leave its copy behind. Never reuse or delete
            # an unconfirmed leftover; a fresh exclusive file lets retries
            # recover from the verified backup without trusting that copy.
            import tempfile
            fd, name = tempfile.mkstemp(prefix='.'+target.name+'.wmp-restore-', dir=target.parent)
            os.close(fd)
            temp = Path(name)
            try:
                shutil.copy2(stage/row['backup'],temp)
                _sync_publication_file(temp)
                if current(row)!=row['after']:
                    raise ValueError('preload changed during restoration: '+str(target))
                os.replace(temp,target)
            finally:
                if temp.exists():temp.unlink()
        _sync_publication_directory(target.parent)
        if current(row)!=row['before']:raise ValueError('preload restoration readback mismatch')
    if any(current(row)!=row['before'] for row in rows):
        raise ValueError('preload changed before restoration completed')


def repair_recovery_marker_access(home):
    """Upgrade old 0600 coordinate markers to the current writer's read policy.

    This is an idempotent accessibility migration, not recovery admission. No
    content, ownership or directory permissions change, even on install rollback.
    Walk directory descriptors without following links; prevalidate both markers
    before modifying either, and never chmod a linked/special/unbounded file.
    """
    import stat
    directory = Path(home) / 'TM_T1' / 'bin'
    if not directory.is_absolute() or '..' in directory.parts:
        raise ValueError('Recovery marker directory must be absolute')
    parent = os.open('/', os.O_RDONLY | os.O_DIRECTORY)
    opened = []
    try:
        for part in directory.parts[1:]:
            child = os.open(part, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW,
                            dir_fd=parent)
            os.close(parent)
            parent = child
        for name in ('plr_dataA.ini.wmp-coordinates', 'plr_dataB.ini.wmp-coordinates'):
            try:
                fd = os.open(name, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK,
                             dir_fd=parent)
            except FileNotFoundError:
                continue
            opened.append((fd, name))
            info = os.fstat(fd)
            if not stat.S_ISREG(info.st_mode) or info.st_nlink != 1 or info.st_size > 256:
                raise ValueError('Refusing non-regular, linked or oversized recovery marker: ' + name)
        repaired = []
        for fd, name in opened:
            info = os.fstat(fd)
            if not stat.S_ISREG(info.st_mode) or info.st_nlink != 1 or info.st_size > 256:
                raise ValueError('Recovery marker changed during permissions upgrade: ' + name)
            current = os.stat(name, dir_fd=parent, follow_symlinks=False)
            if (info.st_dev, info.st_ino) != (current.st_dev, current.st_ino):
                raise ValueError('Recovery marker changed during permissions upgrade: ' + name)
            mode = stat.S_IMODE(info.st_mode)
            if mode & 0o444 != 0o444:
                os.fchmod(fd, mode | 0o444)
                os.fsync(fd)
                repaired.append(str(directory / name))
        return repaired
    finally:
        for fd, _ in opened:
            os.close(fd)
        os.close(parent)


CLIENT_GATE = 'client_gate.py'
CLIENT_GATE_CONFIG = 'client-gate.json'
CLIENT_ENV_FILE = '/run/wmp-client.env'

# Screen service ExecStartPre (run with '-+'): never fails the screen start.
# Writes the WM+ environment only for the client the libraries were installed
# for; otherwise an empty file, so the stock client starts with no preload.
CLIENT_GATE_SOURCE = r'''"""WM+ screen gate: enable WM+ libraries only on the client they were installed for."""
import hashlib, json, os, sys, tempfile

def write(path, text):
    directory = os.path.dirname(path) or '.'
    fd, temporary = tempfile.mkstemp(prefix='.wmp-client-env-', dir=directory)
    with os.fdopen(fd, 'w') as stream:
        stream.write(text)
    os.chmod(temporary, 0o644)
    os.replace(temporary, path)

def main(config_path):
    output = '/run/wmp-client.env'
    try:
        with open(config_path, encoding='utf-8') as stream:
            config = json.load(stream)
        output = config.get('output', output)
        write(output, '')
        digest = hashlib.sha256()
        with open(config['client'], 'rb') as stream:
            for block in iter(lambda: stream.read(1 << 20), b''):
                digest.update(block)
        if digest.hexdigest() != config['sha256']:
            print('WM+ disabled: the touchscreen client is not the one WM+ was installed for '
                  '(vendor firmware update?). The stock screen runs; update WM+ for this firmware.',
                  file=sys.stderr)
            return 0
        lines = []
        for key, value in sorted(config['environment'].items()):
            if not key.replace('_', '').isalnum() or any(ord(c) < 32 or ord(c) == 127 for c in value):
                raise ValueError('invalid environment entry ' + key)
            lines.append('%s="%s"\n' % (key, value.replace('\\', '\\\\').replace('"', '\\"')))
        write(output, ''.join(lines))
    except Exception as error:
        try:
            write(output, '')
        except Exception:
            pass
        print('WM+ disabled: screen gate failed (%s); the stock screen runs.' % error, file=sys.stderr)
    return 0

if __name__ == '__main__':
    sys.exit(main(sys.argv[1]))
'''


def client_gate_paths(libdir):
    base = Path(libdir).absolute().parent
    return base / CLIENT_GATE, base / CLIENT_GATE_CONFIG


def installed_screen_environment(libdir, dropin):
    """Environment the screen service gets on its installed client, from either drop-in format."""
    dropin = Path(dropin)
    if not dropin.is_file():
        return {}
    text = dropin.read_text(encoding='utf-8')
    _, config = client_gate_paths(libdir)
    if CLIENT_GATE in text and config.is_file():
        return dict(json.loads(config.read_text(encoding='utf-8'))['environment'])
    found = {}
    for key, value in re.findall(r'^Environment="([A-Z_]+)=(.*)"$', text, re.M):
        found[key] = value
    return found


def _preload_inventory_path(libdir):
    return Path(libdir).parent / '.wmp-preload-ownership.json'


def _preload_inventory(libdir, dropin, defaults_paths=None):
    for directory in (Path(libdir).absolute(),Path(dropin).absolute().parent):
        if directory.resolve()!=directory:
            raise ValueError('Linked preload resource directory')
    path = _preload_inventory_path(libdir)
    if path.is_symlink():
        raise ValueError('Linked preload ownership inventory')
    record = json.loads(path.read_text(encoding='utf-8')) if path.exists() else {'version':1, 'files':{}}
    if not isinstance(record,dict) or set(record)!={'version','files'} or record['version']!=1 or not isinstance(record['files'],dict):
        raise ValueError('Invalid preload ownership inventory')
    allowed = {str(Path(dropin).absolute())} | {str(path) for path in client_gate_paths(libdir)}
    if defaults_paths:
        allowed.update(str(Path(defaults_paths[key]).absolute()) for key in ('helper','dropin'))
    for name,row in record['files'].items():
        target = Path(name)
        library = target.parent==Path(libdir).absolute() and re.fullmatch(r'libwmp_[A-Za-z0-9_-]+\.so',target.name)
        if not (name in allowed or library) or set(row)!={'original','original_hash','metadata','installed','previous'}:
            raise ValueError('Unexpected preload resource: '+name)
        original = None if row['original'] is None else bytes.fromhex(row['original'])
        if (None if original is None else hashlib.sha256(original).hexdigest()) != row['original_hash']:
            raise ValueError('Preload original integrity mismatch: '+name)
        for key in ('installed','previous','original_hash'):
            value=row[key]
            if value is not None and (not isinstance(value,str) or not re.fullmatch('[a-f0-9]{64}',value)):
                raise ValueError('Invalid preload resource digest')
        metadata=row['metadata']
        if original is not None and (not isinstance(metadata,dict) or set(metadata)!={'mode','uid','gid'}
                or any(type(value) is not int or value<0 for value in metadata.values()) or metadata['mode'] & ~0o777):
            raise ValueError('Invalid preload original metadata')
    return record


def _preload_differs(row, current, candidate):
    """True when the printer's copy is not what WM+ installed (owner rule
    2026-12-05: keep that copy next to it, then replace it)."""
    return current not in (row['installed'], row['previous'], row['original_hash'], candidate)


def check_screen_ownership(libdir, dropin, defaults_paths, candidate):
    """Check the known sealed library before any other component publishes."""
    target = Path(libdir).absolute() / 'libwmp_openace-compat.so'
    _preload_inventory(libdir, dropin, defaults_paths)
    if target.is_symlink() or target.exists() and not target.is_file():
        raise ValueError('Refuse linked preload resource: ' + str(target))


def _record_preload_targets(stage, targets, libdir, dropin, defaults_paths, differing=None):
    record = _preload_inventory(libdir,dropin,defaults_paths)
    # Adopt retired names in the reserved payload namespace too; the current
    # source list alone cannot describe what an older release installed.
    for path in libdir.glob('libwmp_*.so'):
        name=str(path.absolute())
        if name not in record['files']:
            if path.is_symlink() or not path.is_file():
                raise ValueError('Refuse linked retired preload resource')
            value=digest(path)
            record['files'][name]={'original':None,'original_hash':None,'metadata':None,
                                   'installed':value,'previous':value}
    for target,source in targets:
        if target.is_symlink() or target.exists() and not target.is_file():
            raise ValueError('Refuse linked preload resource: '+str(target))
        before = target.read_bytes() if target.exists() else None
        old = None if before is None else hashlib.sha256(before).hexdigest()
        after = digest(source)
        name = str(target.absolute())
        row = record['files'].get(name)
        if row is None:
            # WM+ libraries and its defaults helper occupy a reserved payload
            # directory. A previous WM+ deployment is never a factory original.
            legacy = (target.parent==libdir or target in client_gate_paths(libdir)
                      or (defaults_paths and target==Path(defaults_paths['helper'])))
            if target==dropin and before is not None:
                legacy = (b'LD_PRELOAD=' in before and b'libwmp_' in before) or CLIENT_GATE.encode() in before
            if defaults_paths and target==Path(defaults_paths['dropin']) and before is not None:
                legacy = b'ExecStartPre=' in before and b'factory_defaults.py' in before
            original = None if legacy else before
            metadata = None
            if original is not None:
                info=target.stat()
                metadata={'mode':info.st_mode & 0o777,'uid':info.st_uid,'gid':info.st_gid}
            row={'original':None if original is None else original.hex(),
                 'original_hash':None if original is None else hashlib.sha256(original).hexdigest(),
                 'metadata':metadata,'installed':after,'previous':old}
            record['files'][name]=row
        elif _preload_differs(row, old, after) and differing is not None:
            differing.append(target)
        if row['installed']!=after or old!=after:
            row['previous']=old
        row['installed']=after
    source = stage/'prospective-ownership'
    source.write_text(json.dumps(record,sort_keys=True,indent=2)+'\n',encoding='utf-8')
    return (_preload_inventory_path(libdir), source)


def restore_preload_factory(libdir, dropin, defaults_paths=None, dry_run=False, kept=None):
    """Restore immutable originals once; leave per-update rollback independent.

    A file that is not what WM+ installed is kept beside it first (owner rule,
    2026-12-05), then restored like the others; kept gets [name, copy] rows.
    """
    import tempfile
    libdir,dropin=Path(libdir).absolute(),Path(dropin).absolute()
    record=_preload_inventory(libdir,dropin,defaults_paths)
    if not record['files']:
        resources=list(libdir.glob('libwmp_*.so'))+[dropin]
        if defaults_paths:
            resources.extend(Path(defaults_paths[key]) for key in ('helper','dropin'))
        if not any(p.exists() or p.is_symlink() for p in resources):
            return None
        raise ValueError('This printer has files from a WonderMaker+ build older than R4. '
                         'Uninstall the older WonderMaker+ build first, then run this again.')
    changes=[]
    for name,row in record['files'].items():
        target=Path(name)
        if target.is_symlink() or target.exists() and not target.is_file():
            raise ValueError('Refuse linked preload resource: '+name)
        current=digest(target) if target.exists() else None
        if current!=row['original_hash']:
            changes.append((target,row,current))
    if dry_run:
        return [str(target) for target,_,_ in changes]
    if not changes:
        return None
    for target,row,current in changes:
        if current is not None and current not in (row['installed'],row['previous']):
            copy=keep_copy(target,target.read_bytes())
            if kept is not None:
                kept.append([target.name,copy])
    stage=Path(tempfile.mkdtemp(prefix='preload-factory-restore-',dir=libdir.parent))
    rows=[]
    for index,(target,record,current) in enumerate(changes):
        backup=None
        if record['original'] is not None:
            backup='previous-'+str(index)
            saved=stage/backup
            saved.write_bytes(bytes.fromhex(record['original']))
            info=record['metadata'];os.chmod(saved,info['mode']);os.chown(saved,info['uid'],info['gid'])
            _sync_publication_file(saved)
        rows.append(dict(target=str(target),backup=backup,before=record['original_hash'],
                         after=current,resolved_target=str(target.resolve())))
    _save_publication_journal(stage,rows)
    restore_publication(stage)
    return str(stage)


def publish_stage(stage,libdir,dropin,recovery_env=None,start_backend=False,defaults_paths=None,require_guard=False,
                  *,client,expected_client=None,env_file=CLIENT_ENV_FILE,kept=None):
    import shutil
    stage=Path(stage);libdir=Path(libdir);dropin=Path(dropin)
    journal=stage/'publication.json'
    if journal.exists() or journal.is_symlink():
        raise ValueError('preload publication journal already exists; recover the previous transaction first')
    outputs=json.loads((stage/'outputs.json').read_text(encoding='utf-8'))
    if not outputs or any(not re.fullmatch(r'libwmp_[A-Za-z0-9_-]+\.so',name) for name in outputs):raise ValueError('invalid staged library list')
    for name,row in outputs.items():
        if (not isinstance(row,dict) or set(row)!={'file','sha256'} or not re.fullmatch(r'[A-Za-z0-9_.-]+',row['file'])
                or not re.fullmatch('[0-9a-f]{64}',row['sha256']) or digest(stage/row['file'])!=row['sha256']):
            raise ValueError('staged library bytes changed before publication: '+name)
    libdir.mkdir(parents=True,exist_ok=True);dropin.parent.mkdir(parents=True,exist_ok=True)
    targets=[(libdir/name,stage/row['file']) for name,row in sorted(outputs.items())]
    # Only this reviewed generation is loaded. Retired libraries in the payload
    # directory must not quietly acquire hooks in the next process.
    libs=sorted(str(t) for t,_ in targets)
    environment = {}
    for key, value in sorted((recovery_env or {}).items()):
        if key != 'WMP_RELEASE_IDENTITY' or not isinstance(value, str) or any(ord(c) < 32 or ord(c) == 127 for c in value):
            raise ValueError('invalid screen service environment')
        environment[key] = value
    # The managed screen suppresses the vendor's unconditional Klipper restart.
    # Some factory images leave Klipper disabled and rely on that screen call
    # for cold boot. A systemd start dependency replaces it without restarting
    # an already-running backend when only the screen is restarted.
    unit = '[Unit]\nWants=klipper.service\nAfter=klipper.service\n\n' if start_backend else ''
    if defaults_paths is not None:
        if not start_backend or set(defaults_paths) != {'helper', 'dropin', 'home'}:
            raise ValueError('Defaults ownership requires the managed backend dependency')
        for value in defaults_paths.values():
            if not isinstance(value, str) or not value.startswith('/') or any(c in value for c in '\n\r\0"%\\'):
                raise ValueError('Invalid defaults service path')
        helper = Path(defaults_paths['helper'])
        backend_dropin = Path(defaults_paths['dropin'])
        helper.parent.mkdir(parents=True, exist_ok=True)
        backend_dropin.parent.mkdir(parents=True, exist_ok=True)
        source = stage / 'factory_defaults.py'
        if not source.is_file() or source.is_symlink():
            raise ValueError('Missing staged defaults helper')
        defaults_unit = stage / 'prospective-defaults-dropin'
        # '-': a failing defaults repair is logged but never stops Klipper from starting.
        defaults_unit.write_text('[Service]\nExecStartPre=-/usr/bin/python3 "' + str(helper)
                                 + '" --home "' + defaults_paths['home'] + '"\n')
        targets.extend([(helper, source), (backend_dropin, defaults_unit)])
        environment['WMP_DEFAULTS_OWNER'] = '1'
    if require_guard and not any(Path(lib).name == 'libwmp_head-config-guard.so' for lib in libs):
        raise ValueError('The head-config-guard library is missing; screen restart blocked')
    environment['WMP_REQUIRE_HEAD_CONFIG_GUARD'] = '1'
    environment['LD_PRELOAD'] = ' '.join(libs)
    # The libraries load only into the client they were checked against. After
    # a vendor firmware update the gate leaves the environment empty and the
    # stock screen starts unmodified.
    client = Path(client)
    if not client.is_file():
        raise ValueError('Screen client not found: ' + str(client))
    client_sha256 = digest(client)
    if expected_client is not None and client_sha256 != expected_client:
        raise ValueError('The touchscreen client differs from the one the screen package supports')
    for value in (str(client), str(env_file)):
        if not value.startswith('/') or any(c in value for c in '\n\r\0"%\\'):
            raise ValueError('Invalid screen gate path')
    gate, gate_config = client_gate_paths(libdir)
    staged_gate = stage/'prospective-client-gate'
    staged_gate.write_text(CLIENT_GATE_SOURCE, encoding='utf-8')
    staged_config = stage/'prospective-client-gate-config'
    staged_config.write_text(json.dumps({'client': str(client), 'sha256': client_sha256,
                                         'output': str(env_file), 'environment': environment},
                                        indent=2, sort_keys=True) + '\n', encoding='utf-8')
    targets.extend([(gate, staged_gate), (gate_config, staged_config)])
    service = ('[Service]\nExecStartPre=-+/usr/bin/python3 "%s" "%s"\nEnvironmentFile=-%s\n'
               % (gate, gate_config, env_file))
    prospective=stage/'prospective-dropin';prospective.write_text(unit+service)
    targets.append((dropin,prospective));rows=[]
    differing=[]
    targets.insert(0,_record_preload_targets(stage,targets,libdir,dropin,defaults_paths,differing))
    # Keep every differing copy before the first write; a failure stops here.
    for target in differing:
        copy=keep_copy(target,target.read_bytes())
        if kept is not None:
            kept.append([target.name,copy])
    for index,(target,source) in enumerate(targets):
        if target.is_symlink() or target.exists() and not target.is_file():raise ValueError('refusing non-regular preload destination: '+str(target))
        backup=None
        if target.exists():
            backup='previous-%d'%index
            shutil.copy2(target,stage/backup)
            _sync_publication_file(stage/backup)
        rows.append(dict(target=str(target.absolute()),backup=backup,
                         before=digest(stage/backup) if backup else None,
                         after=digest(source),resolved_target=str(target.resolve())))
    _save_publication_journal(stage,rows)
    try:
        for (target,source),row in zip(targets,rows):
            if (target.is_symlink() or str(target.resolve())!=row['resolved_target']
                    or (digest(target) if target.exists() else None)!=row['before']):
                raise ValueError('preload destination changed during publication: '+str(target))
            # An interrupted earlier stage may leave an unconfirmed copy.
            # Do not let it block a new, independently journaled installation.
            import tempfile
            fd, name = tempfile.mkstemp(prefix='.'+target.name+'.wmp-new-', dir=target.parent)
            os.close(fd)
            temp = Path(name)
            try:
                shutil.copy2(source,temp)
                _sync_publication_file(temp)
                if (target.is_symlink() or str(target.resolve())!=row['resolved_target']
                        or (digest(target) if target.exists() else None)!=row['before']):
                    raise ValueError('preload destination changed during publication: '+str(target))
                os.replace(temp,target)
            finally:
                if temp.exists():temp.unlink()
            _sync_publication_directory(target.parent)
            if digest(target)!=row['after']:raise ValueError('preload publication readback mismatch')
    except Exception:
        restore_publication(stage)
        raise
    return libs
