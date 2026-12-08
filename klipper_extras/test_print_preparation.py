"""Preparation progress is informational; chamber holds honor the live inputs."""
from types import SimpleNamespace as NS
import copy
import pytest
from wmp_print_preparation import PrintPreparation


class Command:
    error = ValueError
    def __init__(self, **values): self.values = values
    def get(self, key, default=None): return self.values.get(key, default)
    def get_float(self, key, default=None, minval=None):
        value = float(self.get(key, default))
        if minval is not None and value < minval: raise self.error(key + ' is below minimum')
        return value


@pytest.fixture
def preparation():
    clock, observations, calls, objects = [0.], [], [], {}
    stats = {'state':'printing', 'filename':'example.gcode'}
    sd = NS(current_file=object())
    door = lambda: 'PRESSED'
    temperatures = {'chamber':lambda:45., 'bed':lambda:60.}
    objects.update(print_stats=NS(get_status=lambda now:dict(stats)), virtual_sdcard=sd)
    for i in (1,2): objects['gcode_button Door_button%d'%i] = NS(get_status=lambda now:{'state':door()})
    objects['heaters'] = NS(lookup_heater=lambda name:NS(get_temp=lambda now:(temperatures['chamber' if name=='chamber' else 'bed'](),45.)))
    objects['gcode'] = NS(run_script_from_command=calls.append)
    def pause(deadline):
        observations.append(copy.deepcopy(feature.state))
        clock[0] = deadline
    printer = NS(lookup_object=lambda name,default=None:objects.get(name,default),
                 get_reactor=lambda:NS(monotonic=lambda:clock[0],pause=pause),
                 is_shutdown=lambda:False, quick_stop_flag=False)
    material = NS(printer=printer, _print_cancel_active=lambda:False)
    feature = PrintPreparation(material)
    return NS(feature=feature,clock=clock,observations=observations,calls=calls,objects=objects,
              stats=stats,sd=sd,temperatures=temperatures,material=material,
              open_door=lambda fn:None)


def test_progress_reads_do_not_change_state_or_hold_machine(preparation):
    v=preparation; f=v.feature
    assert f.get_status(0)=={}
    f.cmd_BEGIN(Command(CHAMBER=0))
    before=copy.deepcopy(f.state)
    assert f.get_status(0)['active']
    assert f.state==before and not v.calls
    assert 'chamber' not in [step['phase'] for step in f.state['steps']]
    f.cmd_STAGE(Command(PHASE='homing'));assert f.get_status(0)['phase']=='homing'
    f.cmd_STAGE(Command(PHASE='printing'));assert not f.get_status(0)['active']
    assert not v.calls


@pytest.mark.parametrize('actual, use_fan', [(36.08, False), (60., True)])
def test_start_bed_wait_allows_small_overshoot_and_restores_cooling_fan(preparation, actual, use_fan):
    v = preparation
    v.temperatures['bed'] = lambda: actual
    v.objects['fan_generic auxiliary_fan'] = NS(
        fan=NS(max_power=.5), get_status=lambda _: {'speed': .125})
    v.feature.cmd_WAIT_START_BED(Command(TARGET=35))
    wait = 'M140 S35\nTEMPERATURE_WAIT SENSOR=heater_bed MINIMUM=34 MAXIMUM=37'
    assert v.calls == (['SET_FAN_SPEED FAN=auxiliary_fan SPEED=1', wait,
                        'SET_FAN_SPEED FAN=auxiliary_fan SPEED=0.25'] if use_fan else [wait])


def test_old_attempt_is_not_shown_for_new_print_of_same_filename(preparation):
    v=preparation;v.feature.cmd_BEGIN(Command())
    v.sd.current_file=object()
    assert not v.feature.get_status(0)['active']
    v.feature.cmd_BEGIN(Command());assert v.feature.get_status(0)['active']


