"""Prepared direct withdrawal against the shipped macro and public leaf contract."""
import ast
import re
import shlex
from pathlib import Path
from types import SimpleNamespace
import jinja2
import pytest
from test_wmp_extruder_service import service
from wm_material import WMMaterial, withdrawal_recipe
from wmp_printer_motion import PrinterWithdrawal


@pytest.fixture
def prepared(tmp_path):
    svc = service(tmp_path)
    p = svc.printer
    p.is_shutdown = lambda: False
    p.move.get_status = lambda now: {'gcode_position': [0, 0, 0, 123.]}
    state = dict(temperature=250., target=250., can_extrude=True)
    report = dict(manual_withdrawal_version=1, openace_phase_report={})
    p.objects['extruder2'].get_status = lambda now: state
    p.objects['virtual_sdcard'] = SimpleNamespace(is_active=lambda: False, is_cmd_from_sd=lambda: False)
    p.objects['configfile'] = SimpleNamespace(get_status=lambda now: {'settings': {'extruder2': {'max_temp': 350}}})
    p.objects['gcode_macro _TIP_SHAPE_MOVES'] = object()
    p.objects['gcode_macro _TIP_SHAPE_RETRACT'] = SimpleNamespace(get_status=lambda now: report)
    p.objects['filament_switch_sensor filament2'] = SimpleNamespace(get_status=lambda now: {'filament_detected': True})
    p.gcode.get_mutex = lambda: SimpleNamespace(test=lambda: True)
    owner = WMMaterial.__new__(WMMaterial)
    owner.printer = p
    handlers = {}
    p.gcode.register_command = lambda name, callback: handlers.update({name: callback})
    physical = PrinterWithdrawal(p, svc.owner._attachment, owner._manual_withdrawal_plan, withdrawal_recipe,
                                 lambda head, now: 'loaded')
    source = (Path(__file__).resolve().parents[1] / 'config/live/macros.cfg').read_text()
    env = jinja2.Environment('{%', '%}', '{', '}', undefined=jinja2.StrictUndefined)
    templates = {}
    for name in ('_TIP_SHAPE_MOVES', '_WMP_TIP_PHASE_REPORT'):
        body = source.split('[gcode_macro ' + name + ']', 1)[1].split('\n[gcode_macro ', 1)[0].split('gcode:', 1)[1]
        templates[name] = env.from_string('\n'.join(line.split('#', 1)[0] for line in body.splitlines()))
    controls = dict(fail='', swallow=False, mutate=None, checkpoints=0)
    def run(script):
        for line in script.splitlines():
            line = line.split(';', 1)[0].strip()
            if not line: continue
            p.gcode.commands.append(line)
            words = shlex.split(line)
            command = words[0]
            if controls['fail'] and line.startswith(controls['fail']):
                raise RuntimeError('Injected native failure')
            if controls['mutate'] is not None: controls['mutate'](line)
            if command in templates:
                params = dict(word.split('=', 1) for word in words[1:])
                rendered = templates[command].render(printer={'openace': {}}, params=params,
                    cooling_moves=3, cooling_len=10, cooling_speed_list=[300, 240, 150], stamp_len=35)
                try: run(rendered)
                except Exception:
                    if controls['swallow'] and command == '_TIP_SHAPE_MOVES': return
                    raise
            elif command == '_WMP_WITHDRAWAL_CHECKPOINT':
                controls['checkpoints'] += 1
                params = dict(word.split('=', 1) for word in words[1:])
                handlers[command](SimpleNamespace(get=lambda key: params[key], error=ValueError))
            elif command == 'SET_GCODE_VARIABLE':
                params = dict(word.split('=', 1) for word in words[1:])
                report[params['VARIABLE']] = ast.literal_eval(params['VALUE'])
            elif command.startswith('_OPENACE_'):
                pytest.fail('Direct withdrawal invoked ACE assist')
    p.gcode.run_script_from_command = run
    return physical, svc, state, report, controls


def execute(physical, material='PLA', target=250, checkpoint=lambda: None):
    return physical.execute('h2', 'execution', material, target, None, None, checkpoint)


