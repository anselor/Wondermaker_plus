"""A user-requested print cancel ends with one plain line, not "!!" errors."""
import importlib.util
from pathlib import Path
from types import SimpleNamespace as NS

import pytest

from wmp_stop_points import StopPoints

VENDOR = Path(__file__).resolve().parents[1] / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/gcode.py'
STOP = 'Print cancellation requested; stopped while heating Head 3'


@pytest.fixture
def dispatch():
    if not VENDOR.is_file():
        pytest.skip('vendor 1.1.13 gcode.py not extracted')
    spec = importlib.util.spec_from_file_location('quiet_cancel_vendor_gcode', VENDOR)
    vendor = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(vendor)
    gcode = vendor.GCodeDispatch.__new__(vendor.GCodeDispatch)
    out, events = [], []
    gcode.printer = NS(quick_stop_flag=False, send_event=events.append,
                       invoke_shutdown=lambda message: pytest.fail(message))
    gcode.output_callbacks = [out.append]
    gcode.is_fileinput = False
    gcode.gcode_handlers = {}
    import contextlib
    gcode.mutex = contextlib.nullcontext()
    cancel = {'live': True}
    attempt = {'request': 'a' * 32, 'state': 'pending', 'cancel_requested': True}
    calibration = NS(executing=attempt, _current_attempt=attempt)
    recovery = NS(calibration=calibration)
    objects = {'gcode': gcode, 'wmp_recovery': recovery}
    material = NS(printer=NS(lookup_object=lambda name, default=None: objects.get(name, default)),
                  stop_requested=lambda: {'scope': 'print', 'cancel_id': 'first'} if cancel['live'] else None)
    stops = StopPoints(material)
    stops._install_quiet_stop_errors()
    def heat(command):
        raise gcode.error(heat.message)
    heat.message = STOP
    gcode.gcode_handlers['M109'] = heat
    gcode.gcode_handlers['START_PRINT'] = lambda command: gcode.run_script_from_command('M109 S220')
    return NS(gcode=gcode, out=out, events=events, cancel=cancel, heat=heat, stops=stops, attempt=attempt)


def test_nested_stop_gives_one_plain_line_and_still_unwinds(dispatch):
    with pytest.raises(dispatch.gcode.error):
        dispatch.gcode.run_script('START_PRINT')
    assert dispatch.out == ['// Print cancelled while heating Head 3']
    assert dispatch.events == ['gcode:command_error', 'gcode:command_error']


def test_a_real_fault_during_a_cancel_is_still_an_error(dispatch):
    dispatch.heat.message = 'Heater extruder2 not heating at expected rate'
    with pytest.raises(dispatch.gcode.error):
        dispatch.gcode.run_script('START_PRINT')
    assert dispatch.out.count('!! Heater extruder2 not heating at expected rate') == 2


def test_stop_text_without_a_live_cancel_is_an_error(dispatch):
    dispatch.cancel['live'] = False
    with pytest.raises(dispatch.gcode.error):
        dispatch.gcode.run_script('START_PRINT')
    assert dispatch.out.count('!! ' + STOP) == 2


def test_a_later_cancel_reports_its_own_line(dispatch):
    with pytest.raises(dispatch.gcode.error):
        dispatch.gcode.run_script('START_PRINT')
    dispatch.cancel['live'] = False
    dispatch.cancel['live'] = True  # a new cancel record
    dispatch.stops.material.stop_requested = lambda: {'scope': 'print', 'cancel_id': 'second'}
    with pytest.raises(dispatch.gcode.error):
        dispatch.gcode.run_script('START_PRINT')
    assert dispatch.out == ['// Print cancelled while heating Head 3'] * 2


def test_wrap_installs_once_and_passes_through_an_unexpected_signature():
    gcode = NS(_respond_error=lambda msg, extra: None)
    material = NS(printer=NS(lookup_object=lambda name, default=None: gcode), stop_requested=lambda: None)
    stops = StopPoints(material)
    original = gcode._respond_error
    stops._install_quiet_stop_errors()
    assert gcode._respond_error is original  # two-argument signature: not wrapped
    gcode2 = NS(_respond_error=lambda msg: None)
    material.printer = NS(lookup_object=lambda name, default=None: gcode2)
    stops = StopPoints(material)
    stops._install_quiet_stop_errors()
    first = gcode2._respond_error
    stops._install_quiet_stop_errors()
    StopPoints(material)._install_quiet_stop_errors()  # a new instance after restart
    assert gcode2._respond_error is first


CAL_STOP = 'Calibration cancellation requested; stopped before Y homing'


def test_calibration_cancel_gives_one_plain_line(dispatch):
    dispatch.cancel['live'] = False  # no print; a calibration was cancelled
    dispatch.heat.message = CAL_STOP
    for _ in range(2):  # the vendor worker may retry the stage
        with pytest.raises(dispatch.gcode.error):
            dispatch.gcode.run_script('START_PRINT')
    assert dispatch.out == ['// Calibration cancelled before Y homing']


def test_homing_cancel_gives_one_plain_line(dispatch):
    dispatch.cancel['live'] = False
    dispatch.attempt['operation'] = 'home'
    dispatch.heat.message = 'Homing cancellation requested; stopped before Z homing'
    with pytest.raises(dispatch.gcode.error):
        dispatch.gcode.run_script('START_PRINT')
    assert dispatch.out == ['// Homing cancelled before Z homing']


def test_calibration_stop_text_without_a_requested_cancel_is_an_error(dispatch):
    dispatch.cancel['live'] = False
    dispatch.attempt['cancel_requested'] = False
    dispatch.heat.message = CAL_STOP
    with pytest.raises(dispatch.gcode.error):
        dispatch.gcode.run_script('START_PRINT')
    assert dispatch.out.count('!! ' + CAL_STOP) == 2


def test_real_fault_during_a_calibration_cancel_is_an_error(dispatch):
    dispatch.cancel['live'] = False
    dispatch.heat.message = 'Probe triggered prior to movement'
    with pytest.raises(dispatch.gcode.error):
        dispatch.gcode.run_script('START_PRINT')
    assert dispatch.out.count('!! Probe triggered prior to movement') == 2