def test_chamber_hold_finishes_after_continuous_stability(preparation):
    v=preparation;v.feature.cmd_BEGIN(Command(CHAMBER=45))
    v.feature.cmd_WAIT_CHAMBER(Command(TARGET=45,BED=60,HOLD=2))
    assert v.clock[0]==2 and v.feature.state['hold_remaining']==0
    assert not v.calls


@pytest.mark.parametrize('source',['chamber','bed','door'])
def test_temperature_or_door_change_restarts_stability_hold(preparation,source):
    v=preparation;v.feature.cmd_BEGIN(Command(CHAMBER=45))
    if source=='door':
        v.objects['gcode_button Door_button1'].get_status=lambda now:{'state':'RELEASED' if 1<=v.clock[0]<1.5 else 'PRESSED'}
    else:
        expected=45 if source=='chamber' else 60
        v.temperatures[source]=lambda: expected+5 if 1<=v.clock[0]<1.5 else expected
    v.feature.cmd_WAIT_CHAMBER(Command(TARGET=45,BED=60,HOLD=2))
    assert v.clock[0]==3.5
    if source=='door':assert any('Close the doors' in row['instruction'] for row in v.observations)


def test_existing_cancel_request_exits_wait_without_creating_a_hold(preparation):
    v=preparation;v.feature.cmd_BEGIN(Command(CHAMBER=45))
    v.material._print_cancel_active=lambda:v.clock[0]>=1
    with pytest.raises(ValueError,match='Print cancelled'):
        v.feature.cmd_WAIT_CHAMBER(Command(TARGET=45,BED=60,HOLD=60))
    v.stats['state']='cancelled'
    assert not v.feature.get_status(1)['active']
    assert not v.calls


def test_safe_cancel_branch_consumes_its_own_stop_request(preparation):
    v=preparation;v.material.stop_requested=lambda:{'scope':'print'}
    def stop(*details):v.calls.append(details);raise ValueError('stopped at existing stop point')
    v.material.check_stop_point=stop
    with pytest.raises(ValueError,match='existing stop point'):
        v.feature.cmd_WAIT_CHAMBER(Command(TARGET=45))
    assert v.calls==[('chamber_preparation', 'during chamber preparation',
                      'homed; chamber temperature stabilization interrupted')]


def test_incomplete_door_configuration_is_visible_not_a_hidden_blocker(preparation):
    v=preparation;v.objects.pop('gcode_button Door_button1');v.objects.pop('gcode_button Door_button2')
    v.feature.cmd_WAIT_CHAMBER(Command(TARGET=45,HOLD=0))
    assert 'door sensing is incomplete' in v.feature.state['note']
    assert not v.feature.get_status(0).get('active',False)


@pytest.mark.parametrize('field',['TARGET','BED','HOLD'])
def test_invalid_wait_numbers_are_explicit_errors(preparation,field):
    values={'TARGET':45,'BED':60,'HOLD':0,field:float('nan')}
    with pytest.raises(ValueError,match='finite'):
        preparation.feature.cmd_WAIT_CHAMBER(Command(**values))


def test_zero_chamber_target_does_not_add_a_wait(preparation):
    v=preparation
    v.feature.cmd_WAIT_CHAMBER(Command(TARGET=0))
    assert v.clock[0]==0 and v.feature.state=={} and v.calls==[]


def test_progress_labels_describe_head_mounting_before_mesh(preparation):
    v=preparation;v.feature.cmd_BEGIN(Command(CHAMBER=0))
    steps=v.feature.get_status(0)['steps']
    labels={row['phase']:row['label'] for row in steps}
    assert 'Mount head' in labels['homing']
    assert 'mounting' not in labels
    assert [row['phase'] for row in steps].index('homing') < [row['phase'] for row in steps].index('mesh')


def test_chamber_values_do_not_need_a_repeated_step_title(preparation):
    v=preparation;v.feature.cmd_BEGIN(Command(CHAMBER=45))
    v.feature.cmd_WAIT_CHAMBER(Command(TARGET=45,BED=60,HOLD=1))
    assert all(row['instruction']=='' for row in v.observations)



