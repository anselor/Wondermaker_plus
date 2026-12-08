import configparser
import copy
import io
from pathlib import Path
import pytest
import wmp_recovery_file_envelope as analysis

ROOT=Path(__file__).resolve().parents[1]


@pytest.mark.parametrize('changed', ['START_PRINT', '_WMP_XY_TRAVEL', 'PRINT_END',
                                      '_WMP_PRINT_END_CLEARANCE_AND_WIPE', '_WMP_PRINT_LOWER_BED', '_WMP_PRINT_STOP_PARK',
                                      '_CHANGING_TOOL', '_CHECK_CHANGE_TOOL', '_UNLOCK_TOOL', '_LOCK_TOOL',
                                      '_WMP_TOOL_RETURN_BEGIN', '_WMP_TOOL_RETURN_FINISH'])
def test_contract_is_constant_for_macro_and_transform_edits(changed):
    """Macro and transform sources are not pinned (bfff976): an edit never
    makes file-derived recovery unavailable."""
    parser=configparser.RawConfigParser(strict=False)
    for name in ('offset_calibrate.cfg','macros.cfg','change_macros.cfg','fz-wipe-nozzle.cfg'):
        parser.read(ROOT/'config/live'/name,encoding='utf-8')
    settings={name.lower():dict(parser.items(name)) for name in parser.sections()}
    proof=analysis.effect_contract(settings,dict(analysis.TRANSFORMS))
    assert proof['version']==1
    modified=copy.deepcopy(settings)
    modified['gcode_macro '+changed.lower()]['gcode']+='\nG1 Z200 E5'
    assert analysis.effect_contract(modified,analysis.TRANSFORMS)==proof
    assert analysis.effect_contract(settings,dict(analysis.TRANSFORMS,bed_mesh='f'*64))==proof


def test_inline_quoted_suffix_changes_macro_proof():
    assert analysis.macro_digest('RESPOND MSG="a;b"') != analysis.macro_digest('RESPOND MSG="a;c"')
    assert analysis.macro_digest('RESPOND MSG="a#b"') != analysis.macro_digest('RESPOND MSG="a#c"')


def test_macro_proof_matches_vendor_inline_comment_parsing():
    source = 'G1 X10 ; travel\nRESPOND MSG="a#b" # note\n# whole comment\n'
    parser = configparser.RawConfigParser(inline_comment_prefixes=(';', '#'))
    parser.read_string('[gcode_macro sample]\ngcode:\n' +
                       ''.join('  ' + line + '\n' for line in source.splitlines()))
    loaded = parser.get('gcode_macro sample', 'gcode')
    assert analysis.macro_digest(source) == analysis.macro_digest(loaded)
    assert analysis.macro_digest(source) != analysis.macro_digest(source + 'G1 Z200 E5\n')

@pytest.mark.parametrize('started,ended', [(False,False),(True,False),(True,True)])
def test_membership_move_shortcut_matches_full_dialect(started,ended):
    import random
    rng=random.Random(419)
    lines=['G1', 'g0 X1 Y2 E.5 F12000', 'G1 X1 X2', 'G1 X1e999',
           'G1 X'+'9'*310, 'G1 Xnan', 'G1 X1Y2', 'G1 X١٢', 'G1 x1',
           'G1 E1 X2', 'G1 X1 ; non-ASCII comment: café', 'G01 X1',
           'G1 X1 # comment', 'T3', 'START_PRINT INITIAL_TOOL=2', 'PRINT_END']
    for _ in range(2000):
        keys=rng.sample('XYZEF',rng.randrange(6))
        if rng.randrange(2): keys.sort(key='XYZEF'.index)
        values=['0','-1.25','+.5','123456.','0001','+0.00003','1e3','nan']
        lines.append(rng.choice(['G0','G1','g1'])+''.join(
            rng.choice([' ','  ','\t'])+key+rng.choice(values) for key in keys))
    for source in lines:
        raw=(source+'\n').encode('utf-8')
        line=raw.split(b';',1)[0].decode('ascii',errors='replace').strip()
        try:
            if '\ufffd' in line: raise ValueError('nonascii')
            analysis.classified_command(line,started,ended)
            expected=True
        except (ValueError,UnicodeError):expected=False
        scan=analysis.ToolUsage();scan.started=started;scan.ended=ended
        scan.feed(raw)
        assert (not scan.error)==expected,source


@pytest.mark.parametrize('name,previous', [
    ('_WMP_TOOL_RETURN_BEGIN', '8c794eec2350652e75ea46ace1eb3f0f832682a25914708b1dddf271b16e1a75'),
    ('_WMP_TOOL_RETURN_FINISH', '66a330b655f72f0073a97f5c8027d3ce3ddd978c89b7049a2048cbb131119873')])
def test_identification_completion_changes_only_nonmotion_bookkeeping(name, previous):
    parser = configparser.RawConfigParser(strict=False)
    parser.read(ROOT / 'config/live/change_macros.cfg', encoding='utf-8')
    body = parser.get('gcode_macro ' + name, 'gcode')
    without_result = '\n'.join(line for line in body.splitlines()
        if 'SET_GCODE_VARIABLE MACRO=_WMP_TOOL_RETURN_BEGIN VARIABLE=completed_success ' not in line)
    # Owner-scope qualification is independent of identification bookkeeping.
    without_result = without_result.replace(
        'printer.AFC is not defined and (printer.openace is not defined or printer.wm_material.physical_head_service|default(false))',
        'printer.openace is not defined and printer.AFC is not defined')
    assert analysis.macro_digest(without_result) == previous


@pytest.mark.parametrize('name,previous', [
    ('_UNLOCK_TOOL', '2119c0871dbecdf731f4489fae0b8634129b37f0871c40ab34a0eff349df8de1'),
    ('_LOCK_TOOL', '2489426a662aa602651ea41ba638a53deb42de447def315f845e9b62621f9c3c')])
def test_coupling_region_changes_only_invocation_bookkeeping(name, previous):
    import re
    parser = configparser.RawConfigParser(strict=False)
    parser.read(ROOT / 'config/live/change_macros.cfg', encoding='utf-8')
    body = parser.get('gcode_macro ' + name, 'gcode')
    pattern = r'(?m)^[ \t]*\{% if printer\.wm_material is defined and printer\.openace is not defined and printer\.AFC is not defined %\}\n[ \t]*_WMP_COUPLING_(?:BEGIN|END)[^\n]*\n[ \t]*\{% endif %\}\n?'
    original, count = re.subn(pattern, '', body)
    # The dock release settle (stock route with openACE) is observation only.
    settle = r'(?m)^[ \t]*\{% if printer\.wm_material is defined and printer\.AFC is not defined and printer\.openace is defined and not printer\.wm_material\.physical_head_service\|default\(false\) %\}\n[ \t]*_WMP_SETTLE_DOCK_RELEASE HEAD=\{target_tool\}\n[ \t]*\{% endif %\}\n?'
    original, settled = re.subn(settle, '', original)
    assert settled == (1 if name == '_LOCK_TOOL' else 0)
    assert count == 2 and analysis.macro_digest(original) == previous
