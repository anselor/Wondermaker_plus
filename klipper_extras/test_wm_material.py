"""Shared fixtures and fakes for the test_wm_material_*.py files and other
klipper_extras tests that import them. Tests live in the area files."""

from wm_material import parse_slot_materials, material_name, material_temp
import json
import os
from pathlib import Path
import pytest
from wm_material import WMMaterial


SAMPLE = """[printer]
model=2

[slot]
; orca-color0=#8ED8F8
color0=18
material0=0
; orca-color1=#FF0000
color1=3
material1=3
material2 = 12
material3=bogus

[nozzle]
type0=0
"""


@pytest.fixture(autouse=True)
def filament_command_actor(monkeypatch):
    # This hardware harness is synchronous; explicit actor-switch tests below
    # model reactor callbacks without requiring Klipper's greenlet extension.
    from wmp_filament_service import FilamentService
    from wmp_toolhead_service import ToolheadService
    from wmp_plr_attempt import RecoveryLifecycle
    from wmp_stop_points import StopPoints
    actor = object()
    monkeypatch.setattr(FilamentService, '_current_actor', staticmethod(lambda: actor))
    monkeypatch.setattr(ToolheadService, '_current_actor', staticmethod(lambda: actor))
    monkeypatch.setattr(RecoveryLifecycle, '_current_actor', staticmethod(lambda: actor))
    monkeypatch.setattr(StopPoints, '_current_actor', staticmethod(lambda: actor))


class FakeCommand:
    def __init__(self, **args):
        self.args = args
    def get(self, key, *default):
        return self.args.get(key, default[0]) if default else self.args[key]
    def get_int(self, key, minval, maxval):
        value = int(self.args[key])
        if not minval <= value <= maxval:
            raise ValueError('range')
        return value
    def error(self, message):
        return ValueError(message)
    def respond_info(self, message):
        self.message = message
    def get_command_parameters(self):
        return dict(self.args)


class FakePrinter:
    def __init__(self):
        self.owner = None
        self.state = 'standby'
        self.paused = False
        self.sd_active = False
        self.from_sd = False
    def lookup_object(self, name, default=None):
        if name == 'openace':
            return self.owner
        if name in ('print_stats', 'pause_resume', 'virtual_sdcard'):
            return self
        return self if name == 'extruder2' else default
    def get_reactor(self):
        return self
    def monotonic(self):
        return getattr(self, 'now', 1.0)
    def pause(self, waketime):
        # Time passes while a procedure waits (e.g. 3 minutes for nobody to
        # pull the filament out), so a waiting loop reaches its deadline.
        self.now = max(getattr(self, 'now', 1.0), waketime)
        return waketime
    def get_status(self, eventtime):
        return {'state': self.state, 'is_paused': self.paused}
    def is_active(self):
        return self.sd_active
    def is_cmd_from_sd(self):
        return self.from_sd


@pytest.fixture
def material(tmp_path):
    import queue
    obj = WMMaterial.__new__(WMMaterial)
    obj._async_completions = queue.SimpleQueue()
    obj.printer = FakePrinter()
    obj.printer.get_start_args = lambda: {"config_file": str(tmp_path / "printer.cfg")}
    obj.session_id = "test-session"
    obj._filament_checks = {}
    obj.filament_operation = {}
    obj.profile_path = str(tmp_path / 'wmp_filaments.json')
    return obj


def profile_command(material, **updates):
    identity = {'brand': 'Generic', 'material': 'PETG', 'color': '#ab1234'}
    args = {'HEAD': '2', 'EXPECT': material._profiles()[1],
            'PROFILE': json.dumps(identity).encode().hex()}
    args.update(updates)
    return FakeCommand(**args)


@pytest.fixture
def print_material(material, tmp_path):
    class Status:
        def __init__(self, **values):
            self.values = values
        def get_status(self, now):
            return self.values
    class SD:
        sdcard_dirname = str(tmp_path)
        active = False
        from_sd = False
        def is_active(self):
            return self.active
        def is_cmd_from_sd(self):
            return self.from_sd
        def get_file_list(self, recursive):
            return [('part.gcode', 8)]
    class Gcode:
        scripts = None
        fail_at = None
        def __init__(self):
            self.scripts = []
        def run_script_from_command(self, script):
            self.scripts.append(script)
            if len(self.scripts) == self.fail_at:
                raise ValueError('injected failure')
            if script.startswith('SAVE_VARIABLE '):
                fields = dict(item.split('=', 1) for item in script.split()[1:])
                objects['save_variables'].values['variables'][fields['VARIABLE']] = int(fields['VALUE'])
    objects = {
        'virtual_sdcard': SD(), 'gcode': Gcode(),
        'pause_resume': Status(is_paused=False),
        'save_variables': Status(variables={'box_modify_t%d' % i: i for i in range(4)}),
    }
    original = material.printer.lookup_object
    material.printer.lookup_object = lambda name, default=None: objects.get(name, original(name, default))
    material.session_id = 'test-session'
    material._print_requests = set()
    material.print_submission = {}
    material.cmd_SET_FILAMENT(profile_command(material))
    material._filament_state()._sensor_filament_status = lambda now, include_identity=True: {'h2': {'state': 'loaded'}}
    material._filament_state()._loaded_filament_status = lambda now: {
        'h2': {'state': 'loaded', 'source': 'external:h2',
               'identity': material._profiles()[0]['h2']}}
    path = tmp_path / 'part.gcode'
    path.write_text('G1 X1\n')
    request = {'id': 'start-1', 'session': material.session_id,
               'profile_revision': material._profiles()[1],
               'file': {'path': path.name, 'size': path.stat().st_size,
                        'modified': path.stat().st_mtime},
               'mapping': {'0': 2}, 'expected_mapping': [0, 1, 2, 3],
               'leveling': True}
    return material, objects, request, path


def start_command(request):
    return FakeCommand(REQUEST=json.dumps(request).encode().hex())


@pytest.fixture
def filament_check(material):
    class Sensor:
        enabled = True
        detected = True
        def get_status(self, now):
            return {'enabled': self.enabled, 'filament_detected': self.detected}
    sensor = Sensor()
    material._set_filament_loaded("h2", True)
    original = material.printer.lookup_object
    material.printer.lookup_object = lambda name, default=None: sensor if name == 'filament_switch_sensor filament2' else original(name, default)
    material.cmd_SET_FILAMENT(profile_command(material))
    command = FakeCommand(HEAD='2', STATE='loaded', SESSION=material.session_id, EXPECT=material._profiles()[1])
    return material, sensor, command


@pytest.fixture
def sequence_material(material):
    from types import SimpleNamespace
    material.cmd_SET_FILAMENT(profile_command(material))
    material._filament_requests = set()
    material.filament_operation = {}
    objects = {
        'pause_resume': SimpleNamespace(get_status=lambda now: {'is_paused': False}),
        'virtual_sdcard': SimpleNamespace(is_active=lambda: False, is_cmd_from_sd=lambda: False),
        'extruder2': SimpleNamespace(get_status=lambda now: {'temperature': 250., 'target': 250., 'can_extrude': True}),
        'configfile': SimpleNamespace(get_status=lambda now: {'settings': {'extruder2': {'max_temp': 350}}}),
        'gcode_macro _TIP_SHAPE_MOVES': object(),
        'gcode_macro _TIP_SHAPE_RETRACT': SimpleNamespace(get_status=lambda now: {'manual_withdrawal_version': 1}),
        'gcode_macro WIPE_NOZZLE': object(),
        'toolhead': SimpleNamespace(get_status=lambda now: {'extruder': 'extruder2'}),
    }
    original = material.printer.lookup_object
    material.printer.lookup_object = lambda name, default=None: objects.get(name, original(name, default))
    material._material_status()._attachment = lambda now: {'state': 'attached', 'head': 'h2'}
    return material, objects


