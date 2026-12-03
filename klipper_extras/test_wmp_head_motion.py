"""Physical head execution receipts; no filament-manager or journal ownership."""
from types import SimpleNamespace as NS
import copy

import pytest

from wmp_printer_motion import PrinterHeadMotion


@pytest.fixture
def machine():
    state = dict(attachment=dict(state='attached', head='h1'), print_state='standby',
                 parser=dict(absolute_coordinates=False, absolute_extrude=False,
                             speed=1800., speed_factor=.75),
                 saved=dict(fail_flag=0, is_nozzle_setting=0), fail={},
                 observed_error=False, active='extruder1', flow=.9)
    commands = []

    def run(command):
        commands.append(command)
        if command in state['fail']:
            raise state['fail'][command]
        if command == '_CHANGE_TOOL T=2':
            state.update(attachment=dict(state='attached', head='h2'),
                         active='extruder2', flow=1.1)
        elif command == 'PARK_CURRENT_TOOL':
            state['attachment'] = dict(state='empty', head='')

    objects = {
        'gcode': NS(run_script_from_command=run),
        'gcode_move': NS(get_status=lambda now: state['parser']),
        'toolhead': NS(get_status=lambda now: dict(max_accel=3000.)),
        'print_stats': NS(get_status=lambda now: dict(state=state['print_state'])),
        'save_variables': NS(get_status=lambda now: dict(variables=state['saved'])),
        'gcode_macro _CHANGE_TOOL': object(), 'gcode_macro PARK_CURRENT_TOOL': object(),
    }
    printer = NS(lookup_object=lambda key, default=None: objects.get(key, default),
                 get_reactor=lambda: NS(monotonic=lambda: 1.))

    def observe(now):
        if state['observed_error'] and commands:
            raise RuntimeError('sensor read failed')
        return dict(state['attachment'])

    return PrinterHeadMotion(printer, observe), state, commands, objects


@pytest.fixture
def paused_machine(machine):
    motion, state, commands, objects = machine
    motion.allow_paused = True
    state.update(print_state='paused', homed_axes='xyz', z_reference=True, paused=True)
    state['saved'].update({'box_modify_t%d_backup' % index: index for index in range(4)})
    state['resume'] = dict(resume_temperature0=220., resume_temperature1=230., resume_temperature2=210.,
                           resume_temperature3=0., resume_bed=60., zhop=10., fan=128., afan=0., airfan=0.)
    saved = dict(absolute_coord=True, absolute_extrude=True, base_position=[0., 0., 0., 20.],
                 last_position=[50., 60., 30., 100.], homing_position=[0., 0., 0., 0.],
                 speed=35., speed_factor=1./60., extrude_factor=.9)
    objects['gcode_move'].saved_states = {name: copy.deepcopy(saved) for name in ('PAUSE', 'PAUSEPARK', 'PAUSE_STATE')}
    objects['toolhead'].get_status = lambda now: dict(max_accel=3000., homed_axes=state['homed_axes'])
    objects['virtual_sdcard'] = NS(current_file=NS(closed=False), file_position=123,
                                  is_active=lambda: False, is_cmd_from_sd=lambda: False)
    objects['pause_resume'] = NS(get_status=lambda now: dict(is_paused=state['paused']))
    objects['wmp_recovery'] = NS(get_status=lambda now: dict(z_reference_valid=state['z_reference']))
    objects['gcode_macro RESUME'] = NS(get_status=lambda now: state['resume'])
    return motion, state, commands, objects


def test_paused_take_and_dock_preserve_printer_file_and_return_intent(paused_machine):
    motion, state, commands, objects = paused_machine
    before = copy.deepcopy(objects['gcode_move'].saved_states)
    recipe = copy.deepcopy(state['resume'])
    stream = objects['virtual_sdcard'].current_file
    take = motion.move('h2', 'take', 'paused-take')
    dock = motion.move('h2', 'dock', 'paused-dock')
    assert take['attachment'] == dict(state='attached', head='h2')
    assert dock['attachment'] == dict(state='empty', head=None)
    assert take['parser'] == dock['parser'] == 'restored'
    assert objects['gcode_move'].saved_states == before and state['resume'] == recipe
    assert objects['virtual_sdcard'].current_file is stream and objects['virtual_sdcard'].file_position == 123
    assert state['paused'] is True and state['print_state'] == 'paused'
    assert [state['saved']['box_modify_t%d_backup' % index] for index in range(4)] == list(range(4))
    assert not any(command.startswith(('G28', 'RESUME', 'M24', 'G1 E', 'SET_HEATER_TEMPERATURE')) for command in commands)


