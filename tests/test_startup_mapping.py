"""Startup errors must never persist a temporary logical-tool mapping."""
import pytest
from test_print_recovery import RecoveryModel


class StartupFailure(RuntimeError):
    pass


@pytest.mark.parametrize('initial', [0, 2, 3])
@pytest.mark.parametrize('first_tool', [False, True])
@pytest.mark.parametrize('failure', [None, 'TEMPERATURE_WAIT', 'G28',
                                     'BED_MESH_CALIBRATE', 'SAVE_CONFIG_NO_RESTART'])
def test_mapping_survives_startup_and_interruption(initial, first_tool, failure):
    model = RecoveryModel()
    mapping = [3, 1, 0, 2]
    model.sv.update({'box_modify_t%d' % i: head for i, head in enumerate(mapping)})
    model.sv['probe_with_initial_tool'] = first_tool
    expected_probe = mapping[initial] if first_tool else 0

    class Events(list):
        def append(self, event):
            super().append(event)
            # Every command boundary, including failed ones, preserves the
            # user's persisted mapping. This also exercises nested G28 macros.
            assert [model.sv['box_modify_t%d' % i] for i in range(4)] == mapping
            if event[0] == failure:
                raise StartupFailure(failure)

    model.events = Events()
    if failure:
        with pytest.raises(StartupFailure):
            model.start(INITIAL_TOOL=initial)
    else:
        model.start(INITIAL_TOOL=initial)
        tools = [event[1]['tool'] for event in model.events if event[0] == 'PHYSICAL_TOOL']
        assert tools[0] == expected_probe
        assert tools[-1] == mapping[initial]
        heater = 'extruder' + (str(expected_probe) if expected_probe else '')
        assert ('SET_HEATER_TEMPERATURE', {'HEATER': heater, 'TARGET': '140'}) in model.events
    assert [model.sv['box_modify_t%d' % i] for i in range(4)] == mapping
    model.restart()
    assert [model.sv['box_modify_t%d' % i] for i in range(4)] == mapping


@pytest.mark.parametrize('first_tool', [False, True])
def test_saved_mesh_start_without_default_measures_full_mesh_and_continues(first_tool):
    model = RecoveryModel()
    model.sv['probe_with_initial_tool'] = first_tool
    model.p['bed_mesh']['profiles'].pop('default')
    model.disk_profiles.pop('default')
    model.run('G31')
    model.start(INITIAL_TOOL=3, ADAPTIVE=1)
    probes = [args for command, args in model.events if command == 'BED_MESH_CALIBRATE']
    assert len(probes) == 1 and probes[0].get('PROFILE') == 'wmp_print'
    assert 'ADAPTIVE' not in probes[0]
    assert model.p['bed_mesh']['profile_name'] == 'wmp_print'
    assert model.p['gcode_macro START_PRINT']['print_body_ready'] is True
    assert model.sv['probe_tool'] == (3 if first_tool else 0)
    assert not any(command == 'BED_MESH_PROFILE_BASE' and args.get('LOAD') == 'default'
                   for command, args in model.events)


def test_saved_default_still_loads_without_unrequested_reprobe():
    model = RecoveryModel()
    model.run('G31')
    model.start(INITIAL_TOOL=3)
    assert not any(command == 'BED_MESH_CALIBRATE' for command, args in model.events)
    assert any(command == 'BED_MESH_PROFILE_BASE' and args.get('LOAD') == 'default'
               for command, args in model.events)
    assert model.sv['probe_tool'] == 0