@pytest.mark.parametrize('material,target,net', [('PLA',250,-110),('ABS',280,-57),('PETG',235,-27),('TPU',250,-57)])
def test_direct_withdrawal_uses_existing_recipe_once_and_reports_present_strand(prepared, material, target, net):
    physical, svc, state, report, controls = prepared
    state.update(target=target, temperature=target)
    result = execute(physical, material, target)
    assert result == dict(execution_id='execution', head='h2', dispatch='completed',
        withdrawal='complete', barrier='settled', parser='restored', inlet='present', reason='')
    commands = svc.printer.gcode.commands
    assert sum(float(re.match(r'G1 E([-0-9.]+)', c)[1]) for c in commands if c.startswith('G1 ')) == net
    assert sum(c.startswith('_TIP_SHAPE_MOVES ') for c in commands) == 1
    assert not any(c.startswith(('G28', 'RESUME', 'SET_HEATER', 'ACTIVATE_EXTRUDER')) for c in commands)
    assert physical.active is None and controls['checkpoints'] > 2
    assert commands[-1] == 'G92 E123'


@pytest.mark.parametrize('swallow', [False, True])
def test_stop_after_prefix_preserves_error_and_drains_without_final_pull(prepared, swallow):
    physical, svc, state, report, controls = prepared
    controls['swallow'] = swallow
    stopped = RuntimeError('Operation stopped')
    def checkpoint():
        if report['openace_phase_report'].get('phase') == 'before_final_pull': raise stopped
    with pytest.raises(RuntimeError) as caught: execute(physical, checkpoint=checkpoint)
    assert caught.value is stopped
    result = stopped.manual_withdrawal_result
    assert result['withdrawal'] == 'partial' and result['barrier'] == 'settled' and result['parser'] == 'restored'
    assert not any(c.startswith('G1 E-35 F3300') for c in svc.printer.gcode.commands)
    assert svc.printer.gcode.commands[-1] == 'G92 E123' and physical.active is None


@pytest.mark.parametrize('failure', ['RESTORE_GCODE_STATE', 'G92 E123'])
def test_full_withdrawal_survives_parser_cleanup_failure_as_separate_fact(prepared, failure):
    physical, svc, state, report, controls = prepared
    controls['fail'] = failure
    with pytest.raises(RuntimeError) as caught: execute(physical)
    result = caught.value.manual_withdrawal_result
    assert result['withdrawal'] == 'complete' and result['parser'] == 'failed'
    assert result['barrier'] == 'settled' and physical.active is None


@pytest.mark.parametrize('change', ['cold', 'active', 'attachment', 'mutex', 'printing', 'shutdown'])
def test_withdrawal_refuses_unprepared_context_without_dispatch(prepared, change):
    physical, svc, state, report, controls = prepared
    if change == 'cold': state['temperature'] = 200
    elif change == 'active': svc.printer.objects['toolhead'].get_status = lambda now: {'extruder': 'extruder1'}
    elif change == 'attachment': physical.attachment = lambda now: {'state': 'empty', 'head': ''}
    elif change == 'mutex': svc.printer.gcode.get_mutex = lambda: SimpleNamespace(test=lambda: False)
    elif change == 'version': report['manual_withdrawal_version'] = 0
    elif change == 'printing': svc.printer.objects['print_stats'].get_status = lambda now: {'state': 'printing'}
    else: svc.printer.is_shutdown = lambda: True
    with pytest.raises(ValueError) as caught: execute(physical)
    assert caught.value.manual_withdrawal_result['withdrawal'] == 'not_started'
    assert not svc.printer.gcode.commands


def test_withdrawal_rechecks_temperature_before_next_extrusion(prepared):
    physical, svc, state, report, controls = prepared
    controls['mutate'] = lambda line: state.update(target=0) if line.startswith('G1 E20') else None
    with pytest.raises(ValueError, match='temperature'): execute(physical)
    assert sum(c.startswith('G1 ') for c in svc.printer.gcode.commands) == 1
    assert svc.printer.gcode.commands[-1] == 'G92 E123'


@pytest.mark.parametrize('reading,expected', [('loaded','present'),('empty','clear'),('unknown','unknown'),(None,'unknown')])
def test_withdrawal_reports_presence_without_claiming_empty_material_state(prepared, reading, expected):
    physical, svc, state, report, controls = prepared
    physical.presence = lambda head, now: reading
    result = execute(physical)
    assert result['inlet'] == expected and result['withdrawal'] == 'complete'
    assert 'loaded' not in result and 'empty' not in result


def public_types():
    api = pytest.importorskip('openace.interfaces.printer_service')
    if not hasattr(api, 'ManualWithdrawalRequest'):
        pytest.skip('Public manual withdrawal leaf types not installed; run with the shared contract artifact')
    return api


def connect_withdrawal(svc, physical):
    svc.ace._withdrawal = physical
    svc.printer.objects['openace'] = SimpleNamespace(printer_services=SimpleNamespace(register_provider=lambda provider: None))
    svc.ace.register()
    return svc.ace