@pytest.mark.parametrize('invalid', ['frame', 'z_reference', 'file', 'position', 'pause', 'active', 'return_state', 'return_nan', 'mapping', 'recipe'])
def test_paused_head_refuses_missing_return_intent_before_motion(paused_machine, invalid):
    motion, state, commands, objects = paused_machine
    if invalid == 'frame': state['homed_axes'] = 'xy'
    elif invalid == 'z_reference': state['z_reference'] = False
    elif invalid == 'file': objects['virtual_sdcard'].current_file.closed = True
    elif invalid == 'position': objects['virtual_sdcard'].file_position = -1
    elif invalid == 'pause': state['paused'] = False
    elif invalid == 'active': objects['virtual_sdcard'].is_active = lambda: True
    elif invalid == 'return_state': del objects['gcode_move'].saved_states['PAUSE_STATE']
    elif invalid == 'return_nan': objects['gcode_move'].saved_states['PAUSE']['last_position'][0] = float('nan')
    elif invalid == 'mapping': state['saved']['box_modify_t0_backup'] = 99
    else: del state['resume']['resume_bed']
    with pytest.raises(ValueError) as caught:
        motion.move('h2', 'take', 'paused-take')
    assert commands == [] and caught.value.head_change_result['dispatch'] == 'not_submitted'


@pytest.mark.parametrize('change', ['file', 'position', 'return_state', 'mapping', 'recipe', 'frame', 'pause'])
def test_paused_head_context_drift_retains_unknown_without_recreating_old_job(paused_machine, change):
    motion, state, commands, objects = paused_machine
    run = objects['gcode'].run_script_from_command
    def dispatch(command):
        run(command)
        if command == '_CHANGE_TOOL T=2':
            if change == 'file': objects['virtual_sdcard'].current_file = NS(closed=False)
            elif change == 'position': objects['virtual_sdcard'].file_position += 1
            elif change == 'return_state': objects['gcode_move'].saved_states['PAUSE']['last_position'][0] += 1
            elif change == 'mapping': state['saved']['box_modify_t0_backup'] = 2
            elif change == 'recipe': state['resume']['resume_bed'] = 80
            elif change == 'frame': state['homed_axes'] = 'xy'
            else: state['paused'] = False
    objects['gcode'].run_script_from_command = dispatch
    with pytest.raises(ValueError) as caught:
        motion.move('h2', 'take', 'paused-take')
    assert commands == ['SAVE_VARIABLE VARIABLE=current_extruder VALUE=1', '_CHANGE_TOOL T=2']
    result = caught.value.head_change_result
    assert result['dispatch'] == 'submitted' and result['parser'] == result['barrier'] == 'failed'


def test_paused_native_failure_preserves_pause_and_first_error(paused_machine):
    motion, state, commands, objects = paused_machine
    before = copy.deepcopy(objects['gcode_move'].saved_states)
    original = RuntimeError('native coupling failure')
    state['fail']['_CHANGE_TOOL T=2'] = original
    with pytest.raises(RuntimeError) as caught:
        motion.move('h2', 'take', 'paused-take')
    assert caught.value is original and original.head_change_result['barrier'] == 'settled'
    assert original.head_change_result['parser'] == 'restored'
    assert objects['gcode_move'].saved_states == before and state['paused'] is True


def test_take_retains_new_head_calibration_and_restores_caller_modes(machine):
    motion, state, commands, _ = machine
    result = motion.move('h2', 'take', 'run-1')
    assert result == dict(execution_id='run-1', head='h2', action='take',
                         dispatch='completed', barrier='settled', parser='restored',
                         attachment=dict(state='attached', head='h2'), reason='')
    assert commands == ['SAVE_VARIABLE VARIABLE=current_extruder VALUE=1',
                        '_CHANGE_TOOL T=2', 'M400', 'SET_VELOCITY_LIMIT ACCEL=3000',
                        'M220 S75', 'G1 F1800', 'G91', 'M83']
    assert state['active'] == 'extruder2' and state['flow'] == 1.1