def sequence_command(material, action='load', **updates):
    plan = material._filament_plan(2, action, 1.)
    args = {'ID': 'request-1', 'HEAD': 2, 'ACTION': action}
    args.update(updates)
    return FakeCommand(**args)


def openace_start_fixture(print_material):
    material, objects, old, path = print_material
    class Ace:
        values = {'session_id': 42, 'config_revision': 7, 'operation': None, 'job': {'active': False},
                  'default_tool_map': {'7': {'head': 'h2', 'unit': 'ace0', 'slot': 1}}}
        def get_status(self, now):
            return self.values
    objects['openace'] = Ace()
    request = {'id': 'ace-start-1', 'session': material.session_id, 'owner': 'openace',
               'ace_session': 42, 'config_revision': 7, 'pairs': [[0, 7]],
               'file': old['file'], 'leveling': False}
    return material, objects, request, path


def ace_unload_fixture(print_material):
    from contextlib import nullcontext
    from types import SimpleNamespace
    material, objects, request, path = openace_start_fixture(print_material)
    callbacks = []
    material.printer.get_reactor = lambda: SimpleNamespace(monotonic=lambda: 1., register_callback=callbacks.append, callbacks=callbacks)
    objects['gcode'].get_mutex = nullcontext
    material._filament_requests = set()
    material.filament_operation = {}
    objects['openace'].values['loaded'] = {'h2': {
        'state': 'loaded', 'verified': True,
        'destination': {'head': 'h2', 'unit': 'ace0', 'slot': 1},
        'identity': {'material': 'PLA', 'color': '#123456'}}}
    plan = material._filament_plan(2, 'unload', 0)
    cmd = FakeCommand(ID='unload-1', HEAD='2', ACTION='unload')
    return material, objects, cmd


def run_ace_filament_request(material, objects, command):
    material.cmd_FILAMENT_SEQUENCE(command)
    assert objects['gcode'].scripts == []
    callbacks = material.printer.get_reactor().callbacks
    assert len(callbacks) == 1
    callbacks.pop()(1.)


def ace_load_fixture(print_material):
    material, objects, cmd = ace_unload_fixture(print_material)
    ace = objects['openace'].values
    ace['loaded']['h2'] = {'state': 'empty'}
    ace['inventory'] = {'ace0:1': {'material': 'PLA', 'color': '#123456', 'nozzle_temp': 220}}
    ace['devices'] = {'units': {'ace0': {'connected': True}}}
    # Load is offered when WM's head sensor reads empty.
    material._filament_state()._sensor_filament_status = lambda now, include_identity=True: {'h2': {'state': 'empty'}}
    plan = material._openace_load_plans(2, 0)[0]
    cmd = FakeCommand(ID='load-1', HEAD='2', ACTION='load', SOURCE=plan['source'])
    return material, objects, cmd, plan


def ace_swap_fixture(print_material, loaded_from):
    material, objects, cmd, plan = ace_load_fixture(print_material)
    ace = objects['openace'].values
    ace['inventory']['ace0:2'] = {'material': 'PETG', 'color': '#654321', 'nozzle_temp': 240}
    ace['default_tool_map']['8'] = dict(ace['default_tool_map']['7'], slot=2)
    if loaded_from is not None:
        unit, slot = loaded_from.split(':')
        ace['loaded']['h2'] = {'state': 'loaded', 'verified': True,
                               'destination': {'head': 'h2', 'unit': unit, 'slot': int(slot)}}
    else:
        ace['loaded']['h2'] = {'state': 'unknown'}
    material._filament_state()._sensor_filament_status = lambda now, include_identity=True: {'h2': {'state': 'loaded'}}
    return material, objects


@pytest.fixture
def service_material(sequence_material):
    from types import SimpleNamespace
    material, objects = sequence_material
    state = {
        'toolhead': {'extruder': 'extruder', 'homed_axes': 'xyz', 'position': [100, 100, 20, 0], 'axis_minimum': [-20, -10, 0], 'axis_maximum': [330, 350, 350]},
        'wmp_recovery': {'z_reference_valid': True},
        'gcode_move': {'homing_origin': [0, 0, 0, 0]},
        'save_variables': {'variables': {**{'t%d_position' % i: [i*75, 330] for i in range(4)}, **{'t%d_offset' % i: [0, 0, 0] for i in range(4)}}},
        'filament_switch_sensor filament2': {'filament_detected': False},
    }
    for name, value in state.items():
        objects[name] = SimpleNamespace(get_status=lambda now, value=value: value)
    return material, objects, state


@pytest.fixture
def toolhead_material(service_material):
    from types import SimpleNamespace
    from contextlib import nullcontext
    material, objects, state = service_material
    state['gcode_move'].update(absolute_coordinates=True, absolute_extrude=True, speed=1200., speed_factor=1.)
    state['toolhead']['max_accel'] = 5000.
    material.toolhead_operation = {}
    material.printer.is_shutdown = lambda: False
    material._toolhead_requests = set()
    scripts, callbacks = [], []
    objects['gcode_macro _CHANGE_TOOL'] = object()
    objects['gcode_macro PARK_CURRENT_TOOL'] = object()
    objects['gcode'] = SimpleNamespace(get_mutex=nullcontext, run_script_from_command=scripts.append)
    material.printer.register_callback = callbacks.append
    return material, objects, state, scripts, callbacks


def toolhead_command(material, **updates):
    args = dict(ID='take-1', SESSION=material.session_id, HEAD='2', ACTION='take', ATTACHED='h2')
    args.update(updates)
    return FakeCommand(**args)


@pytest.fixture
def coordinated_toolhead(toolhead_material):
    from types import SimpleNamespace
    material, objects, state, scripts, callbacks = toolhead_material
    class Mutex:
        locked = False
        def __enter__(self): self.locked = True
        def __exit__(self, *args): self.locked = False
        def test(self): return self.locked
    mutex = Mutex()
    objects['gcode'].get_mutex = lambda: mutex
    material.printer.is_shutdown = lambda: False
    objects['openace'] = object()
    class Adapter:
        head_services_available = True
        result = None
        lost_reply = False
        missing_lookup = False
        stopped = False
        calls = []
        def prepare_head(self, session, request_id, head, action):
            self.calls.append(('plan', session, request_id, head, action))
            return (head, action, request_id)
        def run_head(self, prepared):
            self.calls.append(('execute',))
            physical = material._execute_physical_head_change(*prepared)
            self.result = dict(state='interrupted' if self.stopped else 'complete', reason='', **{
                key: physical[key] for key in ('attachment', 'dispatch', 'barrier', 'parser')},
                motion_settled=True, assist_cleanup='not_needed')
            if self.lost_reply: raise OSError('reply lost')
            return self.result
        def lookup_head(self, session, request_id, head, action):
            self.calls.append(('lookup', session, request_id, head, action))
            if self.missing_lookup: raise ValueError('Lookup unavailable')
            return self.result
        def stop(self, session, request_id, reason):
            self.calls.append(('cancel', session, request_id, reason))
            self.stopped = True
            return dict(state='accepted')
    adapter = Adapter()
    material._extruder_service = SimpleNamespace(ace=adapter)
    return toolhead_material, adapter


