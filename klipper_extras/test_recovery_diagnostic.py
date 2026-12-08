"""WMP_RECOVERY_DIAGNOSTIC: a read-only snapshot of what a saved-print Continue
would act on. It reports and never writes, moves or sends G-code."""
import json
from types import SimpleNamespace as NS

import pytest

from test_wm_material import material, FakeCommand  # noqa: F401


@pytest.fixture
def diagnostic(material, tmp_path):
    def status(values):
        return NS(get_status=lambda now: values)
    objects = {
        'print_stats': status({'state': 'standby', 'filename': 'part.gcode'}),
        'toolhead': status({'homed_axes': 'xyz', 'extruder': 'extruder2'}),
        'save_variables': status({'variables': {'current_extruder': 2, 'fail_flag': 0}}),
        'wmp_recovery': status({'z_reference_valid': True}),
        'bed_mesh': status({'profile_name': 'wmp_print'}),
        'gcode': NS(run_script_from_command=lambda script: pytest.fail('diagnostic sent G-code: ' + script),
                    run_script=lambda script: pytest.fail('diagnostic sent G-code: ' + script)),
    }
    original = material.printer.lookup_object
    material.printer.lookup_object = lambda name, default=None: objects.get(name, original(name, default))
    material._material_status()._attachment = lambda now: {'state': 'attached', 'head': 'h2', 'extra': 'ignored'}
    material._recovery_attempt_status = lambda: {'state': 'idle', 'stage': '', 'file': '', 'request': 'not reported'}
    (tmp_path / 'wmp_recovery_checkpoint.json').write_text('{"file": {"path": "part.gcode"}}')
    return material, objects, tmp_path


def run(material):
    command = FakeCommand()
    material.cmd_RECOVERY_DIAGNOSTIC(command)
    prefix = 'WM+ recovery diagnostic: '
    assert command.message.startswith(prefix)
    return json.loads(command.message[len(prefix):])


def test_reports_the_live_state_continue_acts_on(diagnostic):
    material, _, _ = diagnostic
    report = run(material)
    assert report == {
        'print_state': 'standby', 'file': 'part.gcode', 'homed_axes': 'xyz',
        'z_reference_valid': True, 'active_extruder': 'extruder2', 'recorded_head': 2,
        'attachment': {'state': 'attached', 'head': 'h2'}, 'mesh_profile': 'wmp_print',
        'recovery_attempt': {'state': 'idle', 'stage': '', 'file': ''},
        'checkpoint': 'Continue checks the saved print when pressed.'}


def test_writes_nothing_and_sends_no_gcode(diagnostic):
    material, _, tmp_path = diagnostic
    before = {path.name: path.read_bytes() for path in tmp_path.iterdir() if path.is_file()}
    run(material)
    run(material)
    assert {path.name: path.read_bytes() for path in tmp_path.iterdir() if path.is_file()} == before


def test_missing_printer_objects_report_as_absent_instead_of_failing(diagnostic):
    material, objects, _ = diagnostic
    for name in ('wmp_recovery', 'bed_mesh', 'save_variables'):
        objects.pop(name)
    report = run(material)
    assert report['z_reference_valid'] is None and report['mesh_profile'] is None and report['recorded_head'] is None
