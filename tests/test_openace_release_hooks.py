"""OA-REL02 hooks: WM+ macros openACE may call, naming no openACE object or file."""
import re
from pathlib import Path

import jinja2
import pytest

ROOT = Path(__file__).resolve().parents[1]
MACROS = ROOT / 'config/live/macros.cfg'


def section(name):
    text = MACROS.read_text(encoding='utf-8')
    match = re.search(r'(?ms)^\[gcode_macro ' + re.escape(name) + r'\]\n(.*?)(?=^\[|\Z)', text)
    assert match, name
    return match.group(1)


def render(name, printer, params, rawparams=''):
    body = section(name)
    code = re.search(r'(?ms)^gcode:\n(.*)', body).group(1)
    script = '\n'.join(line.split('#', 1)[0] for line in code.splitlines())
    env = jinja2.Environment('{%', '%}', '{', '}', undefined=jinja2.StrictUndefined)
    return [line.strip() for line in env.from_string(script).render(
        printer=printer, params=params, rawparams=rawparams).splitlines() if line.strip()]


@pytest.mark.parametrize('valid,expected', [(False, ['_WMP_HOME_Z_BOTTOM']), (True, [])])
@pytest.mark.parametrize('axis', ['Z', 'XYZ', 'X', ''])
def test_pre_home_establishes_bottom_z_only_when_the_reference_is_invalid(valid, expected, axis):
    printer = {'wmp_recovery': {'z_reference_valid': valid}}
    params = {'AXIS': axis} if axis else {}
    assert render('_OPENACE_PRE_HOME', printer, params) == expected


def test_hold_resume_passes_its_parameters_to_the_retry_command():
    body = section('_WMP_OPENACE_HOLD_RESUME')
    assert re.search(r'(?m)^variable_openace_hold_resume:\s*True\s*$', body)
    assert 'rename_existing' not in body
    assert render('_WMP_OPENACE_HOLD_RESUME', {}, {'TOOL': '2'}, 'TOOL=2 ID=abc') == [
        'WMP_RECOVERY_RETRY_TOOL TOOL=2 ID=abc']


@pytest.mark.parametrize('name', ['_OPENACE_PRE_HOME', '_WMP_OPENACE_HOLD_RESUME'])
def test_hooks_name_no_openace_object_or_file(name):
    body = section(name).replace('variable_openace_hold_resume', '')
    assert 'openace' not in body.lower()
    assert 'rename_existing' not in body


def test_hooks_are_published_in_the_managed_configuration(tmp_path):
    import shutil
    import sys
    sys.path.insert(0, str(ROOT / 'tools'))
    import reconcile_screen_config as reconcile
    printer = tmp_path / 'config'
    shutil.copytree(ROOT / 'config/stock', printer)
    planned = reconcile.plan(ROOT, printer)
    managed = next(c['after'] for c in planned['changes'] if c['file'] == reconcile.FILENAME).decode()
    assert '[gcode_macro _OPENACE_PRE_HOME]' in managed
    assert '[gcode_macro _WMP_OPENACE_HOLD_RESUME]' in managed
