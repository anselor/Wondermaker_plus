import ast
import math
from pathlib import Path
from types import SimpleNamespace as NS

import re

import pytest

from wmp_bed_level import BedLevelSweep


class CommandError(Exception):
    pass


def vendor_class(filename, name):
    root = Path(__file__).resolve().parents[1]
    relative = Path('analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/extras')
    path = next((base / relative / filename for base in (root, *root.parents[:3])
                 if (base / relative / filename).is_file()), None)
    if path is None:
        pytest.skip('Retained stock 1.1.13 firmware is unavailable')
    source = ast.parse(path.read_text(encoding='utf-8-sig'))
    source.body = [item for item in source.body if isinstance(item, ast.ClassDef) and item.name == name]
    scope = dict(math=math, manual_probe=NS(verify_no_manual_probe=lambda printer: None))
    exec(compile(source, str(path), 'exec'), scope)
    return scope[name]


@pytest.mark.parametrize('scenario', ['complete', 'stop', 'unstable', 'reference', 'flaky', 'spread', 'reordered', 'already_probing'])
def test_sweep_uses_fresh_vendor_callback_only(scenario):
    helper_type = vendor_class('probe.py', 'ProbePointsHelper')
    tilt_type = vendor_class('screws_tilt_adjust.py', 'ScrewsTiltAdjust')
    points = [(6, 6), (250, 6), (250, 250), (6, 250)]
    names = ['Front right', 'Front left', 'Rear left', 'Rear right']
    active_point = None
    contacts, reduced, ends, progress, handlers = [], [], [], [], {}
    command = NS(respond_info=lambda text: None, get=lambda key, default=None: default,
                 get_float=lambda key, default: default)
    printer = NS(command_error=CommandError, quick_stop_flag=False,
                 get_reactor=lambda: NS(monotonic=lambda: 0.),
                 register_event_handler=lambda name, handler: handlers.update({name: handler}))

    def move(coords, speed):
        nonlocal active_point
        if len(coords) == 2:
            active_point = tuple(coords)

    # 'unstable': screw 1 never repeats (stock tolerance error); after 3 sets it is
    # reported unsteady and the other screws are still measured.
    # 'reference': the same for screw 0; the first steady screw becomes the reference.
    # 'flaky': screw 1 fails its first set only; only that screw is probed again.
    # 'spread': screw 2's first set passes the stock check but spreads over the tolerance.
    raises, zeroes = [], []

    def sample(cmd):
        point = points.index(active_point)
        contacts.append(point)
        height = .10 + point * .01
        tries = contacts.count(point)
        bad = ((point == 1 and (scenario == 'unstable' or (scenario == 'flaky' and tries == 1)))
               or (point == 0 and scenario == 'reference'))
        spread = scenario == 'spread' and point == 2 and tries == 1
        variation = .05 if bad else .015 if spread else .001
        for delta in (-variation, 0., variation):
            handlers['probe:update_results']((*active_point, height + delta))
        if bad:
            raises.append(point)
            raise CommandError('Toolhead 1 nozzle gauge data deviation too large. Clean the nozzle and retry.')
        reduced.append((*active_point, height))

    def start(cmd):
        assert not session.multi_probe_pending
        session.multi_probe_pending = True
        return session

    def end():
        assert session.multi_probe_pending
        session.multi_probe_pending = False
        ends.append(True)

    def create(name, line, params):
        assert params == {'SAMPLES': '3', 'SAMPLES_TOLERANCE_RETRIES': '0'}
        return command

    gcode = NS(create_gcode_command=create, respond_info=lambda text: None)
    toolhead = NS(manual_move=move, wait_moves=lambda: None, dwell=lambda seconds: None,
                  get_last_move_time=lambda: 0., get_status=lambda now: {'homed_axes': 'xyz'})
    session = NS(multi_probe_pending=scenario == 'already_probing', run_probe=sample, results=reduced,
                 pull_probed_results=lambda: list(reduced), end_probe_session=end,
                 mcu_probe=NS(home_zero=lambda: zeroes.append(active_point)))
    probe = NS(probe_session=session, get_offsets=lambda: (0., 0., 0.),
               start_probe_session=start, mcu_probe=NS(home_zero=lambda: None),
               get_probe_params=lambda cmd: {"lift_speed": 1., "samples_tolerance": .02})
    tilt = tilt_type.__new__(tilt_type)
    tilt.config = NS(get_printer=lambda: printer, get_name=lambda: 'screws_tilt_adjust',
                     get=lambda key, default=None: default, getfloat=lambda key, default, **kw: default)
    tilt.screws = list(zip(points, names))
    tilt.thread = 0
    tilt.results = {'previous': True}
    tilt.gcode = gcode
    objects = {'gcode': gcode, 'toolhead': toolhead, 'probe': probe,
               'screws_tilt_adjust': tilt, 'save_variables': NS(allVariables={'current_extruder': 0})}
    printer.lookup_object = objects.get
    tilt.probe_helper = helper_type(tilt.config, tilt.probe_finalize, default_points=points)
    if scenario == 'reordered':
        tilt.probe_helper.probe_points = points[::-1]
    sweep = BedLevelSweep(printer)
    run = lambda: sweep.run(ready_head=0,
                            stop_requested=lambda: scenario == 'stop' and len(contacts) == 2,
                            report_progress=lambda point, total: progress.append((point, total)))
    if scenario in ('reordered', 'already_probing'):
        with pytest.raises(CommandError):
            run()
        assert not contacts and not ends
    else:
        result = run()
        assert ends == [True] and not session.multi_probe_pending
        assert session.run_probe is sample
        if scenario in ('unstable', 'reference'):
            bad = 1 if scenario == 'unstable' else 0
            assert result['state'] == 'complete' and len(result['rows']) == 4
            assert contacts == sorted([0, 1, 2, 3, bad, bad]) and zeroes.count(points[bad]) == 2
            rows = result['rows']
            assert rows[bad]['failed'] and not rows[bad]['reference'] and 'turns' not in rows[bad]
            assert rows[bad]['repeatability'] == pytest.approx(.10)
            assert [r['corner'] for r in rows] == [1, 0, 3, 2]
            assert rows[1 - bad]['reference'] and rows[1 - bad]['turns'] == '00:00'
            assert [r.get('turns') for r in rows[2:]] == (['00:01', '00:02'] if bad == 0 else ['00:02', '00:04'])
        elif scenario in ('flaky', 'spread'):
            redone = 1 if scenario == 'flaky' else 2
            assert result['state'] == 'complete' and len(result['rows']) == 4
            assert contacts == sorted([0, 1, 2, 3, redone]) and zeroes.count(points[redone]) == 1
            assert progress == [(i, 4) for i in range(1, 5)]
        elif scenario == 'complete':
            assert progress == [(i, 4) for i in range(1, 5)]
            assert [r['name'] for r in result['rows']] == names
            # (6,6) is front left: X=0,Y=0 is the front-left corner.
            assert [r['corner'] for r in result['rows']] == [1, 0, 3, 2]
            assert [r['turns'] for r in result['rows']] == ['00:00', '00:01', '00:02', '00:04']
            # Screw 1 probes higher than the reference. On the U1 a clockwise
            # turn lowers the bed there (the stock CW-M3 reading said CCW).
            assert result['rows'][0]['reference'] and result['rows'][1]['direction'] == 'CW'
        else:
            assert contacts == [0, 1] and 'rows' not in result
            assert result['corner'] == 'Front right' and result['state'] == 'stopped'
            assert 'unstable' not in result
    assert tilt.results == {'previous': True}


