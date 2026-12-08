"""KEEP-MOTORS-LOCKED (owner, 2026-12-05): print end and cancel leave the motors
locked; idle_timeout turns them off later, except during a pause or a running
WM+ filament, head or calibration operation."""
import configparser

import pytest

from test_config_macros import templates, ROOT
from test_screen_config_reconcile import printer, apply_plan  # noqa: F401
import reconcile_screen_config as reconcile


def macro_source(name):
    parser = configparser.RawConfigParser(strict=False)
    parser.read(ROOT / 'config/live/macros.cfg', encoding='utf-8')
    return parser.get('gcode_macro ' + name, 'gcode')


@pytest.mark.parametrize('name', ['PRINT_END', 'CANCEL_PRINT'])
def test_print_end_and_cancel_leave_the_motors_locked_and_heaters_off(name):
    lines = [line.split('#', 1)[0].split(';', 1)[0].strip() for line in macro_source(name).splitlines()]
    assert 'M84' not in lines and 'M18' not in lines
    assert 'TURN_OFF_HEATERS' in lines and 'M107' in lines


def idle(**state):
    printer = {'save_variables': {'variables': {'thr_number': 4}},
               'pause_resume': {'is_paused': state.get('paused', False)},
               'wm_material': {'filament_operation': {'state': state.get('filament', 'complete')},
                               'toolhead_operation': {'state': state.get('toolhead', '')},
                               'preload': {'holding': state.get('holding', False)}},
               'wmp_recovery': {'calibration_active': state.get('calibration', False),
                                'calibration_attempt': state.get('attempt', {}),
                                'nozzle_scrub': {'phase': state.get('scrub', 'idle')}}}
    if 'openace' in state:
        printer['openace'] = state['openace']
    script = templates(ROOT / 'config/live')['idle_timeout'].render(printer=printer)
    return [line.strip() for line in script.splitlines() if line.strip()]


def test_idle_timeout_turns_heaters_and_motors_off():
    lines = idle()
    assert lines[0] == 'M118 Idle timeout, all heaters off'
    assert ['SET_HEATER_TEMPERATURE HEATER=extruder%s TARGET=0' % ('' if i == 0 else i) for i in range(4)] == lines[1:5]
    assert lines[-1] == 'M84'


@pytest.mark.parametrize('state', [dict(paused=True), dict(filament='running'), dict(filament='pending'),
                                   dict(toolhead='running'), dict(calibration=True),
                                   # Offsets calibration waiting at the scrub prompt (2026-12-06 07:56).
                                   dict(attempt={'state': 'pending'}, scrub='heating'),
                                   # Waiting on the recheck page or for Save/Discard between stages.
                                   dict(attempt={'state': 'pending', 'offset_stage': True}),
                                   dict(scrub='positioning'),
                                   # AUTO-PRELOAD: a head holds inserted filament; never let go by itself.
                                   dict(holding=True)])
def test_idle_timeout_keeps_motors_on_while_paused_or_busy(state):
    lines = idle(**state)
    assert 'M84' not in lines
    assert sum(line.startswith('SET_HEATER_TEMPERATURE') for line in lines) == 4  # heaters as the vendor's


def test_idle_timeout_without_wm_material_still_turns_motors_off():
    printer = {'save_variables': {'variables': {'thr_number': 1}}, 'pause_resume': {'is_paused': False}}
    script = templates(ROOT / 'config/live')['idle_timeout'].render(printer=printer)
    assert script.split()[-1] == 'M84'


def test_generated_runtime_file_owns_idle_timeout_gcode_with_a_comment(printer):
    planned = reconcile.plan(ROOT, printer)
    generated = next(change['after'].decode() for change in planned['changes'] if change['file'] == reconcile.FILENAME)
    assert ('# WM+ owns this gcode: it turns the motors off when idle, since print end leaves them locked.\n'
            '[idle_timeout]\n') in generated
    parser = configparser.RawConfigParser(strict=False)
    parser.read_string(generated)
    assert parser.options('idle_timeout') == ['gcode'] and 'M84' in parser.get('idle_timeout', 'gcode')
    apply_plan(printer, planned)
    assert not reconcile.plan(ROOT, printer)['changes']  # stable on reinstall
    # Uninstall gives the vendor idle_timeout back unchanged.
    removal = reconcile.removal_plan(ROOT, printer)
    apply_plan(printer, removal)
    import preload_bundle as bundle
    active = bundle.read_active_config(printer / 'printer.cfg')
    assert 'M84' not in active.get('idle_timeout', 'gcode')


@pytest.mark.parametrize('openace, motors_off', [({'operation': {'kind': 'select', 'id': 'oa-1'}}, False),
                                                 ({'operation': None}, True),
                                                 ({}, True)])
def test_idle_timeout_keeps_motors_on_during_an_openace_operation(openace, motors_off):
    lines = idle(openace=openace)
    assert ('M84' in lines) is motors_off
    assert sum(line.startswith('SET_HEATER_TEMPERATURE') for line in lines) == 4


def test_idle_timeout_without_an_openace_object_turns_motors_off():
    assert 'M84' in idle()  # idle() adds no openace object unless asked


@pytest.mark.parametrize('attempt', [{'state': 'saved'}, {'state': 'failed'}, {'state': 'complete'}, {}])
def test_idle_timeout_turns_motors_off_after_a_finished_calibration(attempt):
    assert idle(attempt=attempt, scrub='ended')[-1] == 'M84'
