"""Bed clearance after ZRU-C016 and the idle Raise bed lift, with openACE installed."""
import json
from types import SimpleNamespace as NS

import pytest

from test_bottom_z import harness, module, rail


@pytest.fixture
def idle(tmp_path):
    extra, gcmd, calls, objects, events, callbacks, th, settings = harness()
    printer = extra.printer
    objects['openace'] = object()  # openACE is installed; it does not block bed clearance.
    objects['virtual_sdcard'] = NS(get_status=lambda now: {'is_active': False})
    objects['wm_material'] = NS(_material_operation_active=lambda kind: False,
                                _attachment=lambda now: {'state': 'attached', 'head': 'h0'})
    settings['bed_mesh'] = {'mesh_min': [10., 10.], 'mesh_max': [290., 290.]}
    printer.is_shutdown = lambda: False
    printer.get_start_args = lambda: {'config_file': str(tmp_path / 'printer.cfg'),
                                      'start_reason': 'firmware_restart'}
    extra.calibration.active = False
    extra.calibration.probe_editor.busy = lambda: False
    return extra, printer, objects, th, tmp_path


def stall(printer, extra, seeking=True):
    if seeking:
        extra._home_begin(None, [rail('stepper_z')])  # the bed is moving down in a Z seek
    printer.get_state_message = lambda: (module.BottomZ.PLATFORM_STALL, 'shutdown')
    extra._handle_shutdown()


def restart(printer):
    restarted = module.BottomZ.__new__(module.BottomZ)
    restarted.printer, restarted.clearance = printer, {}
    restarted._restore_platform_stall()
    return restarted


def test_platform_stall_offer_survives_restart_with_openace(idle):
    extra, printer, objects, th, tmp_path = idle
    stall(printer, extra)
    assert extra.platform_stall_pending
    extra._save_platform_stall()
    assert json.loads((tmp_path / '.wmp-platform-stall.json').read_text())['observed'] > 0
    restarted = restart(printer)
    assert restarted.clearance['state'] == 'blocked' and restarted.clearance['origin'] == 'platform_stall'
    assert not (tmp_path / '.wmp-platform-stall.json').exists()


@pytest.mark.parametrize('condition', ['printing', 'paused', 'sd_active'])
def test_platform_stall_offer_needs_an_idle_printer(idle, condition):
    extra, printer, objects, th, tmp_path = idle
    if condition == 'printing':
        objects['print_stats'] = NS(get_status=lambda now: {'state': 'printing'})
    elif condition == 'paused':
        objects['pause_resume'] = NS(get_status=lambda now: {'is_paused': True})
    else:
        objects['virtual_sdcard'] = NS(get_status=lambda now: {'is_active': True})
    stall(printer, extra)
    assert not extra.platform_stall_pending


def raising(extra, objects, th, monkeypatch, lifts):
    toolhead = objects['toolhead']
    toolhead.get_kinematics = lambda: NS(rails=[None, None, NS(get_range=lambda: (-5., 305.))])
    toolhead.manual_move = lambda pos, speed: None
    objects['homing'] = NS(cmd_G28=lambda gcmd: None)
    def raise_for_clearance(printer, homing_move, **kwargs):
        lifts.append(kwargs['lift_mm'])
        kwargs['report_progress'](kwargs['lift_mm'])
        return 'travel_limit'
    monkeypatch.setattr(module, 'raise_for_clearance', raise_for_clearance)
    objects['homing'].cmd_G28.__globals__['HomingMove'] = object()
    extra.xy_homing = NS(cmd_home=lambda gcmd, extra_guard=None: th.update(homed_axes='xy'))
    return NS(error=ValueError, get_float=lambda key, minval=None: 25.)


def test_idle_unhomed_printer_without_a_fault_offers_no_raise(idle, monkeypatch):
    extra, printer, objects, th, tmp_path = idle
    lifts = []
    gcmd = raising(extra, objects, th, monkeypatch, lifts)
    assert extra.get_status(0)['bed_raise_available'] is False
    with pytest.raises(ValueError, match='only after the bed fails to lower'):
        extra.cmd_raise_clearance(gcmd)
    assert lifts == [] and extra.clearance == {}