def test_public_withdrawal_provider_returns_typed_correlated_result(prepared):
    api = public_types()
    physical, svc, state, report, controls = prepared
    adapter = connect_withdrawal(svc, physical)
    plan = adapter.manual_withdrawal_plan('h2', 'PLA')
    assert isinstance(plan, api.ManualWithdrawalPlan) and plan.allowed and plan.required_target_c == 250
    request = api.ManualWithdrawalRequest('h2', 'public-execution', 'PLA', 250)
    result = adapter.execute_manual_withdrawal(request, lambda: None)
    assert isinstance(result, api.ManualWithdrawalResult) and result.ok
    assert result.inlet == 'present' and result.correlation_problem(request) == ''


@pytest.mark.parametrize('replacement', [False, True])
def test_public_withdrawal_preserves_typed_partial_on_stop_or_owner_replacement(prepared, replacement):
    api = public_types()
    physical, svc, state, report, controls = prepared
    adapter = connect_withdrawal(svc, physical)
    request = api.ManualWithdrawalRequest('h2', 'public-execution', 'PLA', 250)
    stopped = RuntimeError('Scoped Stop')
    def checkpoint():
        if report['openace_phase_report'].get('phase') == 'before_final_pull': raise stopped
    if replacement:
        def mutate(line):
            if line == 'M400': svc.printer.objects['openace'] = object()
        controls['mutate'] = mutate
    with pytest.raises((ValueError, RuntimeError)) as caught:
        adapter.execute_manual_withdrawal(request, checkpoint)
    result = caught.value.manual_withdrawal_result
    assert isinstance(result, api.ManualWithdrawalResult)
    assert result.withdrawal == 'partial' and result.parser == 'restored' and not result.ok
    assert result.correlation_problem(request) == ''
    if not replacement: assert caught.value is stopped


def test_withdrawal_completion_survives_later_failed_barrier(prepared):
    physical, svc, state, report, controls = prepared
    def mutate(line):
        if report['openace_phase_report'].get('phase') == 'done': controls['fail'] = 'M400'
    controls['mutate'] = mutate
    with pytest.raises(RuntimeError) as caught: execute(physical)
    result = caught.value.manual_withdrawal_result
    assert result['withdrawal'] == 'complete' and result['barrier'] == 'failed'
    assert result['parser'] == 'restored'


from test_wmp_head_motion import machine, paused_machine


@pytest.mark.parametrize('replace_file', [False, True])
def test_paused_withdrawal_preserves_return_intent_and_fences_replacement(prepared, paused_machine, replace_file):
    import copy
    physical, svc, state, report, controls = prepared
    _, pause, _, objects = paused_machine
    for name in ('print_stats', 'virtual_sdcard', 'pause_resume', 'wmp_recovery', 'gcode_macro RESUME', 'save_variables'):
        svc.printer.objects[name] = objects[name]
    svc.printer.objects['toolhead'].get_status = lambda now: {'extruder': 'extruder2', 'homed_axes': 'xyz'}
    svc.printer.move.saved_states = copy.deepcopy(objects['gcode_move'].saved_states)
    before = copy.deepcopy(svc.printer.move.saved_states)
    resume = copy.deepcopy(pause['resume'])
    sd = objects['virtual_sdcard']
    original = sd.current_file
    if replace_file:
        def mutate(line):
            if line.startswith('G1 E20'): sd.current_file = SimpleNamespace(closed=False)
        controls['mutate'] = mutate
        with pytest.raises(ValueError, match='Paused print context changed') as caught: execute(physical)
        assert caught.value.manual_withdrawal_result['withdrawal'] == 'unknown'
        assert sum(c.startswith('G1 ') for c in svc.printer.gcode.commands) == 1
        assert sd.current_file is not original
    else:
        assert execute(physical)['withdrawal'] == 'complete'
        assert sd.current_file is original
    assert sd.file_position == 123
    assert svc.printer.move.saved_states == before and pause['resume'] == resume
    assert not any(c.startswith(('G28', 'RESUME', 'M24', 'SET_HEATER', 'ACTIVATE_EXTRUDER')) for c in svc.printer.gcode.commands)


def test_withdrawal_scope_is_exclusive_before_first_checkpoint(prepared):
    physical, svc, state, report, controls = prepared
    attempted = False
    def checkpoint():
        nonlocal attempted
        if not attempted:
            attempted = True
            with pytest.raises(ValueError, match='exclusive') as caught: execute(physical)
            assert caught.value.manual_withdrawal_result['dispatch'] == 'not_submitted'
            assert physical.active is not None
    assert execute(physical, checkpoint=checkpoint)['withdrawal'] == 'complete'
    assert sum(c.startswith('_TIP_SHAPE_MOVES ') for c in svc.printer.gcode.commands) == 1