@pytest.fixture
def paused_coordinated_toolhead(coordinated_toolhead):
    import copy
    import io
    from types import SimpleNamespace
    (material, objects, state, scripts, callbacks), adapter = coordinated_toolhead
    adapter.head_paused_available = True
    objects['print_stats'] = SimpleNamespace(get_status=lambda now: dict(state='paused'))
    objects['pause_resume'] = SimpleNamespace(get_status=lambda now: dict(is_paused=True))
    objects['virtual_sdcard'] = SimpleNamespace(current_file=io.StringIO('G1 X20'), file_position=120,
        is_active=lambda: False, is_cmd_from_sd=lambda: False)
    state['save_variables']['variables'].update({'box_modify_t%d_backup' % i: i for i in range(4)})
    recipe = dict(resume_temperature0=220., resume_temperature1=230., resume_temperature2=210.,
                  resume_temperature3=0., resume_bed=60., zhop=10., fan=128., afan=0., airfan=0.)
    objects['gcode_macro RESUME'] = SimpleNamespace(get_status=lambda now: recipe)
    saved = dict(absolute_coord=True, absolute_extrude=True, base_position=[0., 0., 0., 20.],
                 last_position=[50., 60., 30., 100.], homing_position=[0., 0., 0., 0.],
                 speed=35., speed_factor=1./60., extrude_factor=.9)
    objects['gcode_move'].saved_states = {name: copy.deepcopy(saved) for name in ('PAUSE', 'PAUSEPARK', 'PAUSE_STATE')}
    return coordinated_toolhead


class CancelWebRequest:
    error = ValueError
    def __init__(self, **params):
        self.params = params
        self.response = None
    def get_str(self, key, default=None):
        value = self.params.get(key, default)
        if not isinstance(value, str):
            raise ValueError('Invalid string')
        return value
    def send(self, value):
        self.response = value


def cancellation_request(material, **updates):
    params = dict(session=material.session_id, id='cancel-test', head='h2')
    params.update(updates)
    return CancelWebRequest(**params)


@pytest.fixture
def interrupted_toolhead(toolhead_material):
    material, objects, state, scripts, callbacks = toolhead_material
    material.toolhead_operation = dict(id='interrupted-tool', session=material.session_id,
                                       head='h2', action='take', state='unknown')
    state['save_variables']['variables'].update(fail_flag=0, is_nozzle_setting=0)
    command = FakeCommand(ID='interrupted-tool', SESSION=material.session_id, HEAD='2')
    return material, objects, state, scripts, command


@pytest.fixture
def paused_origin_material(service_material):
    import io
    from types import SimpleNamespace
    material, objects, service_state = service_material
    service_state["toolhead"]["extruder"] = "extruder2"
    state = {'paused': True, 'job': 'paused', 'active': False, 'from_sd': False,
             'resume': {**{'resume_temperature%d' % i: 220 for i in range(4)},
                        'resume_bed': 60, 'zhop': 10, 'fan': 128, 'afan': 0, 'airfan': 0},
             'variables': {**service_state['save_variables']['variables'], **{'box_modify_t%d_backup' % i: i for i in range(4)}}}
    objects['pause_resume'] = SimpleNamespace(get_status=lambda now: {'is_paused': state['paused']})
    objects['print_stats'] = SimpleNamespace(get_status=lambda now: {'state': state['job']})
    objects['virtual_sdcard'] = SimpleNamespace(current_file=io.StringIO('G1 X20'), file_position=120,
        is_active=lambda: state['active'], is_cmd_from_sd=lambda: state['from_sd'])
    objects['gcode_move'] = SimpleNamespace(get_status=lambda now: {'homing_origin': [0.2, -0.1, 0.05, 0]}, saved_states={'PAUSE': {'last_position': [20, 30, 5, 42]},
                                                        'PAUSEPARK': {'last_position': [150, 20, 15, 42]}})
    objects['save_variables'] = SimpleNamespace(get_status=lambda now: {'variables': state['variables']})
    objects['gcode_macro RESUME'] = SimpleNamespace(get_status=lambda now: state['resume'])
    material.cmd_CAPTURE_PAUSE(FakeCommand())
    assert material._pause_origin is not None
    return material, objects, state


CHECKPOINT_CONTEXT = ['SET_GCODE_VARIABLE MACRO=_WMP_RECOVERY_BEGIN VARIABLE=active VALUE=True',
                      'SET_GCODE_VARIABLE MACRO=START_PRINT VARIABLE=print_body_ready VALUE=False',
                      'SAVE_VARIABLE VARIABLE=probe_tool VALUE=1']


def start_checkpoint_capture(material, path, probe_head=2, height=1.):
    """Begin saving checkpoints for the open SD print, as RECOVERY_JOB_COMMIT does."""
    from wmp_plr_records import RecoveryDepositionEnvelope
    evidence = material._execution_evidence()
    evidence._print_recovery_error = ''
    info = path.stat()
    evidence._checkpoint_capture = {
        'handle': material.printer.lookup_object('virtual_sdcard').current_file,
        'file': {'path': path.name, 'size': info.st_size, 'modified': info.st_mtime},
        'probe_head': probe_head}
    evidence._deposition_envelope = RecoveryDepositionEnvelope.from_checkpoint(
        lambda value: evidence._checkpoint_writer.reserve_height(value['max_z']), height)
    evidence._deposition_session = material.session_id
    evidence._deposition_owner = evidence._execution_owner()
    return evidence


def recovery_job_record(material):
    from pathlib import Path
    return json.loads((Path(material.profile_path).parent / 'wmp_recovery_job.json').read_text())


@pytest.fixture
def recovery_startup(print_material):
    import copy
    from types import SimpleNamespace
    material, objects, request, path = print_material
    material.printer.command_error = ValueError
    material.cmd_START_PRINT(start_command(request))
    material.printer.state = 'printing'
    sd = objects['virtual_sdcard']
    sd.active = sd.from_sd = True
    variables = objects['save_variables'].values['variables']
    offsets = [[0., 0., float(i)] for i in range(4)]
    variables.update({'t%d_offset' % i: value for i, value in enumerate(offsets)})
    context = {'version': 2, 'tool': 2, 'mesh': 'wmp_print',
               'mapping': [2, 1, 2, 3], 'offsets': copy.deepcopy(offsets),
               'file_hex': path.name.encode().hex()}
    variables['wmp_print_context'] = context
    variables['probe_tool'] = 2
    # Model the retained SAVE_VARIABLE literal parsing for backend-owned context
    # writes; the generic print fixture only handles integer mapping writes.
    original_dispatch = objects['gcode'].run_script_from_command
    def dispatch(script):
        if script.startswith('SAVE_VARIABLE VARIABLE=wmp_print_context '):
            import ast
            import shlex
            objects['gcode'].scripts.append(script)
            fields = dict(item.split('=', 1) for item in shlex.split(script)[1:])
            variables['wmp_print_context'] = ast.literal_eval(fields['VALUE'])
        else:
            original_dispatch(script)
    objects['gcode'].run_script_from_command = dispatch
    objects['bed_mesh'] = SimpleNamespace(
        fade_start=1., fade_end=10., fade_dist=9., fade_target=0., tool_offset=0.,
        get_z_factor=lambda z: 1.,
        get_mesh=lambda: SimpleNamespace(
            mesh_offsets=[0., 0.], calc_z=lambda x, y: .15,
            get_probed_matrix=lambda: [[.15, .15], [.15, .15]],
            get_mesh_params=lambda: {'x_count': 2, 'y_count': 2, 'min_x': 0., 'max_x': 300.,
                                     'min_y': 0., 'max_y': 300., 'mesh_x_pps': 0, 'mesh_y_pps': 0,
                                     'algo': 'direct', 'tension': .2}),
        get_status=lambda now: {'profile_name': 'wmp_print', 'profiles': {'wmp_print': {}},
            'mesh_min': [0., 0.], 'mesh_max': [300., 300.], 'mesh_matrix': [[.15, .15], [.15, .15]]})
    with path.open('r') as stream:
        sd.current_file = stream
        yield material, objects, request, path