@pytest.mark.parametrize('scenario', ['complete', 'bare', 'queued_stop', 'busy_print', 'unattached', 'bad_layout',
                                      'openace_local', 'openace_foreign',
                                      'clean', 'adjust'])
def test_managed_sweep_owns_preparation_and_preserves_mesh(scenario):
    # 'openace_local': the local openACE rebuild may tram (its busy check is in _check).
    # 'openace_foreign': an openACE that is not the local rebuild is refused before any attempt.
    # 'bare': the screen sends no TICKET, SEQUENCE, SESSION or REQUEST.
    from contextlib import nullcontext

    from wmp_calibration import CalibrationCommands

    state = {'axes': '', 'active_mesh': object()}
    original_mesh = state['active_mesh']
    commands = []
    moves = []

    def run_script(command):
        commands.append(command)
        if command == 'G28':
            state['axes'] = 'xyz'
        elif command == 'BED_MESH_CLEAR':
            state['active_mesh'] = None

    def sweep(**args):
        assert args['ready_head'] == 0 and state['active_mesh'] is None
        args['report_progress'](2, 4)
        assert owner.active and owner.bed_level_result['point'] == 2
        moves.append(True)
        if scenario == 'adjust':
            return {'state': 'complete', 'rows': [{'reference': True}, {'turns': '00:01'}, {'turns': '00:16'}]}
        return {'state': 'complete', 'rows': [{'reference': True}, {'turns': '00:01'}]}

    material = NS(_print_cancel_active=lambda: False, _recovery_attempt_active=lambda: False,
                  _material_operation_active=lambda name: False,
                  _attachment=lambda now: {'state': 'attached', 'head': 'h0'}
                  if scenario != 'unattached' and state['axes'] else {'state': 'empty'})
    objects = {
        'wm_material': material, 'screws_tilt_adjust': object(),
        'toolhead': NS(get_status=lambda now: {'homed_axes': state['axes']}),
        'virtual_sdcard': NS(is_active=lambda: scenario == 'busy_print', is_cmd_from_sd=lambda: False),
        'bed_mesh': NS(get_mesh=lambda: state['active_mesh'],
                       set_mesh=lambda mesh: state.update(active_mesh=mesh)),
        'gcode_move': NS(reset_last_position=lambda: commands.append('sync')),
    }
    if scenario == 'openace_local':
        objects['openace'] = NS(printer_services=None, operation=None, job_active=False)
    elif scenario == 'openace_foreign':
        objects['openace'] = NS(printer_services=object())
    owner = CalibrationCommands.__new__(CalibrationCommands)
    owner.printer = NS(lookup_object=objects.get, command_error=CommandError,
                       get_reactor=lambda: NS(monotonic=lambda: 0.), is_shutdown=lambda: False)
    replies = []
    owner.gcode = NS(run_script_from_command=run_script, respond_info=replies.append)
    owner.active, owner.executing, owner._current_attempt = False, None, None
    owner.probe_editor = NS(busy=lambda: False)
    owner.session = 'session'
    def check_screws():
        if scenario == 'bad_layout':
            raise CommandError('Configured probe points differ from screw positions')

    owner.bed_level = NS(run=sweep, configured_screws=check_screws)
    stages = []
    owner.tramming = NS(clean=lambda head, check: stages.append(('clean', head)) or '160',
                        ready_to_measure=lambda head: stages.append(('ready', head)),
                        cool=lambda: stages.append(('cool',)),
                        lower_bed=lambda: stages.append(('lower',)))
    owner._attempts = {}
    request = 'a' * 32
    owner._pending_cancel = ('session', request, '1') if scenario == 'queued_stop' else None
    owner._check = lambda command: None
    owner._heater_execution = lambda request: nullcontext()
    params = {} if scenario == 'bare' else {'TICKET': '1', 'SEQUENCE': '0', 'SESSION': 'session', 'REQUEST': request}
    if scenario == 'clean':
        params['STAGE'] = 'clean'
    command = NS(get=params.get, error=CommandError)
    if scenario == 'openace_foreign':
        with pytest.raises(CommandError, match='motion ownership'):
            owner.cmd_bed_level(command)
        assert not commands and not moves and not owner.active
        return
    if scenario == 'clean':
        # Homes, then heats Head 1 at the front; no mesh change, no sweep.
        owner.cmd_bed_level(command)
        result = owner.bed_level_result
        assert result['state'] == 'cleaning' and result['head'] == 0 and result['temperature'] == '160'
        assert stages == [('clean', 0)] and not moves and commands == ['G28']
        assert owner._attempts[request]['state'] == 'complete' and not owner.active
        owner._tramming_cooled()
        assert owner.bed_level_result['state'] == 'cooled'
        return
    if scenario == 'adjust':
        owner.cmd_bed_level(command)
        assert owner.bed_level_result['state'] == 'complete' and owner.bed_level_result['lowered']
        assert stages == [('ready', 0), ('lower',), ('cool',)]
        return
    if scenario == 'openace_local':
        scenario = 'complete'
    if scenario in ('busy_print', 'unattached', 'bad_layout'):
        with pytest.raises(CommandError):
            owner.cmd_bed_level(command)
        assert owner.bed_level_result['state'] == 'failed'
    else:
        owner.cmd_bed_level(command)
        assert owner.bed_level_result['state'] == ('stopped' if scenario == 'queued_stop' else 'complete')
    if scenario == 'bare':
        assert re.fullmatch('[0-9a-f]{32}', owner.bed_level_result['request'])
        scenario, request = 'complete', owner.bed_level_result['request']
    assert bool(moves) == (scenario == 'complete')
    assert state['active_mesh'] is original_mesh
    assert not owner.active and owner.executing is None
    assert owner.bed_level_result['request'] == request
    if scenario == 'complete':
        assert commands == ['G28', 'BED_MESH_CLEAR', 'sync']
        # One clock minute is no adjustment: the bed stays where it is.
        assert 'lowered' not in owner.bed_level_result and ('lower',) not in stages
    elif scenario != 'unattached':
        assert not commands


