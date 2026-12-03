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


@pytest.mark.parametrize('scenario', ['complete', 'stop', 'unstable', 'reordered', 'already_probing'])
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

    def sample(cmd):
        point = points.index(active_point)
        contacts.append(point)
        height = .10 + point * .01
        variation = .05 if scenario == "unstable" and point == 1 else .001
        for delta in (-variation, 0., variation):
            handlers['probe:update_results']((*active_point, height + delta))
        if scenario == 'unstable' and point == 1:
            raise CommandError('Probe samples exceed tolerance')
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
    session = NS(multi_probe_pending=scenario == 'already_probing', run_probe=sample,
                 pull_probed_results=lambda: reduced, end_probe_session=end)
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
        if scenario == 'complete':
            assert progress == [(i, 4) for i in range(1, 5)]
            assert [r['name'] for r in result['rows']] == names
            assert [r['turns'] for r in result['rows']] == ['00:00', '00:01', '00:02', '00:04']
            assert result['rows'][0]['reference'] and result['rows'][1]['direction'] == 'CCW'
        else:
            assert len(contacts) == 2 and 'rows' not in result
            assert result['corner'] == 'Front left'
            assert result['state'] == ('stopped' if scenario == 'stop' else 'failed')
            if scenario == 'unstable':
                assert result['unstable'] == [{'corner': 1, 'repeatability': pytest.approx(.10)}]
            else:
                assert 'unstable' not in result
    assert tilt.results == {'previous': True}


@pytest.mark.parametrize('scenario', ['complete', 'bare', 'queued_stop', 'busy_print', 'unattached', 'bad_layout'])
def test_managed_sweep_owns_preparation_and_preserves_mesh(scenario):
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
        return {'state': 'complete', 'rows': []}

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
    owner = CalibrationCommands.__new__(CalibrationCommands)
    owner.printer = NS(lookup_object=objects.get, command_error=CommandError,
                       get_reactor=lambda: NS(monotonic=lambda: 0.), is_shutdown=lambda: False)
    owner.gcode = NS(run_script_from_command=run_script)
    owner.active, owner.executing, owner._current_attempt = False, None, None
    owner.probe_editor = NS(busy=lambda: False)
    owner.session = 'session'
    def check_screws():
        if scenario == 'bad_layout':
            raise CommandError('Configured probe points differ from screw positions')

    owner.bed_level = NS(run=sweep, configured_screws=check_screws)
    owner._attempts = {}
    request = 'a' * 32
    owner._pending_cancel = ('session', request, '1') if scenario == 'queued_stop' else None
    owner._check = lambda command: None
    owner._heater_execution = lambda request: nullcontext()
    params = {} if scenario == 'bare' else {'TICKET': '1', 'SEQUENCE': '0', 'SESSION': 'session', 'REQUEST': request}
    command = NS(get=params.get, error=CommandError)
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
    elif scenario != 'unattached':
        assert not commands
