"""WMP_DISCARD_BED_MESH against the vendor 1.1.13 configfile and bed_mesh profile code."""
import importlib.util
import sys
import types
from pathlib import Path
from types import SimpleNamespace as NS

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'klipper_extras'))
import wmp_bed_mesh_discard as discard  # noqa: E402

KLIPPY = ROOT / 'analysis/fw_1.1.13_payload/root/home/t13dp/klipper/klippy'


def vendor(name, path):
    if not path.exists():
        pytest.skip('vendor 1.1.13 sources unavailable')
    if 'vendor_extras' not in sys.modules:
        package = types.ModuleType('vendor_extras')
        package.__path__ = []
        sys.modules['vendor_extras'] = package
        sys.modules['vendor_extras.probe'] = types.ModuleType('vendor_extras.probe')
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


SAVED = '''[bed_mesh default]
version = 1
points =
\t0.100000, 0.100000, 0.100000
\t0.100000, 0.200000, 0.100000
\t0.100000, 0.100000, 0.100000
x_count = 3
y_count = 3
mesh_x_pps = 2
mesh_y_pps = 2
algo = lagrange
tension = 0.2
min_x = 10.0
max_x = 290.0
min_y = 10.0
max_y = 290.0
'''


class Mesh:
    """The BedMesh parts the profile manager and discard use."""
    def __init__(self):
        self.z_mesh, self.updates = None, 0
    def set_mesh(self, mesh):
        self.z_mesh = mesh
        self.update_status()
    def get_mesh(self):
        return self.z_mesh
    def update_status(self):
        self.updates += 1


class Printer:
    def __init__(self, path, busy=''):
        self.objects, self.path, self.busy, self.messages = {}, path, busy, []
        self.objects['gcode'] = NS(error=ValueError, register_command=lambda *a, **k: None,
                                   respond_info=self.messages.append,
                                   run_script_from_command=lambda script: None)
    def lookup_object(self, name, default=None):
        return self.objects.get(name, default)
    def get_start_args(self):
        return {'config_file': str(self.path)}


def write(config_module, config, path, autosave_text):
    autosave = config._build_config_wrapper(autosave_text, str(path))
    lines = [('#*# ' + line).strip() for line in config._build_config_string(autosave).split('\n')]
    path.write_text('[printer]\nkinematics: corexy\n[bed_mesh]\nprobe_count: 3,3\n'
                    + config_module.AUTOSAVE_HEADER + '\n'.join(lines) + '\n')


@pytest.fixture
def env(tmp_path):
    def build(saved=SAVED, other_pending=True):
        configfile = vendor('vendor_configfile', KLIPPY / 'configfile.py')
        bed_mesh = vendor('vendor_extras.bed_mesh', KLIPPY / 'extras/bed_mesh.py')
        path = tmp_path / 'printer.cfg'
        printer = Printer(path)
        config = configfile.PrinterConfig(printer)
        write(configfile, config, path, saved + '[extruder]\npid_kp = 20\n')
        regular, autosave = config._find_autosave_data(path.read_text())
        config.autosave = config._build_config_wrapper(autosave, str(path))
        full = config._build_config_wrapper(regular + autosave, str(path))
        mesh = Mesh()
        mesh.pmgr = bed_mesh.ProfileManager(full.getsection('bed_mesh'), mesh)
        printer.objects.update(configfile=config, bed_mesh=mesh)
        if 'default' in mesh.pmgr.get_profiles():
            mesh.pmgr.load_profile('default')
        if other_pending:
            config.set('extruder', 'pid_kp', '25')
        tool = discard.BedMeshDiscard(printer, lambda: printer.busy)
        return NS(printer=printer, config=config, mesh=mesh, bed_mesh=bed_mesh, tool=tool, path=path)
    return build