@pytest.fixture
def committed_recovery(recovery_startup):
    material, objects, request, path = recovery_startup
    material.cmd_RECOVERY_JOB_BEGIN(FakeCommand())
    material._print_mesh_persisted = True  # This fixture simulates completed mesh persistence.
    material.cmd_RECOVERY_JOB_COMMIT(FakeCommand())
    # A restart changes the live session and unloads the active mesh, not the
    # persisted evidence. Unused heads remain outside the material requirements.
    material.session_id = 'after-restart'
    objects['bed_mesh'].get_status = lambda now: {'profile_name': '', 'profiles': {'wmp_print': {}}}
    objects['gcode'].scripts.clear()
    return material, objects, request, path


@pytest.fixture
def bound_recovery(committed_recovery, tmp_path):
    material, objects, request, path = committed_recovery
    directory = tmp_path / 'native'
    directory.mkdir()
    material.recovery_checkpoint_dir = str(directory)
    checkpoint = directory / 'wmp_recovery_checkpoint.json'
    return material, objects, path, checkpoint, None, None, None


def recovery_checkpoint_payload(**overrides):
    fields = dict(absolute_e=0, last_file_pos=3, last_x=165.3, last_y=246.8,
                  last_z=1.04516, last_e=10.1, timestamp=296, print_time=541,
                  last_heater_bed_target=55, last_is_during_T=0,
                  last_leveling_type='adaptive_mesh', last_fan_speed=1.,
                  last_auxiliary_fan_speed=.698039, last_air_fan_speed=0.,
                  last_gcode_move_speed=30000., last_gcode_move_speed_factor=1.,
                  last_gcode_move_extrude_factor=1.)
    fields.update({'last_extruder%d_target' % i: 220 if i == 2 else 0 for i in range(4)})
    fields.update(overrides)
    return ('[plr_data]\n' + ''.join('%s=%s\n' % item for item in fields.items())).encode('ascii')


@pytest.fixture
def recovery_machine(bound_recovery):
    from types import SimpleNamespace
    material, objects, path, checkpoint, marker, chash, jhash = bound_recovery
    material.printer.state = 'standby'
    material.printer.is_shutdown = lambda: False
    objects['virtual_sdcard'].active = objects['virtual_sdcard'].from_sd = False
    states = {
        'webhooks': {'state': 'ready'},
        'wmp_recovery': {'homing': False, 'calibration_active': False,
                         'calibration_failed': '', 'identification': {'state': 'idle'}},
        'gcode_macro _WMP_RECOVERY_BEGIN': {'active': False},
        'configfile': {'settings': {
            'extruder2': {'min_temp': 0., 'max_temp': 300.},
            'heater_bed': {'min_temp': 0., 'max_temp': 120.}}},
        'extruder2': {'temperature': 25.}, 'heater_bed': {'temperature': 25.},
    }
    for name, state in states.items():
        objects[name] = SimpleNamespace(get_status=lambda now, state=state: state)
    objects['save_variables'].values['variables'].update(fail_flag=0, is_nozzle_setting=0)
    material._material_status()._attachment = lambda now: {'state': 'attached', 'head': 'h2'}
    return bound_recovery, states


@pytest.fixture
def execution_snapshot_machine(recovery_machine):
    import hashlib
    from types import SimpleNamespace
    (material, objects, path, checkpoint, marker, chash, jhash), states = recovery_machine
    objects['bed_mesh'].get_status = lambda now: {
        'profile_name': 'wmp_print', 'profiles': {'wmp_print': {}},
        'mesh_min': [0., 0.], 'mesh_max': [300., 300.], 'mesh_matrix': [[.15, .15], [.15, .15]]}
    path.write_text('G1 X1\nG1 X2\n')
    start_checkpoint_capture(material, path, probe_head=1)  # Probing reference differs from execution head.
    material.printer.state = 'printing'
    sd = objects['virtual_sdcard']
    sd.active = True
    sd.get_status = lambda now: {'file_position': 6}
    sd.get_file_position = lambda: pytest.fail('next_file_position is not a completed boundary')
    objects['gcode'].get_mutex = lambda: SimpleNamespace(test=lambda: False)
    objects['save_variables'].values['variables']['current_extruder'] = 2
    states['toolhead'] = {'extruder': 'extruder2', 'position': [11., 22., .45, 24.]}
    states['extruder2']['target'] = 220.5
    states['heater_bed']['target'] = 55.
    states['fan'] = {'speed': .75}
    states['fan_generic auxiliary_fan'] = {'speed': .5}
    states['print_stats'] = {'state': 'printing', 'total_duration': 541.5, 'print_duration': 500., 'filament_used': 123.}
    states['gcode_macro START_PRINT'] = {'print_body_ready': True}
    states['gcode_move'] = {'gcode_position': [1., 2., .2, 12.],
                          'position': [11., 22., .3, 24.],
                          'homing_origin': [0., 0., .1, 0.],
                          'absolute_coordinates': True, 'absolute_extrude': False,
                          'speed': 300., 'speed_factor': 1., 'extrude_factor': 1.}
    for name in ('toolhead', 'gcode_macro START_PRINT', 'gcode_move', 'fan',
                 'fan_generic auxiliary_fan', 'print_stats'):
        objects[name] = SimpleNamespace(get_status=lambda now, name=name: states[name])
    objects['toolhead'].check_busy = lambda now: (100., 98., True)
    material.printer.pause = lambda when: pytest.fail('snapshot capture must not yield')
    return material, objects, states


def use_native_tuple_offsets(objects):
    """SAVE_VARIABLE retains Python tuples; durable JSON uses arrays."""
    variables = objects['save_variables'].values['variables']
    for head in range(4):
        variables['t%d_offset' % head] = tuple(variables['t%d_offset' % head])
    variables['wmp_print_context']['offsets'] = [
        variables['t%d_offset' % head] for head in range(4)]


@pytest.fixture
def completed_execution(execution_snapshot_machine):
    material, objects, states = execution_snapshot_machine
    material._execution_evidence()._queue_recovery_execution()
    objects['toolhead'].check_busy = lambda now: (105., 101., True)
    material._execution_evidence()._publish_recovery_execution()
    # Restore may yield for file hashing, unlike synchronous snapshot capture.
    material.printer.pause = lambda when: when
    return material, objects, states


@pytest.fixture
def execution_review_machine(completed_execution):
    from pathlib import Path
    material, objects, states = completed_execution
    objects['wm_material'] = material
    material.printer.state = 'standby'
    states['print_stats']['state'] = 'standby'
    states['toolhead'].update(axis_minimum=[0., 0., 0.], axis_maximum=[300., 300., 300.])
    objects['virtual_sdcard'].active = False
    states['configfile']['settings']['stepper_z'] = {'position_endstop': 300., 'homing_positive_dir': True}
    return material, objects, states, None