def test_platform_stall_offer_raises_25_mm_first(idle, monkeypatch):
    extra, printer, objects, th, tmp_path = idle
    lifts = []
    gcmd = raising(extra, objects, th, monkeypatch, lifts)
    stall(printer, extra)
    extra._save_platform_stall()
    extra.clearance = restart(printer).clearance
    assert extra.get_status(0)['bed_raise_available'] is True
    assert extra.get_status(0)['clearance_home'] is True
    extra.cmd_raise_clearance(gcmd)
    assert lifts == [25.]
    assert extra.clearance['origin'] == 'platform_stall' and extra.clearance['state'] == 'clear'
    assert extra.clearance['raised_mm'] == 25.
    assert extra.get_status(0)['bed_raise_available'] is True  # Raise more stays offered.


def test_stall_outside_a_z_seek_makes_no_offer(idle):
    extra, printer, objects, th, tmp_path = idle
    # The stock Z home keeps the stall sensor armed for its G1 Z7 raise.
    extra._home_begin(None, [rail('stepper_z')])
    extra._home_end(None, [rail('stepper_z')])
    stall(printer, extra, seeking=False)
    assert not extra.platform_stall_pending
    extra._save_platform_stall()
    assert restart(printer).clearance == {}


@pytest.mark.parametrize('state', ['blocked', 'clear', 'contact', 'probe_unsettled'])
def test_completed_z_home_ends_every_fault_offer(idle, state):
    extra, printer, objects, th, tmp_path = idle
    extra.clearance = dict(ticket='t', sequence=0, state=state, origin='platform_stall',
                           raised_mm=0., target_mm=0.)
    extra.platform_stall_pending = True
    extra._home_begin(None, [rail('stepper_z')])
    extra._home_end(None, [rail('stepper_z')])
    assert extra.clearance == {} and not extra.platform_stall_pending
    status = extra.get_status(0)
    assert status['bed_raise_available'] is False and status['clearance_home'] is False


def test_bottom_switch_miss_offer_is_a_fault_origin(idle):
    extra, printer, objects, th, tmp_path = idle
    extra.clearance = dict(ticket='t', sequence=0, state='blocked', origin='bottom_switch',
                           raised_mm=0., target_mm=0.)
    assert extra.get_status(0)['bed_raise_available'] is True
    extra.clearance['origin'] = 'manual'  # records from older builds
    assert extra.get_status(0)['bed_raise_available'] is False


def test_raise_bed_is_refused_when_z_is_homed(idle):
    extra, printer, objects, th, tmp_path = idle
    th['homed_axes'] = 'xyz'
    assert extra.get_status(0)['bed_raise_available'] is False
    with pytest.raises(ValueError, match='only after the bed fails to lower'):
        extra.cmd_raise_clearance(NS(error=ValueError, get_float=lambda key, minval=None: 25.))
    assert extra.clearance == {}


@pytest.mark.parametrize('pressed', [True, False])
def test_bottom_home_logs_the_bottom_switch_before_the_seek(idle, caplog, pressed):
    extra, printer, objects, th, tmp_path = idle
    endstop = NS(query_endstop=lambda print_time: int(pressed))
    objects['toolhead'].get_kinematics = lambda: NS(rails=[None, None, NS(get_endstops=lambda: [(endstop, 'z')])])
    objects['toolhead'].get_last_move_time = lambda: 1.
    with caplog.at_level('INFO'):
        extra.cmd_home(NS(error=ValueError, get=lambda key, default='': default,
                          respond_info=lambda text: None))
    assert ('bottom switch %s before the seek' % ('pressed' if pressed else 'open')) in caplog.text


def test_bottom_switch_miss_in_the_wmp_seek_records_a_fault_offer(idle, monkeypatch):
    from contextlib import contextmanager
    extra, printer, objects, th, tmp_path = idle
    @contextmanager
    def reference(native, allow_missed=False):
        assert allow_missed
        yield
    monkeypatch.setattr(extra, '_native_bottom_reference', reference)
    def native_home(gcmd):
        extra._home_begin(None, [rail('stepper_z')])
        raise module.BottomSwitchMissed()
    objects['homing'] = NS(cmd_G28=native_home)
    objects['toolhead'].get_kinematics = lambda: NS(note_z_not_homed=lambda: None, rails=[None, None, NS(
        get_endstops=lambda: [(NS(query_endstop=lambda t: 0), 'z')])])
    objects['toolhead'].get_last_move_time = lambda: 1.
    extra.calibration.executing = {'clearance_recovery': True, 'request': 'a' * 32}
    with pytest.raises(ValueError, match='could not reach the bottom switch'):
        extra.cmd_home(NS(error=ValueError, get=lambda key, default='': default,
                          respond_info=lambda text: None))
    assert extra.clearance['origin'] == 'bottom_switch' and extra.clearance['state'] == 'blocked'
    assert not extra.z_seek
    assert extra.get_status(0)['clearance_home'] is True