def test_mesh_progress_counts_points_without_mutating_probe_session(preparation):
    v=preparation;v.feature.cmd_BEGIN(Command());v.feature.cmd_STAGE(Command(PHASE='mesh'))
    points=[(x,y) for x in range(6) for y in range(6)]
    session=NS(multi_probe_pending=True,results=[(0,0,0)]*6)
    v.objects['bed_mesh']=NS(bmc=NS(probe_mgr=NS(probe_helper=NS(probe_points=points))))
    v.objects['probe']=NS(probe_session=session)
    assert v.feature.get_status(0)['mesh_progress']=={'point':7,'total':36}
    assert len(session.results)==6 and not v.calls
    session.multi_probe_pending=False
    assert 'mesh_progress' not in v.feature.get_status(0)


def test_heating_progress_contains_live_bed_temperature(preparation):
    v=preparation;v.feature.cmd_BEGIN(Command());v.feature.cmd_STAGE(Command(PHASE='bed'))
    v.objects['heater_bed']=NS(get_status=lambda now:{'temperature':43.5,'target':60.})
    assert v.feature.get_status(0)['temperatures']['bed']=={'actual':43.5,'target':60.}


def test_file_scan_progress_is_visible_before_preheat_and_bound_to_sd_attempt(preparation):
    v = preparation
    attempt = v.feature.begin_file_scan('example.gcode', 200)
    assert attempt and v.feature.get_status(0)['phase'] == 'file'
    v.feature.file_scan_progress(attempt, 80)
    assert v.feature.get_status(0)['file_progress'] == {'bytes': 80, 'total': 200}
    assert not v.calls
    v.sd.current_file = object()
    assert not v.feature.get_status(0)['active']
    v.feature.cmd_BEGIN(Command())
    v.feature.file_scan_progress(attempt, 200)
    assert v.feature.get_status(0)['phase'] == 'preheat'
    assert 'file_progress' not in v.feature.get_status(0)


@pytest.mark.parametrize('state,filename,has_stream', [
    ('complete', 'example.gcode', True),
    ('printing', 'previous.gcode', True),
    ('printing', 'example.gcode', False),
])
def test_pre_dispatch_file_scan_never_borrows_previous_print(preparation, state, filename, has_stream):
    v = preparation
    v.stats.update(state=state, filename=filename)
    if not has_stream:
        v.sd.current_file = None
    assert v.feature.begin_file_scan('example.gcode', 200) is None
    assert v.feature.get_status(0) == {}


def test_pending_file_progress_continues_into_the_actual_sd_preparation(preparation):
    v = preparation
    v.stats.update(state='complete', filename='previous.gcode')
    v.sd.current_file = None
    v.sd.is_active = lambda: False
    v.material.session_id = 'session'
    v.material.print_submission = {'id': 'print_1', 'session': 'session', 'file': 'example.gcode', 'state': 'pending'}
    attempt = v.feature.begin_submission(v.material.print_submission, 200)
    assert v.feature.get_status(0)['active']
    v.feature.file_scan_progress(attempt, 160)
    assert v.feature.get_status(0)['file_progress']['bytes'] == 160
    v.material.print_submission['state'] = 'not_started'
    assert not v.feature.get_status(0)['active']
    v.material.print_submission['state'] = 'submitted'
    v.stats.update(state='printing', filename='example.gcode')
    v.sd.current_file = object()
    v.feature.bind_dispatched_submission(v.material.print_submission)
    assert v.feature.get_status(0)['active']
    v.feature.cmd_BEGIN(Command())
    progress = v.feature.get_status(0)
    assert progress['id'] == attempt and progress['active'] and progress['phase'] == 'preheat'
    assert [step['phase'] for step in progress['steps']][:2] == ['file', 'preheat']
    v.feature.file_scan_progress(attempt, 200)
    assert 'file_progress' not in v.feature.get_status(0)