@pytest.fixture
def recovery_reference_machine(execution_review_machine):
    from types import SimpleNamespace
    material, objects, states, _ = execution_review_machine
    review = material._recovery_review_service()._read_single_checkpoint_review()
    material._restore_recovery_attempt()
    calls = []
    objects['toolhead'].check_busy = lambda now: (105., 106., True)
    saved_mesh = objects['bed_mesh'].get_mesh()
    states["toolhead"]["axis_maximum"] = [330., 350., 305.]
    states["configfile"]["settings"]["stepper_z"] = {"position_endstop": 300., "homing_positive_dir": True}
    states["toolhead"]["axis_minimum"] = [-20., -10., 0.]
    objects["save_variables"].values["variables"].update(
        {"t%d_position" % i: [i * 75., 330.] for i in range(4)})
    objects['gcode'].get_mutex = lambda: SimpleNamespace(test=lambda: True)
    # Exercise the actual vendor loader/reset/seek during the final private stage.
    import importlib.util
    from pathlib import Path
    from types import MethodType
    source = Path(__file__).resolve().parents[1] / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/extras/virtual_sdcard.py'
    spec = importlib.util.spec_from_file_location('recovery_chain_sd', source)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    sd = objects['virtual_sdcard']
    sd.work_timer = None
    sd.cmd_from_sd = False
    sd.printer = SimpleNamespace(send_event=lambda event: None)
    sd.gcode = objects['gcode']
    sd.print_stats = SimpleNamespace(reset=lambda: states['print_stats'].update(state='standby'),
        set_current_file=lambda name: states['print_stats'].update(filename=name))
    for name in ('_reset_file', '_load_file', 'cmd_M26', 'do_pause', 'get_file_list'):
        setattr(sd, name, MethodType(getattr(module.VirtualSD, name), sd))
    objects['gcode'].create_gcode_command = lambda name, line, args: SimpleNamespace(
        error=lambda message: ValueError(message), respond_raw=lambda message: None,
        get_int=lambda key, **kwargs: int(args[key]))
    parser = [None]
    def parser_command(script):
        if parser[0] is None:
            import importlib.util
            from pathlib import Path
            source = Path(__file__).resolve().parents[1] / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/extras/gcode_move.py'
            spec = importlib.util.spec_from_file_location('recovery_stage_parser', source)
            module = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(module)
            p = parser[0] = module.GCodeMove.__new__(module.GCodeMove)
            current = states['gcode_move']
            p.last_position = list(current['position'])
            p.homing_position = list(current['homing_origin'])
            p.speed_factor = current['speed_factor'] / 60.
            p.speed = current['speed'] * p.speed_factor
            p.extrude_factor = current['extrude_factor']
            p.base_position = [p.last_position[i] - current['gcode_position'][i] *
                               (p.extrude_factor if i == 3 else 1.) for i in range(4)]
            p.absolute_coord, p.absolute_extrude = current['absolute_coordinates'], current['absolute_extrude']
            p.Coord = lambda *v: list(v)
            p.printer = SimpleNamespace(quick_stop_flag=False)
            def unchanged(position, speed):
                assert position == states['gcode_move']['position']
            p.move_with_transform = unchanged
        name, *parts = script.split()
        args = dict(token.split('=', 1) if '=' in token else (token[0], token[1:]) for token in parts)
        command = SimpleNamespace(
            get_float=lambda key, default=None, **kwargs: float(args[key]) if key in args else default,
            get_int=lambda key, default=None: int(args[key]) if key in args else default,
            get_command_parameters=lambda: args, error=lambda message: ValueError(message))
        getattr(parser[0], 'cmd_' + name)(command)
        states['gcode_move'] = parser[0].get_status(1.)
    def dispatch(script):
        calls.append(script)
        if script == 'SET_GCODE_VARIABLE MACRO=_WMP_RECOVERY_BEGIN VARIABLE=active VALUE=False':
            states['gcode_macro _WMP_RECOVERY_BEGIN']['active'] = False
            return
        if any(stage['name'] == 'restore_parser' and stage['state'] == 'running'
               for stage in (material._recovery_attempt.record or {}).get('stages', [])) and not script.startswith('SET_HEATER_TEMPERATURE'):
            parser_command(script)
            return
        if script == 'SET_GCODE_VARIABLE MACRO=_WMP_RECOVERY_BEGIN VARIABLE=active VALUE=True':
            states['gcode_macro _WMP_RECOVERY_BEGIN']['active'] = True
        elif script.startswith('SET_GCODE_VARIABLE MACRO=START_PRINT VARIABLE=print_body_ready VALUE='):
            states['gcode_macro START_PRINT']['print_body_ready'] = script.endswith('True')
        elif script.startswith('SAVE_VARIABLE VARIABLE=probe_tool VALUE='):
            objects['save_variables'].values['variables']['probe_tool'] = int(script.rsplit('=', 1)[1])
        elif script == '_WMP_HOME_Z_BOTTOM':
            states['wmp_recovery']['z_reference_valid'] = True
            states['toolhead']['homed_axes'] = 'z'
            states['toolhead']['position'][2] = 300.
        elif script == 'G28 X Y\nM400':
            states['toolhead']['homed_axes'] = 'xyz'
        elif script == 'BED_MESH_CLEAR':
            objects['bed_mesh'].get_mesh = lambda: None
            states['gcode_move']['position'] = list(states['toolhead']['position'])
        elif script == 'G90':
            states['gcode_move']['absolute_coordinates'] = True
        elif script == 'M220 S100':
            states['gcode_move']['speed_factor'] = 1.
        elif script == 'M221 S100':
            states['gcode_move']['extrude_factor'] = 1.
        elif script == 'M83':
            states['gcode_move']['absolute_extrude'] = False
        elif script.startswith('G1 Z'):
            states['toolhead']['position'][2] = float(script.split()[1][1:])
            states['gcode_move']['position'] = list(states['toolhead']['position'])
            states['gcode_move']['gcode_position'] = list(states['toolhead']['position'])
        elif script.startswith('G1 E'):
            amount = float(script.split()[1][1:])
            states['toolhead']['position'][3] += amount
            states['gcode_move']['position'][3] += amount
        elif script == 'SET_GCODE_OFFSET X=0 Y=0 Z=0 MOVE=0':
            states['gcode_move']['homing_origin'] = [0., 0., 0., 0.]
        elif script.startswith('G1 X') and script.endswith('\nM400'):
            xy = [float(token[1:]) for token in script.splitlines()[0].split()[1:3]]
            states['toolhead']['position'][:2] = xy
            states['gcode_move']['position'] = list(states['toolhead']['position'])
            states['gcode_move']['gcode_position'] = list(states['toolhead']['position'])
        elif script.startswith('G92 X'):
            values = [float(token[1:]) for token in script.split()[1:]]
            states['gcode_move']['gcode_position'][:3] = values
        elif script == 'BED_MESH_PROFILE_BASE LOAD=wmp_print':
            objects['bed_mesh'].get_mesh = lambda: saved_mesh
            states['gcode_move']['position'] = list(states['toolhead']['position'])
            states['gcode_move']['position'][2] -= .15
            states['gcode_move']['gcode_position'][2] -= .15
        elif script.startswith('BED_MESH_OFFSET '):
            params = dict(token.split('=') for token in script.split()[1:])
            objects['bed_mesh'].tool_offset = float(params['ZFADE'])
        elif script == 'G90\nSET_GCODE_OFFSET X=0 Y=0 Z=0 MOVE=0':
            pass
        elif script.startswith('ACTIVATE_EXTRUDER EXTRUDER=extruder2'):
            states['toolhead']['extruder'] = 'extruder2'
            objects['save_variables'].values['variables']['current_extruder'] = 2
        elif script.startswith('SET_HEATER_TEMPERATURE '):
            params = dict(token.split('=') for token in script.split()[1:])
            states[params['HEATER']]['target'] = float(params['TARGET'])
        elif script.startswith('M99106 S'):
            states['fan']['speed'] = float(script.split('S')[1]) / 255.
        elif script.startswith('SET_FAN_SPEED '):
            params = dict(token.split('=') for token in script.split()[1:])
            states['fan_generic ' + params['FAN']]['speed'] = float(params['SPEED'])
        else:
            pytest.fail('unexpected recovery script: ' + script)
    objects['gcode'].run_script_from_command = dispatch
    def load_checkpoint_mesh(mesh, saved):
        # Stands in for building the saved ZMesh; same effect as loading the profile.
        calls.append('LOAD SAVED MESH')
        objects['bed_mesh'].get_mesh = lambda: saved_mesh
        states['gcode_move']['position'] = list(states['toolhead']['position'])
        states['gcode_move']['position'][2] -= .15
        states['gcode_move']['gcode_position'][2] -= .15
    material._execution_evidence()._load_checkpoint_mesh = load_checkpoint_mesh
    clock = [1.]
    material.printer.monotonic = lambda: clock[0]
    def warm(when):
        clock[0] = when
        for name in ('extruder2', 'heater_bed'):
            states[name]['temperature'] = states[name]['target']
            states[name]['can_extrude'] = states[name]['target'] > 0
        return when
    material.printer.pause = warm
    request = dict(id='recover', session=material.session_id, file='part.gcode')
    return material, objects, states, calls, review, request