def calibrate(env, matrix=((.3, .3, .3), (.3, .5, .3), (.3, .3, .3))):
    """What BED_MESH_CALIBRATE leaves: an active new mesh saved for this session."""
    params = dict(env.mesh.pmgr.get_profiles().get('default', {}).get('mesh_params') or {
        'min_x': 10., 'max_x': 290., 'min_y': 10., 'max_y': 290., 'x_count': 3, 'y_count': 3,
        'mesh_x_pps': 2, 'mesh_y_pps': 2, 'algo': 'lagrange', 'tension': .2})
    z = env.bed_mesh.ZMesh(params, 'default')
    z.build_mesh([list(row) for row in matrix])
    env.mesh.set_mesh(z)
    env.mesh.pmgr.save_profile('default')


def run(env, **params):
    replies = []
    gcmd = NS(get=lambda key, default=None: params.get(key, default), respond_info=replies.append,
              error=ValueError)
    env.tool.cmd_WMP_DISCARD_BED_MESH(gcmd)
    return replies[-1]


def test_discard_restores_the_saved_mesh_and_keeps_other_pending_items(env):
    e = env()
    disk = e.path.read_bytes()
    calibrate(e)
    assert e.tool.available() is True
    reply = run(e)
    assert reply == 'Discarded the new bed mesh; the saved mesh is active again.'
    assert 'bed_mesh default' not in e.config.status_save_pending
    assert e.config.status_save_pending == {'extruder': {'pid_kp': '25'}} and e.config.save_config_pending
    saved = e.mesh.pmgr.get_profiles()['default']
    assert [list(row) for row in saved['points']][1][1] == pytest.approx(.2)
    active = e.mesh.get_mesh()
    assert active.get_profile_name() == 'default' and active.get_probed_matrix()[1][1] == pytest.approx(.2)
    assert e.config.autosave.fileconfig.get('bed_mesh default', 'x_count') == '3'
    assert '0.500000' not in e.config.autosave.fileconfig.get('bed_mesh default', 'points')
    assert e.path.read_bytes() == disk  # nothing is written
    assert e.tool.available() is False


def test_discard_clears_save_flag_when_the_mesh_was_the_only_pending_item(env):
    e = env(other_pending=False)
    calibrate(e)
    run(e)
    assert e.config.status_save_pending == {} and e.config.save_config_pending is False


def test_first_mesh_ever_turns_compensation_off(env):
    e = env(saved='')
    calibrate(e)
    assert run(e) == 'Discarded the new bed mesh; no mesh was saved, so bed mesh compensation is off.'
    assert 'default' not in e.mesh.pmgr.get_profiles() and e.mesh.get_mesh() is None
    assert not e.config.autosave.fileconfig.has_section('bed_mesh default')


def test_other_active_mesh_is_left_alone(env):
    e = env()
    calibrate(e)
    adaptive = e.bed_mesh.ZMesh(dict(e.mesh.pmgr.get_profiles()['default']['mesh_params']), None)
    adaptive.build_mesh([[.9] * 3] * 3)
    e.mesh.set_mesh(adaptive)
    assert run(e) == 'Discarded the new bed mesh; the saved mesh is restored.'
    assert e.mesh.get_mesh() is adaptive


def test_nothing_pending_changes_nothing(env):
    e = env()
    before = dict(e.config.status_save_pending)
    assert e.tool.available() is False
    assert run(e) == 'There is no unsaved bed mesh to discard.'
    assert e.config.status_save_pending == before


@pytest.mark.parametrize('other_pending', [True, False])
def test_mesh_already_written_by_a_checkpoint_is_reported_saved(env, other_pending):
    e = env(other_pending=other_pending)
    calibrate(e, ((.1, .1, .1), (.1, .2, .1), (.1, .1, .1)))  # same values as printer.cfg
    active, profiles = e.mesh.get_mesh(), e.mesh.pmgr.get_profiles()
    disk = e.path.read_bytes()
    assert run(e) == 'This mesh is already saved.'
    # The pending entry matches printer.cfg, so it is dropped and the screen badge clears.
    assert 'bed_mesh default' not in e.config.status_save_pending
    assert e.config.save_config_pending is other_pending
    assert e.tool.available() is False
    assert e.mesh.get_mesh() is active and e.mesh.pmgr.get_profiles() is profiles
    assert e.path.read_bytes() == disk