def test_saved_mesh_reports_load_without_probe_progress(preparation):
    feature = preparation.feature
    feature.cmd_BEGIN(Command(MESH='load'))
    feature.cmd_STAGE(Command(PHASE='mesh_load'))
    status = feature.get_status(0)
    assert status['phase'] == 'mesh_load'
    assert {'phase': 'mesh_load', 'label': 'Load saved bed mesh'} in status['steps']
    assert not any(step['phase'] == 'mesh' for step in status['steps'])
    assert 'mesh_progress' not in status


def test_saved_mesh_label_names_its_bed_temperature(preparation):
    feature = preparation.feature
    feature.cmd_BEGIN(Command(MESH='load', MESH_TEMP='60'))
    assert {'phase': 'mesh_load', 'label': 'Load bed mesh measured at 60 C'} in feature.get_status(0)['steps']


def openace_recovery(command='START_PRINT', completed=False, state='resuming', generation=3):
    """printer.openace.recovery exactly as openACE int-10 publishes it
    (openACE 033533d openace/binding/resume.py ResumeTransaction.status())."""
    return {"generation": generation, "job_identity": [1733212345, 7],
            "required_tool": 1, "last_good_tool": 1,
            "state": state,
            "terminal_state": "STOPPED_POSITION_UNCONFIRMED",
            "blocking_flags": [],
            "vendor_pause_attempted": True,
            "faults": [],
            "replay": None if command is None else {
                "command": command, "raw": command + " BED=60 EXTRUDER=220",
                "completed": completed, "refresh_completed": False}}


def _openace_replay(v, **recovery):
    """openACE status with a recovery replaying the print's start macro."""
    status = {'recovery': openace_recovery(**recovery)}
    v.objects['openace'] = NS(get_status=lambda now: status)
    return status


def test_startup_replay_keeps_preparation_active_while_paused(preparation):
    v = preparation
    status_ref = _openace_replay(v)
    v.feature.cmd_BEGIN(Command())
    status = v.feature.get_status(0)
    assert status['active'] and 'resume_replay' not in status
    v.stats['state'] = 'paused'
    status = v.feature.get_status(0)
    assert status['active'] and status['resume_replay'] is True
    assert 'resume_replay' not in v.feature.state and not v.calls
    # The replay completed, openACE stopped running it, or a later attempt began.
    status_ref['recovery']['replay']['completed'] = True
    assert v.feature.get_status(0) == {**v.feature.state, 'active': False}
    status_ref['recovery']['replay']['completed'] = False
    status_ref['recovery']['state'] = 'paused'
    assert not v.feature.get_status(0)['active']
    status_ref['recovery']['state'] = 'resuming'
    assert v.feature.get_status(0)['resume_replay']
    status_ref['recovery'] = openace_recovery(generation=4)
    status = v.feature.get_status(0)
    assert not status['active'] and 'resume_replay' not in status
    status_ref['recovery'] = None
    assert not v.feature.get_status(0)['active']


@pytest.mark.parametrize('owner', ['none', 'other_macro', 'not_running', 'no_replay', 'no_recovery', 'status_error'])
def test_paused_preparation_without_startup_replay_is_inactive(preparation, owner):
    v = preparation
    if owner == 'other_macro':
        _openace_replay(v, command='RESUME')
    elif owner == 'not_running':
        _openace_replay(v, state='paused')
    elif owner == 'no_replay':
        _openace_replay(v, command=None)
    elif owner == 'no_recovery':
        v.objects['openace'] = NS(get_status=lambda now: {'recovery': None})
    elif owner == 'status_error':
        v.objects['openace'] = NS(get_status=lambda now: (_ for _ in ()).throw(RuntimeError('status failed')))
    v.feature.cmd_BEGIN(Command())
    v.stats['state'] = 'paused'
    status = v.feature.get_status(0)
    assert not status['active'] and 'resume_replay' not in status