def use_native_toolhead_coordinates(objects):
    from collections import namedtuple
    coord = namedtuple("Coord", "x y z e")
    original = objects["toolhead"].get_status
    def native_status(eventtime):
        result = dict(original(eventtime))
        result["position"] = coord(*result["position"])
        return result
    objects["toolhead"].get_status = native_status


@pytest.fixture
def recovery_abandon_machine(recovery_reference_machine):
    material, objects, states, calls, review, request = recovery_reference_machine
    material._recovery_attempt.run(request, material._recovery_initial_stages(review), lambda: True)
    states['extruder2']['target'] = states['heater_bed']['target'] = 0.
    states['gcode_macro _WMP_RECOVERY_BEGIN']['active'] = True
    objects['toolhead'].check_busy = lambda now: (105., 106., True)
    def dispatch(script):
        calls.append(script)
        if script == 'M400':
            pass
        elif script == 'SDCARD_RESET_FILE':
            if objects['virtual_sdcard'].current_file is not None:
                objects['virtual_sdcard'].current_file.close()
            objects['virtual_sdcard'].current_file = None
        elif 'MACRO=_WMP_RECOVERY_BEGIN' in script:
            states['gcode_macro _WMP_RECOVERY_BEGIN']['active'] = False
        elif 'MACRO=START_PRINT' in script:
            states['gcode_macro START_PRINT']['print_body_ready'] = False
        elif script.startswith('SAVE_VARIABLE VARIABLE=wmp_print_context'):
            objects['save_variables'].values['variables']['wmp_print_context'] = {}
        else:
            pytest.fail('unexpected abandonment command: ' + script)
    objects['gcode'].run_script_from_command = dispatch
    return material, objects, states, calls, review, request


@pytest.fixture
def recovery_head_machine(service_material):
    from types import SimpleNamespace
    material, objects, states = service_material
    states['toolhead']['position'][2] = 300.
    settings = objects['configfile'].get_status(1.)['settings']
    settings['stepper_z'] = {'position_endstop': 300., 'homing_positive_dir': True}
    objects['configfile'].get_status = lambda now: {'settings': settings}
    states['wmp_recovery']['homing'] = False
    saved = states['save_variables']['variables']
    saved.update(fail_flag=0, is_nozzle_setting=0, current_extruder=1)
    states['toolhead']['extruder'] = 'extruder1'
    for name, state in {
        'custom_hall': {'Raw': 4000},
        'filament_switch_sensor sensor_b': {'filament_detected': True},
        **{'filament_switch_sensor docked%d' % i: {'filament_detected': i != 1} for i in range(4)},
    }.items():
        states[name] = state
        objects[name] = SimpleNamespace(get_status=lambda now, state=state: state)
    material._material_status()._attachment = lambda now: type(material)._attachment(material, now)
    calls = []
    def dispatch(script):
        calls.append(script)
        if script.startswith('_UNLOCK_TOOL '):
            states['filament_switch_sensor docked1']['filament_detected'] = True
            states['custom_hall']['Raw'] = 4900
            states['filament_switch_sensor sensor_b']['filament_detected'] = False
            saved['current_extruder'] = 99
        elif script.startswith('_LOCK_TOOL '):
            states['custom_hall']['Raw'] = 4000
            states['filament_switch_sensor sensor_b']['filament_detected'] = True
            states['filament_switch_sensor docked2']['filament_detected'] = False
        elif script.startswith('ACTIVATE_EXTRUDER'):
            states['toolhead']['extruder'] = 'extruder2'
            saved['current_extruder'] = 2
    objects['gcode'] = SimpleNamespace(run_script_from_command=dispatch,
                                      get_mutex=lambda: SimpleNamespace(test=lambda: True))
    material._recovery_motion()._recovery_actuator_stroke = lambda lock, guard: objects['gcode'].run_script_from_command(
        'ECHELON_STEPPER_HOMING STEPPER=trans_stepper PDI=%d\n' % (-125 if lock else 0))
    context = {'positions': [saved['t%d_position' % i] for i in range(4)],
               'attachment': material._attachment(1)}
    return material, objects, states, calls, context


@pytest.fixture
def recovery_continuation_machine(recovery_reference_machine):
    import importlib.util
    from pathlib import Path
    from types import SimpleNamespace as NS, MethodType
    material, objects, states, calls, review, request = recovery_reference_machine
    objects['toolhead'].lookahead = NS(add_move=lambda move: None)
    base = Path(__file__).resolve().parents[1] / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/extras'
    def load(name):
        spec = importlib.util.spec_from_file_location('continuation_' + name, base / (name + '.py'))
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        return module
    stats = load('print_stats').PrintStats.__new__(load('print_stats').PrintStats)
    reactor = material.printer.get_reactor()
    stats.reactor = reactor
    stats.gcode_move = NS(get_status=lambda now: {'position': NS(e=states['toolhead']['position'][3]),
                                                'extrude_factor': states['gcode_move']['extrude_factor']})
    stats.reset()
    objects['print_stats'] = stats
    sd = objects['virtual_sdcard']
    sd.print_stats, sd.reactor = stats, reactor
    sd.on_error_gcode = NS(render=lambda: 'CANCEL_PRINT')
    vendor = load('virtual_sdcard').VirtualSD
    for name in ('is_active', 'is_cmd_from_sd', 'work_handler', 'do_resume', 'do_pause', 'do_cancel'):
        setattr(sd, name, MethodType(getattr(vendor, name), sd))
    reactor.NOW, reactor.NEVER = 0., 1e30
    timers, body = [], []
    def register(callback, when):
        timer = NS(callback=callback, when=when)
        timers.append(timer)
        return timer
    reactor.register_timer = register
    reactor.update_timer = lambda timer, when: setattr(timer, 'when', when)
    reactor.unregister_timer = lambda timer: None
    old_pause = reactor.pause
    reactor.pause = lambda when: old_pause(max(when, reactor.monotonic()))
    mutex = [True]
    gcode = objects['gcode']
    gcode.get_mutex = lambda: NS(test=lambda: mutex[0])
    gcode.error = ValueError
    gcode.respond_raw = lambda message: None
    gcode.run_script = lambda line: body.append(line)
    original = gcode.run_script_from_command
    def dispatch(script):
        if script.startswith('SAVE_VARIABLE VARIABLE=box_modify_'):
            args = dict(token.split('=', 1) for token in script.split()[1:])
            objects['save_variables'].values['variables'][args['VARIABLE']] = int(args['VALUE'])
            calls.append(script)
        elif script.startswith('SET_GCODE_VARIABLE MACRO='):
            args = dict(token.split('=', 1) for token in script.split()[1:])
            states['gcode_macro ' + args['MACRO']][args['VARIABLE']] = args['VALUE'] == 'True'
            calls.append(script)
        else:
            original(script)
    gcode.run_script_from_command = dispatch
    return material, objects, states, calls, review, request, timers, body, mutex


@pytest.fixture
def interrupted_recovery_machine(execution_review_machine):
    from pathlib import Path
    from types import SimpleNamespace
    material, objects, states, fingerprint = execution_review_machine
    path = Path(material._recovery_execution_path())
    execution = json.loads(path.read_text())
    old_session = execution['session']
    receipt = dict(version=1, request=dict(id='recover', session=old_session,
        execution_hash=fingerprint, file='part.gcode'), state='complete',
        stages=[dict(name='start_file', state='complete')], error='',
        checkpoint=dict(job_fingerprint=execution['job_fingerprint'], file_position=execution['file_position']),
        continuation=dict(state='started', file_position=execution['file_position'], error=''))
    material._write_recovery_json(material._recovery_attempt_path(), receipt)
    material.session_id = 'new-session'
    material._restore_recovery_attempt()
    objects['gcode'].get_mutex = lambda: SimpleNamespace(test=lambda: True)
    return material, objects, states, path, execution