@pytest.mark.parametrize('failed_selection', [1, 2])
@pytest.mark.parametrize('reference_lost', [False, True])
def test_openace_startup_replay_finishes_only_incomplete_stages(failed_selection, reference_lost):
    model = RecoveryModel()
    model.p['wm_material'] = {}
    model.material_handlers = {
        '_WMP_RECOVERY_JOB_' + stage: lambda: None for stage in ('CLEAR', 'BEGIN', 'COMMIT')
    }
    model.p['openace'] = {'tool_extruder_index': {'2': 0}}

    class InterruptSelection(list):
        selections = 0

        def append(self, event):
            super().append(event)
            if event[0] == 'T2':
                if not self.selections:
                    assert self[-2] == ('_WMP_PRINT_STAGE', {'PHASE': 'initial_tool', 'TOOL': '2'})
                self.selections += 1
                if self.selections == failed_selection:
                    raise StartupFailure('selection interrupted')

    model.events = InterruptSelection()
    with pytest.raises(StartupFailure):
        model.start(INITIAL_TOOL=2)
    macro = model.p['gcode_macro START_PRINT']
    assert macro['openace_start_stage'] == ('prepared' if failed_selection == 1 else 'purged')
    model.p['print_stats']['state'] = 'paused'
    if reference_lost:
        model.p['wmp_recovery']['z_reference_valid'] = False

    replay_from = len(model.events)
    model.start(INITIAL_TOOL=2, OPENACE_REPLAY=1)
    replay = model.events[replay_from:]
    assert any(command == 'G28' for command, _ in replay) is reference_lost
    assert any(command == 'BED_MESH_CALIBRATE' for command, _ in replay) is reference_lost
    assert any(command == 'M109' for command, _ in replay)
    assert sum(command == 'G1' and args.get('E') == '20' for command, args in model.events) == 1
    assert macro['print_body_ready'] is True

    replay_from = len(model.events)
    model.start(INITIAL_TOOL=2, OPENACE_REPLAY=1)
    assert model.events[replay_from:] == []
    model.p['wmp_recovery']['z_reference_valid'] = False
    with pytest.raises(ValueError, match='after the print body'):
        model.start(INITIAL_TOOL=2, OPENACE_REPLAY=1)
    assert model.events[replay_from:] == []


@pytest.mark.parametrize('change', ['file', 'assignment'])
def test_openace_replay_refuses_stale_startup(change):
    model = RecoveryModel()
    model.p['openace'] = {'tool_extruder_index': {'2': 0}}
    macro = model.p['gcode_macro START_PRINT']
    file_name = model.p['print_stats']['filename']
    macro.update(openace_start_stage='prepared', openace_start_head=0,
                 openace_start_file=file_name.encode('utf-8').hex())
    if change == 'file':
        model.p['print_stats']['filename'] = 'other.gcode'
        reason = 'selected print'
    else:
        model.p['openace']['tool_extruder_index']['2'] = 1
        reason = 'initial tool assignment'
    with pytest.raises(ValueError, match=reason):
        model.start(INITIAL_TOOL=2, OPENACE_REPLAY=1)
    assert model.events == []


def test_openace_replay_asks_to_clear_partial_purge_once():
    model = RecoveryModel()
    model.p['openace'] = {'tool_extruder_index': {'2': 0}}

    class InterruptPurge(list):
        def append(self, event):
            super().append(event)
            if event[0] == 'G1' and event[1].get('E') == '20':
                raise StartupFailure('purge interrupted')

    model.events = InterruptPurge()
    with pytest.raises(StartupFailure):
        model.start(INITIAL_TOOL=2)
    macro = model.p['gcode_macro START_PRINT']
    assert macro['openace_start_stage'] == 'purging'
    model.p['print_stats']['state'] = 'paused'
    model.events = []

    with pytest.raises(ValueError, match='Clear the purge line'):
        model.start(INITIAL_TOOL=2, OPENACE_REPLAY=1)
    assert macro['openace_start_stage'] == 'prepared'
    assert [command for command, _ in model.events] == [
        'SET_GCODE_VARIABLE', '_WMP_OPENACE_START_PURGE_RETRY']

    model.events.clear()
    model.start(INITIAL_TOOL=2, OPENACE_REPLAY=1)
    assert not any(command in ('G28', 'BED_MESH_CALIBRATE') for command, _ in model.events)
    assert sum(command == 'G1' and args.get('E') == '20' for command, args in model.events) == 1
    assert macro['print_body_ready'] is True