def test_tramming_stages_clean_timeout_and_lower():
    from wmp_bed_tramming import BedTrammingStages, needs_adjustment, CLEAN_TIMEOUT
    assert not needs_adjustment([{'reference': True}, {'turns': '00:04'}, {'turns': '00:00'}])
    assert needs_adjustment([{'turns': '00:05'}]) and needs_adjustment([{'turns': 'bad'}])
    scripts, timers, targets = [], [], []
    reactor = NS(NEVER=9e99, monotonic=lambda: 100.,
                 register_timer=lambda callback, when: timers.append([callback, when]) or callback,
                 unregister_timer=lambda timer: timers.clear())
    heater = NS(set_temp=targets.append)
    objects = {'heaters': NS(lookup_heater=lambda name: heater if name == 'extruder2' else None),
               'toolhead': NS(get_status=lambda now: {'axis_maximum': (300., 300., 300., 0.), 'position': [6., 250., 10., 0.]})}
    printer = NS(get_reactor=lambda: reactor, lookup_object=lambda name, default=None: objects.get(name, default))
    scrub = NS(temp=160., x=150., y=2., z=100.)
    stages = BedTrammingStages(printer, NS(run_script_from_command=scripts.append), scrub)
    expired = []
    stages.expired = lambda: expired.append(True)
    assert stages.clean(2, lambda label: None) == '160'
    assert scripts == ['SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=160', 'G90', 'G1 Z100 F1800',
                       '_WMP_XY_TRAVEL X=150 Y=2 HOT=1', 'M400', 'TEMPERATURE_WAIT SENSOR=extruder2 MINIMUM=155']
    assert stages.heater == 'extruder2' and timers[0][1] == 100. + CLEAN_TIMEOUT
    # Unattended: the timer turns the head off and reports it.
    assert timers[0][0](700.) == reactor.NEVER and targets == [0.] and expired and stages.heater is None
    # A measurement keeps a cleaned head hot, then turns it off.
    del scripts[:]
    stages.clean(2, lambda label: None)
    stages.ready_to_measure(2)
    assert scripts[-1] == 'TEMPERATURE_WAIT SENSOR=extruder2 MINIMUM=155' and not timers
    stages.cool()
    assert targets == [0., 0.] and stages.heater is None
    del scripts[:]
    stages.lower_bed()
    assert scripts == ['G90', 'G1 Z60 F1800', '_WMP_XY_TRAVEL X=150 Y=150', 'M400']
    # A failed cleaning move turns the heater off again.
    def fail(script):
        if script.startswith('G1'):
            raise CommandError('move failed')
    stages.gcode = NS(run_script_from_command=fail)
    with pytest.raises(CommandError):
        stages.clean(2, lambda label: None)
    assert targets == [0., 0., 0.] and stages.heater is None