@pytest.fixture
def native_recovery_request(recovery_continuation_machine, tmp_path):
    from pathlib import Path
    fixture = recovery_continuation_machine
    material, objects, states, calls, review, request, timers, body, mutex = fixture
    # Keep the configured runtime evidence directory established by the fixture.
    directory = Path(material.recovery_checkpoint_dir)
    checkpoint = directory / 'plr_dataB.ini'
    checkpoint.write_bytes(recovery_checkpoint_payload())
    checkpoint_hash = material._recovery_fingerprint(checkpoint.read_bytes())
    job_hash = review['execution']['job_fingerprint']
    Path(str(checkpoint) + '.wmp-coordinates').write_text(
        'WMP-GCODE-XYZ-MATERIAL-2 %s %s\n' % (checkpoint_hash, job_hash))
    native = dict(request, version=1, owner='standalone', checkpoint=checkpoint.name,
                  checkpoint_hash=checkpoint_hash, job_hash=job_hash,
                  deposition_sha256=review['deposition']['sha256'])
    return fixture, native, checkpoint


def recovery_review_web_request(request):
    return CancelWebRequest(**{key: request[key] for key in
        ('id', 'session', 'file', 'checkpoint', 'checkpoint_hash', 'job_hash')})


def resolution_request(material, action='abandon', ticket='resolve-1'):
    return material._recovery_review_service()._recovery_resolution_selection(dict(id=ticket,
        attempt_id=material._recovery_attempt.record['request']['id'],
        session=material.session_id, action=action))


def resolution_command(request):
    return FakeCommand(REQUEST=json.dumps(request).encode().hex())


@pytest.fixture
def paused_recovery_worker(recovery_continuation_machine):
    fixture = recovery_continuation_machine
    material, objects, states, calls, review, request, timers, body, mutex = fixture
    sd = objects['virtual_sdcard']
    reactor = material.printer.get_reactor()
    original = sd.work_handler
    material._run_recovery_stages(request, review,
        material._recovery_initial_stages(review, continue_print=True))
    old_pause = reactor.pause
    def pause_before_dispatch(when):
        sd.must_pause_work = True
        return old_pause(when)
    reactor.pause = pause_before_dispatch
    mutex[0] = False
    timers[0].callback(reactor.monotonic())
    reactor.pause = old_pause
    assert body == [] and objects['print_stats'].state == 'paused'
    return fixture, original, pause_before_dispatch


@pytest.fixture
def managed_cancel_cleanup(paused_recovery_worker):
    from types import SimpleNamespace as NS
    fixture, original_worker, _ = paused_recovery_worker
    material, objects, states, calls, review, request, timers, body, mutex = fixture
    sd = objects['virtual_sdcard']
    mutex[0] = True
    pause = {'is_paused': True}
    objects['pause_resume'] = NS(get_status=lambda now: pause)
    names = [name for name in ('heater_bed', 'extruder', 'extruder1', 'extruder2', 'extruder3') if name in states]
    objects['heaters'] = NS(get_all_heaters=lambda: names)
    objects['configfile'] = NS(get_status=lambda now: {'settings': {
        'printer': {'max_velocity': 500, 'max_accel': 10000}, 'idle_timeout': {'timeout': 600}}})
    cleanup = []
    def run(command):
        cleanup.append(command)
        if command == 'TURN_OFF_HEATERS':
            for name in names: states[name]['target'] = 0.
        elif command == '_WMP_PRINT_CONTEXT_CLEAR RETIRE_CHECKPOINT=1':
            objects['save_variables'].values['variables']['wmp_print_context'] = {}
            states['gcode_macro _WMP_RECOVERY_BEGIN']['active'] = False
            material.cmd_RECOVERY_JOB_CLEAR(FakeCommand(RETIRE_CHECKPOINT='1'))
        elif command.startswith('SET_GCODE_VARIABLE MACRO=START_PRINT'):
            states['gcode_macro START_PRINT']['print_body_ready'] = False
        elif command == 'CLEAR_PAUSE': pause['is_paused'] = False
        else: assert command.split()[0] in ('M400', 'M107', 'BED_MESH_CLEAR', 'M220', 'RESET_FLOW_EXTRUDER', 'SAVE_VARIABLE', 'SET_VELOCITY_LIMIT', 'SET_IDLE_TIMEOUT', 'M84', '_WMP_CASE_LIGHT_PRINT_END', '_WMP_PRINT_LOWER_BED')
    objects['gcode'].run_script_from_command = run
    binding = {'session': material.session_id, 'file': objects['print_stats'].filename,
               'handle': sd.current_file}
    return fixture, binding, cleanup, original_worker


@pytest.fixture
def managed_cancel_intent(managed_cancel_cleanup):
    fixture, binding, cleanup, original_worker = managed_cancel_cleanup
    material, objects, states, calls, review, request, timers, body, locked = fixture
    class Mutex:
        def test(self): return locked[0]
        def __enter__(self):
            assert not locked[0]
            locked[0] = True
        def __exit__(self, *args): locked[0] = False
    objects['gcode'].get_mutex = lambda: Mutex()
    return managed_cancel_cleanup


@pytest.fixture
def tracked_cancel_timers(managed_cancel_intent):
    fixture, binding, cleanup, original_worker = managed_cancel_intent
    material = fixture[0]
    reactor = material.printer.get_reactor()
    registered = [object()]  # An unrelated timer must survive cancellation.
    original_register = reactor.register_timer
    def register(callback, when):
        timer = original_register(callback, when)
        registered.append(timer)
        return timer
    def unregister(timer):
        registered.remove(timer)
        timer.when = reactor.NEVER
    reactor.register_timer = register
    reactor.unregister_timer = unregister
    return managed_cancel_intent, registered


def print_cancel_review(material, binding, request_id='public-cancel'):
    web = CancelWebRequest(id=request_id, session=material.session_id, file=binding['file'])
    material._handle_print_cancel_review(web)
    return web.response['request']


@pytest.fixture
def interrupted_print_cancel(managed_cancel_intent):
    fixture, binding, cleanup, original_worker = managed_cancel_intent
    material, objects, states, calls, review, request, timers, body, locked = fixture
    material._begin_print_cancel('cancel-print', binding)
    material._print_cancel.update(state='unknown', message='interrupted')
    locked[0] = False
    return managed_cancel_intent


def cancel_resolution_review(material, request_id='resolve-cancel'):
    web = CancelWebRequest(id=request_id, session=material.session_id, cancel_id='cancel-print')
    material._handle_print_cancel_resolution_review(web)
    return web.response['request']


def confirm_cancel_resolution(material, request):
    return material.cmd_RESOLVE_PRINT_CANCEL(FakeCommand(REQUEST=json.dumps(request).encode().hex()))


@pytest.fixture
def legacy_cancel_routes(managed_cancel_intent):
    fixture, binding, cleanup, original_worker = managed_cancel_intent
    material, objects, states, calls, review, request, timers, body, locked = fixture
    gcode = objects['gcode']
    forwarded = []
    handlers = {'CANCEL_PRINT': lambda command: forwarded.append('stock-cancel')}
    def register(name, callback, **kwargs):
        old = handlers.pop(name, None)
        if callback is not None: handlers[name] = callback
        return old
    gcode.register_command = register
    gcode.run_script = lambda script: forwarded.append(script)
    gcode.error = ValueError
    material._cancel_routes_ready()
    return fixture, binding, cleanup, handlers, forwarded