def test_named_profile_from_the_console(env):
    e = env()
    calibrate(e)
    assert run(e, PROFILE='other') == 'There is no unsaved bed mesh to discard.'
    assert 'bed_mesh default' in e.config.status_save_pending


@pytest.mark.parametrize('damage', ['version', 'points'])
def test_unreadable_saved_mesh_is_refused_and_keeps_the_new_mesh(env, damage):
    e = env()
    calibrate(e)
    active, pending = e.mesh.get_mesh(), dict(e.config.status_save_pending)
    text = e.path.read_text()
    text = (text.replace('#*# version = 1', '#*# version = 7') if damage == 'version'
            else text.replace('0.200000', 'zero'))
    e.path.write_text(text)
    with pytest.raises(ValueError, match='The saved bed mesh could not be read'):
        run(e)
    assert e.mesh.get_mesh() is active and e.config.status_save_pending == pending


def test_busy_printer_is_refused(env):
    e = env()
    calibrate(e)
    e.printer.busy = 'Finish or cancel the print first.'
    assert e.tool.available() is False
    with pytest.raises(ValueError, match='Finish or cancel the print first.'):
        run(e)
    assert 'bed_mesh default' in e.config.status_save_pending


def test_missing_firmware_parts_make_discard_unavailable(env):
    e = env()
    calibrate(e)
    del e.printer.objects['bed_mesh']
    assert e.tool.available() is False
    with pytest.raises(ValueError, match='Discard is unavailable on this firmware.'):
        run(e)


def test_module_stays_small():
    assert len((ROOT / 'klipper_extras/wmp_bed_mesh_discard.py').read_text().splitlines()) < 200


def test_wmp_recovery_registers_the_command_and_publishes_availability(tmp_path):
    from test_bottom_z import harness
    extra, gcmd, calls, objects, events, callbacks, th, settings = harness()
    assert ('register', 'WMP_DISCARD_BED_MESH') in calls
    assert extra.get_status(0)['bed_mesh_discard_available'] is False  # no bed_mesh object
    objects['virtual_sdcard'] = NS(get_status=lambda now: {'is_active': False})
    extra.calibration.active = False
    extra.calibration.probe_editor.busy = lambda: False
    assert extra._mesh_discard_busy() == ''
    objects['print_stats'] = NS(get_status=lambda now: {'state': 'printing'})
    assert extra._mesh_discard_busy() == 'Finish or cancel the print first.'
    objects['print_stats'] = NS(get_status=lambda now: {'state': 'standby'})
    extra.calibration.active = True
    assert extra._mesh_discard_busy() == 'Wait for homing or calibration to finish.'
    extra.calibration.active = False
    objects['wm_material'] = NS(_material_operation_active=lambda kind: kind == 'toolhead_operation',
                                _recovery_attempt_active=lambda: False)
    assert extra._mesh_discard_busy().startswith('Wait for the current filament')


def test_screen_helper_publishes_the_field():
    import wmp_screen_features
    assert 'bed_mesh_discard_available' in wmp_screen_features.MAINTENANCE


def test_discard_drops_the_maintenance_mesh_saved_for_its_bed_temperature(env):
    """Bed Leveling saves the new mesh as default and as bed_<C>; Discard drops both."""
    e = env()
    calibrate(e)
    e.mesh.pmgr.save_profile('bed_60')
    assert 'bed_mesh bed_60' in e.config.status_save_pending
    assert run(e) == 'Discarded the new bed mesh; the saved mesh is active again.'
    assert 'bed_mesh bed_60' not in e.config.status_save_pending
    assert 'bed_60' not in e.mesh.pmgr.get_profiles()
    assert e.config.status_save_pending == {'extruder': {'pid_kp': '25'}}


def test_discard_of_a_named_profile_leaves_other_profiles(env):
    e = env()
    calibrate(e)
    e.mesh.pmgr.save_profile('bed_60')
    run(e, PROFILE='bed_60')
    assert 'bed_mesh default' in e.config.status_save_pending