def test_dock_verifies_empty_and_keeps_active_extruder(machine):
    motion, state, _, _ = machine
    result = motion.move('h1', 'dock', 'run-1')
    assert result['attachment'] == dict(state='empty', head=None)
    assert result['dispatch'] == 'completed'
    assert state['active'] == 'extruder1'


def test_empty_dock_has_no_commands(machine):
    motion, state, commands, _ = machine
    state['attachment'] = dict(state='empty', head='')
    result = motion.move('h1', 'dock', 'run-1')
    assert commands == []
    assert (result['dispatch'], result['barrier'], result['parser']) == (
        'not_submitted', 'not_needed', 'not_needed')


@pytest.mark.parametrize('invalid', ['unknown', 'other_head', 'printing', 'paused',
                                     'file_active', 'setup_mode', 'macro', 'parser', 'zero_feed'])
def test_refusal_has_no_physical_effect(machine, invalid):
    motion, state, commands, objects = machine
    if invalid == 'unknown': state['attachment'] = dict(state='unknown', head=None)
    elif invalid in ('printing', 'paused'): state['print_state'] = invalid
    elif invalid == 'file_active': objects['virtual_sdcard'] = NS(is_active=lambda: True)
    elif invalid == 'setup_mode': state['saved']['is_nozzle_setting'] = 1
    elif invalid == 'macro': del objects['gcode_macro _CHANGE_TOOL']
    elif invalid == 'parser': state['parser']['absolute_extrude'] = None
    elif invalid == 'zero_feed': state['parser']['speed'] = 0
    with pytest.raises(ValueError):
        motion.move('h2', 'dock' if invalid == 'other_head' else 'take', 'run-1')
    assert commands == []


@pytest.mark.parametrize('failure', ['macro', 'barrier', 'restore', 'observation', 'save'])
def test_failure_preserves_truthful_partial_result(machine, failure):
    motion, state, commands, _ = machine
    error = RuntimeError('native failure')
    command = dict(macro='_CHANGE_TOOL T=2', barrier='M400',
                   restore='SET_VELOCITY_LIMIT ACCEL=3000',
                   save='SAVE_VARIABLE VARIABLE=current_extruder VALUE=1')
    if failure == 'observation': state['observed_error'] = True
    else: state['fail'][command[failure]] = error
    with pytest.raises(RuntimeError) as caught:
        motion.move('h2', 'take', 'run-1')
    result = caught.value.head_change_result
    assert result['execution_id'] == 'run-1'
    assert result['head'] == 'h2' and result['action'] == 'take'
    if failure != 'observation': assert caught.value is error
    if failure == 'save':
        assert result['dispatch'] == 'not_submitted'
        assert result['parser'] == result['barrier'] == 'not_needed'
        assert len(commands) == 1
    else:
        assert commands[-2:] == ['G91', 'M83']
        assert result['barrier'] == ('failed' if failure == 'barrier' else 'settled')
        assert result['parser'] == ('failed' if failure == 'restore' else 'restored')
    if failure == 'observation':
        assert result['attachment'] == dict(state='unknown', head=None)


def test_cleanup_errors_do_not_replace_original_failure(machine):
    motion, state, commands, _ = machine
    primary = RuntimeError('coupling failed')
    state['fail'] = {'_CHANGE_TOOL T=2': primary, 'M400': RuntimeError('drain failed'),
                     'SET_VELOCITY_LIMIT ACCEL=3000': RuntimeError('restore failed')}
    with pytest.raises(RuntimeError) as caught:
        motion.move('h2', 'take', 'run-1')
    assert caught.value is primary
    assert primary.head_change_result['barrier'] == 'failed'
    assert primary.head_change_result['parser'] == 'failed'
    assert commands[-2:] == ['G91', 'M83']


def test_lost_physical_scope_never_dispatches_cleanup_under_changed_owner(machine):
    motion, state, commands, _ = machine
    def guard():
        if '_CHANGE_TOOL T=2' in commands:
            raise ValueError('physical scope changed')
    motion.guard = guard
    with pytest.raises(ValueError, match='physical scope changed') as caught:
        motion.move('h2', 'take', 'run-1')
    assert commands == ['SAVE_VARIABLE VARIABLE=current_extruder VALUE=1', '_CHANGE_TOOL T=2']
    result = caught.value.head_change_result
    assert result['dispatch'] == 'submitted'
    assert result['barrier'] == result['parser'] == 'failed'
    assert result['attachment'] == dict(state='unknown', head=None)