@pytest.fixture
def guarded_legacy_dispatch(managed_cancel_intent):
    import importlib.util
    from pathlib import Path
    from types import SimpleNamespace
    fixture, binding, cleanup, original_worker = managed_cancel_intent
    material, objects, states, calls, review, request, timers, body, locked = fixture
    path = Path(__file__).resolve().parents[1] / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy/gcode.py'
    spec = importlib.util.spec_from_file_location('legacy_queue_vendor_gcode', path)
    vendor = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(vendor)
    dispatcher = vendor.GCodeDispatch.__new__(vendor.GCodeDispatch)
    events, waiting = [], [None]
    class Mutex:
        def test(self): return locked[0]
        def __enter__(self):
            callback, waiting[0] = waiting[0], None
            if callback: callback()
            locked[0] = True
        def __exit__(self, *args): locked[0] = False
    dispatcher.printer = SimpleNamespace(quick_stop_flag=False, send_event=events.append,
        invoke_shutdown=lambda message: pytest.fail(message))
    dispatcher.mutex = Mutex()
    dispatcher._respond_error = events.append
    dispatcher.respond_info = lambda *args, **kwargs: None
    dispatcher.gcode_handlers = dispatcher.ready_gcode_handlers = {
        'CANCEL_PRINT': lambda command: events.append('stock-cancel'),
        'WMP_CHECK_SCRIPT_GENERATION': lambda command: material.cmd_CHECK_SCRIPT_GENERATION(dispatcher._get_extended_params(command)),
        'WMP_RESOLVE_PRINT_CANCEL': lambda command: events.append('resolution'),
        'TURN_OFF_HEATERS': lambda command: events.append('heaters-off'),
        'M112': lambda command: events.append('emergency-stop'),
        'M104': lambda command: events.append('heat'),
        'G1': lambda command: events.append('move')}
    dispatcher.base_gcode_handlers, dispatcher.gcode_help = {}, {}
    dispatcher.is_printer_ready = True
    dispatcher.run_script_from_command = objects['gcode'].run_script_from_command
    objects['gcode'] = dispatcher
    material._cancel_routes_ready()
    return fixture, dispatcher, events, waiting, vendor


@pytest.fixture
def archived_partial_recovery(recovery_abandon_machine):
    material, objects, states, calls, review, request = recovery_abandon_machine
    dispatch = objects['gcode'].run_script_from_command
    objects['gcode'].run_script_from_command = lambda script: None if 'MACRO=_WMP_RECOVERY_BEGIN' in script else dispatch(script)
    with pytest.raises(ValueError, match='not confirmed'):
        material._abandon_recovery_attempt(material.session_id, request['id'])
    objects['gcode'].run_script_from_command = dispatch
    calls.clear()
    return recovery_abandon_machine


def legacy_abandon_marker(material):
    marker = material._read_recovery_job()
    archive = Path(material.profile_path).parent / ('wmp_recovery_archive_' + marker.pop('archive') + '.json')
    execution = json.loads(material._read_archived_recovery_evidence(archive.stem[len('wmp_recovery_archive_'):])['execution'])
    material._recovery_attempt._save(checkpoint={
        'job_fingerprint': execution['job_fingerprint'], 'file_position': execution['file_position']})
    archive.unlink()  # Model a pre-archive cleanup: original job is unavailable.
    material._write_recovery_job(marker)
    return Path(material._recovery_job_path()).read_bytes()


@pytest.fixture
def retirement_machine(recovery_machine):
    from types import SimpleNamespace
    fixture, states = recovery_machine
    material, objects, *_ = fixture
    locked = [False]
    objects['gcode'].get_mutex = lambda: SimpleNamespace(test=lambda: locked[0])
    objects['toolhead'] = SimpleNamespace(check_busy=lambda now: (1., 1., True))
    for name in ('extruder', 'extruder1', 'extruder2', 'extruder3', 'heater_bed'):
        objects[name] = SimpleNamespace(get_status=lambda now: {'target': 0})
    return material, objects, states, locked


@pytest.fixture
def execution_queued_boundary(execution_snapshot_machine):
    from types import SimpleNamespace as NS
    material, objects, states = execution_snapshot_machine
    sd = objects['virtual_sdcard']
    sd.from_sd = True
    sd.file_position, sd.next_file_position = 0, 6
    sd.get_status = lambda now: {'file_position': sd.file_position}
    material._execution_stopped = False
    tail = NS(timing_callbacks=[], is_kinematic_move=False, axes_d=[0, 0, 0, 0],
              accel_t=1., cruise_t=2., decel_t=1.)
    queue = NS(get_last=lambda: tail)
    objects['toolhead'].lookahead = queue
    objects['toolhead'].check_busy = lambda now: (100., 98., False)
    return material, objects, states, tail


# Modern recovery reviews issue bounded, session-scoped operation tickets.
def ticket_command(request, ticket):
    return FakeCommand(REQUEST=json.dumps(request).encode().hex(), TICKET=ticket['token'])


@pytest.fixture
def fault_service_material(paused_origin_material):
    from types import SimpleNamespace
    material, objects, state = paused_origin_material
    scripts = []
    objects['gcode'] = SimpleNamespace(scripts=scripts, run_script_from_command=scripts.append)
    material.printer.is_shutdown = lambda: False
    objects['pause_resume'].is_paused = True
    state['variables'].update({'box_modify_t%d' % i: i for i in range(4)})
    objects['gcode_move'].saved_states.clear()  # No fabricated stock pause states.
    material._pause_origin = None
    material._toolchange_pause = {
        'state': 'paused', 'session': material.session_id,
        'handle': objects['virtual_sdcard'].current_file, 'start': 120, 'end': 123,
        'target': 3, 'logical': 'T3', 'stage': 'coupling', 'message': 'test pickup fault',
        'mapping': [0, 1, 2, 3], 'logical_e': 42., 'service_required': set(),
        'context': {'position': [20, 30, 5], 'absolute': True, 'absolute_e': False}}
    return material, objects, state


@pytest.fixture
def ordinary_pause_toolhead(paused_origin_material):
    from types import SimpleNamespace
    from contextlib import nullcontext
    import copy
    material, objects, state = paused_origin_material
    material._toolhead_requests = set()
    material.toolhead_operation = {}
    callbacks, scripts = [], []
    physical = {'state': 'attached', 'head': 'h2'}
    offset = [.2, -.1, .05]
    material._material_status()._attachment = lambda now: dict(physical)
    objects['gcode_macro _CHANGE_TOOL'] = object()
    objects['gcode_macro PARK_CURRENT_TOOL'] = object()
    material.printer.is_shutdown = lambda: False
    material.printer.register_callback = callbacks.append
    objects['filament_switch_sensor filament2'].get_status = lambda now: {'filament_detected': True}
    def run(line):
        scripts.append(line)
        if line == 'PARK_CURRENT_TOOL':
            physical.update(state='empty', head=''); offset[:] = [0, 0, 0]
        elif line == '_CHANGE_TOOL T=2':
            physical.update(state='attached', head='h2'); offset[:] = [.4, .5, .6]
        elif line.startswith('SET_GCODE_OFFSET '):
            values=dict(word.split('=') for word in line.split()[1:])
            assert values['MOVE']=='0'
            offset[:] = [float(values[k]) for k in ('X','Y','Z')]
    objects['gcode'] = SimpleNamespace(get_mutex=nullcontext, run_script_from_command=run)
    return material, objects, state, physical, offset, callbacks, scripts


# Standalone tool service uses the same macro/homing stop points as filament
# service, but owns neither a heater change nor an automatic cancellation park.
def toolhead_cancel_request(material, **updates):
    op = material.toolhead_operation
    params = {key: op[key] for key in ('id', 'session', 'head', 'action')}
    params.update(updates)
    return CancelWebRequest(**params)
