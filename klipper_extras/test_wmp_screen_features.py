# SPDX-License-Identifier: GPL-3.0-or-later
"""Real WM feature observations without the legacy material snapshot hot path."""
import copy
import os
import pytest
from test_status_plan_cache import cached_service
from test_wm_material import material, sequence_material, service_material
from wmp_screen_features import MaterialScreen


def publish(screen, now):
    m=screen.material
    old=getattr(m, '_status_observation_cache', None)
    m._status_observation_cache={}
    try:
        screen.state.publish(screen.observe(now), int(now))
    finally:
        m._status_observation_cache=old
    return screen.get_status(now)


def test_live_reader_never_calls_legacy_snapshot_or_builds_procedure_reviews(cached_service, monkeypatch):
    m, objects, values, plans=cached_service
    screen=MaterialScreen(m)
    monkeypatch.setattr(m, 'get_status', lambda *a, **k: pytest.fail('Live observer read legacy snapshot'))
    count=len(plans)
    first=publish(screen, 2.)
    assert first['healthy'] and first['owner']=='standalone'
    assert first['attachment']==m._attachment(2.)
    for now in (2.25, 2.5, 3.):
        current=publish(screen, now)
        assert current['healthy']
    assert len(plans)==count
    # Snapshot reads themselves must not even call the feature observer.
    monkeypatch.setattr(screen, 'observe', lambda now: pytest.fail('Subscription sampled features'))
    assert screen.get_status(100)['observed_ms']==3000


def test_operation_steps_and_explicit_clears_replace_published_values(cached_service):
    m, objects, values, plans=cached_service
    screen=MaterialScreen(m)
    m.filament_operation={'state':'running', 'steps':[{'phase':'heating'}]}
    first=publish(screen, 2.)
    m.filament_operation['steps'][0]['phase']='feeding'
    second=publish(screen, 2.25)
    assert first['filament_operation']['steps'][0]['phase']=='heating'
    assert second['filament_operation']['steps'][0]['phase']=='feeding'
    m.filament_operation={}
    assert publish(screen, 2.5)['filament_operation']=={}


def test_confirmed_empty_bookkeeping_survives_without_status_polling(cached_service):
    m, objects, values, plans=cached_service
    screen=MaterialScreen(m)
    flags=m._filament_state()._load_filament_flags()
    flags['h2']=True
    values['filament_switch_sensor filament2']['filament_detected']=False
    publish(screen, 2.)
    assert flags['h2'] is True
    publish(screen, 2.25)
    assert m._filament_state()._load_filament_flags().get('h2') is False


def test_settled_observations_do_not_read_files(cached_service, monkeypatch):
    m, objects, values, plans=cached_service
    screen=MaterialScreen(m)
    for now in (2., 2.25, 2.5, 3.):publish(screen, now)
    def forbidden(*args, **kwargs):
        pytest.fail('Settled screen observation read a file')
    monkeypatch.setattr('builtins.open', forbidden)
    for now in (3.25, 3.5, 4.):publish(screen, now)


def test_metadata_only_loads_on_demand_and_never_renews_live_timestamp(cached_service, monkeypatch):
    m, objects, values, plans=cached_service
    screen=MaterialScreen(m);publish(screen, 2.)
    observed=screen.get_status(2)['observed_ms']
    original=m.get_status;calls=[]
    monkeypatch.setattr(m,'get_status',lambda *a,**k: calls.append(1) or original(*a,**k))
    from types import SimpleNamespace
    replies = []
    request = SimpleNamespace(get_str={'section': 'core', 'session_id': m.session_id}.__getitem__,
                              get_int={'revision': 0}.__getitem__, send=replies.append)
    screen.handle_metadata(request)
    response, = replies
    assert calls==[1] and response['values']['heater_settings']
    screen.state.metadata(m.session_id, 'core', 0)
    assert calls==[1] and screen.get_status(10)['observed_ms']==observed


def test_openace_live_observer_never_reads_full_owner_or_removal_previews(cached_service, monkeypatch):
    from types import SimpleNamespace as NS
    from test_wmp_openace_dryer_service import Port
    from wmp_openace_dryer_service import DryerService
    m, objects, values, plans=cached_service
    def forbidden(*args, **kwargs):
        pytest.fail('Live observer requested full openACE status/removal preview')
    host=NS(get_status=forbidden, dryers=Port(), unit_management=NS(preview_remove=forbidden, remove=forbidden))
    objects['openace']=host
    live={'session_id':'ace-life', 'config_revision':0, 'connected':{'ace0':True}, 'operation':None}
    objects['openace_live']=NS(get_status=lambda now: live)
    objects['openace_material_state']=NS(get_status=lambda now: {'session_id':'ace-life','legacy_session_id':3,'loaded':{},'job':None})
    objects['gcode']=NS(register_command=lambda *a, **k: None)
    m._dryer_service=DryerService(m)
    screen=MaterialScreen(m)
    first=publish(screen,2.)
    assert first['owner']=='openace'
    assert first['dryers']['ace0']['temperature_c']==28
    assert 'unit_removal_previews' not in first and 'sample_age_s' not in first['dryers']['ace0']
    host.dryers.observed['sample_age_s']=100
    second=publish(screen,3.)
    assert second['dryers'] is first['dryers']
    assert second['state_revision']==first['state_revision']
    host.dryers.observed['state']='ntc_error'
    third=publish(screen,3.25)
    assert third['dryers']['ace0']['state']=='ntc_error'
    assert first['dryers']['ace0']['state']=='stop'

    # The optional owner publication already tracks samples and stale deadlines.
    published = dict(session_id='ace-life', dryers=third['dryers'])
    objects['openace_dryer_state'] = NS(get_status=lambda now: published)
    monkeypatch.setattr(host.dryers, 'status', forbidden)
    assert publish(screen, 4.)['dryers'] is third['dryers']
    published['dryers'] = {'ace0': dict(third['dryers']['ace0'], state='unknown')}
    assert publish(screen, 5.)['dryers']['ace0']['state'] == 'unknown'
    published['session_id'] = 'retired'
    assert publish(screen, 6.)['dryers'] == {}



def test_database_projection_does_not_resample_unchanged_screen_state(cached_service, monkeypatch):
    from types import SimpleNamespace as NS
    m, objects, values, plans=cached_service
    screen=MaterialScreen(m);publish(screen,2.);m._screen_publication=screen
    owners=m._material_owners()
    owners._afc_stopped=False;owners._afc_busy=False;owners._afc_error='';owners._afc_last={}
    calls=[]
    monkeypatch.setattr(owners,'_lane_data',lambda now: calls.append(now) or {})
    assert owners._afc_tick(2.)==4.
    assert calls==[2.]
    owners._afc_tick(4.)
    assert calls==[2.]  # Heartbeats and time do not rebuild the DB projection.
    screen.state.invalidate_metadata('core')
    owners._afc_tick(6.)
    assert calls==[2.,6.]


def test_real_constructor_registers_and_publishes_without_motion(tmp_path):
    from test_combined_upgrade_lifecycle import Printer, Config
    from wm_material import WMMaterial
    printer=Printer(tmp_path)
    printer.objects['extruder2'].get_status=lambda now: {'temperature':25.,'target':0.,'can_extrude':False}
    backend=WMMaterial(Config(printer,tmp_path))
    printer.objects['wm_material']=backend
    assert printer.objects['wmp_screen'] is backend._screen_publication
    for callback in list(printer.events['klippy:ready']):callback()
    screen=backend._screen_publication
    assert screen._tick(10.)==10.25
    status=screen.get_status(100.)
    assert status['healthy'] is True and status['owner']=='standalone'
    assert status['observed_ms']==10000
    assert printer.gcode.issued==[]
    # Shutdown invalidates the same object; subscriptions cannot stay healthy.
    printer.reactor.unregister_timer=lambda timer: printer.reactor.timers.remove(timer)
    screen.stop()
    assert not screen.get_status(101.)['healthy']


def test_filament_review_revision_survives_heartbeats_and_expires_on_geometry(cached_service, monkeypatch):
    m, _, values, _ = cached_service
    screen = MaterialScreen(m)
    calls = []
    service = m._material_status()
    reader = service.screen_details
    monkeypatch.setattr(service, 'screen_details', lambda: calls.append(1) or reader())
    for now in (2., 2.25, 2.5, 3.):
        state = publish(screen, now)
    revision = state['metadata_revisions']['filament']
    details = screen.state.metadata(m.session_id, 'filament', revision)
    assert details['values']['filament_procedures']
    for tick in range(1, 121):
        state = publish(screen, 3. + tick / 4.)
        assert state['metadata_revisions']['filament'] == revision
    assert screen.state.metadata(m.session_id, 'filament', revision) == details
    assert calls == [1]
    values['save_variables']['variables']['t2_position'][0] += .1
    assert publish(screen, 34.)['metadata_revisions']['filament'] > revision
    with pytest.raises(ValueError, match='context changed'):
        screen.state.metadata(m.session_id, 'filament', revision)
    assert calls == [1]


def test_review_revision_tracks_paused_offset_and_ignores_advancing_print(cached_service):
    m, _, _, _ = cached_service
    screen = MaterialScreen(m)
    sd = m.printer.lookup_object('virtual_sdcard')
    m.printer.state = 'printing'
    sd.file_position = 100
    for now in (2., 2.25, 2.5):
        state = publish(screen, now)
    revision = state['metadata_revisions']['filament']
    for index in range(8):
        sd.file_position += 200
        assert publish(screen, 3. + index / 4.)['metadata_revisions']['filament'] == revision
    m.printer.state = 'paused'
    m.printer.paused = True
    paused = publish(screen, 5.)['metadata_revisions']['filament']
    assert paused > revision
    sd.file_position += 1
    assert publish(screen, 5.25)['metadata_revisions']['filament'] > paused


def test_identification_transition_refreshes_nozzle_availability(cached_service, monkeypatch):
    m, *_ = cached_service
    screen = MaterialScreen(m)
    phase = {'state': 'idle'}
    monkeypatch.setattr(screen, '_maintenance', lambda now, th, probe_position: {'maintenance__identification': phase})
    monkeypatch.setattr(m._material_settings(), '_nozzle_edit_problem',
                        lambda now, **kw: 'Identifying' if phase['state'] == 'running' else '')
    assert publish(screen, 2.)['nozzle_edit_ready']
    phase['state'] = 'running'
    assert not publish(screen, 2.25)['nozzle_edit_ready']
    phase['state'] = 'complete'
    assert publish(screen, 2.5)['nozzle_edit_ready']


def test_clearance_changes_publish_without_another_maintenance_change(cached_service):
    from types import SimpleNamespace as NS
    material, objects, _, _ = cached_service
    clearance = {'state': 'raising', 'sequence': 1, 'raised_mm': 0.}
    calibration = NS(probe_editor=NS(), nozzle_scrub=NS(), progress=NS(), nozzle_touch=NS())
    objects['wmp_recovery'] = NS(
        clearance=clearance, calibration=calibration,
        get_status=lambda now: {'bed_clearance': dict(clearance), 'bed_clearance_protocol': 1,
                                'bed_raise_available': not clearance.get('state')},
    )
    screen = MaterialScreen(material)
    first = screen._maintenance(2., {'homed_axes': 'xy'})
    assert first['maintenance__bed_clearance_protocol'] == 1
    # The screen reads wmp_recovery only through this projection; without the
    # field the XYZ page never offers Raise bed (DC-6).
    assert first['maintenance__bed_raise_available'] is False
    clearance['raised_mm'] = 2.
    second = screen._maintenance(2.25, {'homed_axes': 'xy'})
    assert second['maintenance__bed_clearance']['raised_mm'] == 2.
    assert first['maintenance__bed_clearance']['raised_mm'] == 0.


def test_xy_probe_height_refreshes_when_saved_position_changes(cached_service):
    from types import SimpleNamespace as NS

    material, objects, _, _ = cached_service
    screen = MaterialScreen(material)
    reads = []
    calibration = NS(probe_editor=None, nozzle_scrub=None, progress=None, nozzle_touch=None)

    def status(now):
        reads.append(now)
        return {'xy_probe_height': {'base_mm': position[2]}}

    objects['wmp_recovery'] = NS(calibration=calibration, get_status=status)
    position = [299, 290, 8.5, 6.9, 5.8]
    assert screen._maintenance(1, {}, position)['maintenance__xy_probe_height']['base_mm'] == 8.5
    assert screen._maintenance(2, {}, position)['maintenance__xy_probe_height']['base_mm'] == 8.5
    position[2] = 11.2
    assert screen._maintenance(3, {}, position)['maintenance__xy_probe_height']['base_mm'] == 11.2
    assert reads == [1, 3]


def test_paused_dock_preflight_refreshes_when_z_reference_changes(cached_service, monkeypatch):
    m, _, _, _ = cached_service
    screen = MaterialScreen(m)
    valid = True
    reads = []
    m._toolchange_pause = {"state": "paused", "fault_reason": "dock_sensor"}
    monkeypatch.setattr(screen, "_maintenance", lambda now, th, probe_position=None: {
        "maintenance__z_reference_valid": valid,
    })

    def dock_status():
        reads.append(valid)
        return {"dock_rehome": {"state": "needs_clearance" if valid else "blocked"}}

    monkeypatch.setattr(m, "_toolchange_pause_status", dock_status)
    assert publish(screen, 2.)["toolchange_pause"]["dock_rehome"]["state"] == "needs_clearance"
    publish(screen, 2.25)
    assert reads == [True]
    valid = False
    assert publish(screen, 2.5)["toolchange_pause"]["dock_rehome"]["state"] == "blocked"
    assert reads == [True, False]


class _Material:
    session_id = '49195ff1'
    print_submission = {}


def _completion_screen():
    screen = MaterialScreen.__new__(MaterialScreen)  # completion state only
    screen._completed_file = None
    screen._finished_submission = None
    screen._job_submission = None
    screen._job_running = False
    screen.material = _Material()
    return screen


def _revision(path):
    info = os.stat(path)
    return [info.st_dev, info.st_ino, info.st_size, *divmod(info.st_mtime_ns, 10**9)]


def test_completed_print_reports_the_revision_bound_while_printing(tmp_path):
    path = tmp_path / 'part.gcode'
    path.write_text('G28\nG1 X10\n')
    os.utime(path, ns=(1700000000123456789, 1700000000123456789))
    screen = _completion_screen()
    with open(path, 'rb') as stream:
        assert screen._observe_completion({'state': 'printing', 'filename': 'part.gcode'}, stream) == {}
        assert screen._observe_completion({'state': 'paused', 'filename': 'part.gcode'}, stream) == {}
    summary = screen._observe_completion({'state': 'complete', 'filename': 'part.gcode',
                                          'print_duration': 125.5, 'filament_used': 1500.}, None)
    assert summary == {'filename': 'part.gcode', 'file_revision': _revision(path),
                       'print_duration': 125.5, 'filament_used': 1500.}
    assert summary['file_revision'][3:] == [1700000000, 123456789]
    # Another file's completion carries no revision.
    assert screen._observe_completion({'state': 'complete', 'filename': 'other.gcode'}, None) == {
        'filename': 'other.gcode'}


def test_completion_keeps_the_submission_until_the_stream_changes(tmp_path):
    path = tmp_path / 'part.gcode'
    path.write_text('G28\n')
    screen = _completion_screen()
    with open(path, 'rb') as stream, open(path, 'rb') as reopened:
        screen.bind_completed_file('part.gcode', stream, 'print_1')
        screen._observe_completion({'state': 'printing', 'filename': 'part.gcode'}, stream)
        complete = {'state': 'complete', 'filename': 'part.gcode'}
        assert screen._observe_completion(complete, None)['submission_id'] == 'print_1'
        screen._observe_completion({'state': 'printing', 'filename': 'part.gcode'}, reopened)
        summary = screen._observe_completion(complete, None)
        assert 'submission_id' not in summary and summary['file_revision'] == _revision(path)


@pytest.mark.parametrize('state', ['standby', 'cancelled', 'error'])
def test_a_job_that_did_not_complete_forgets_the_bound_file(tmp_path, state):
    path = tmp_path / 'part.gcode'
    path.write_text('G28\n')
    screen = _completion_screen()
    with open(path, 'rb') as stream:
        screen._observe_completion({'state': 'printing', 'filename': 'part.gcode'}, stream)
    assert screen._observe_completion({'state': state, 'filename': 'part.gcode'}, None) == {}
    assert screen._observe_completion({'state': 'complete', 'filename': 'part.gcode'}, None) == {
        'filename': 'part.gcode'}


@pytest.mark.parametrize('value', [-1, float('nan'), float('inf'), True, '60', None])
def test_completion_values_must_be_finite_non_negative_numbers(value):
    summary = _completion_screen()._observe_completion(
        {'state': 'complete', 'filename': 'part.gcode', 'print_duration': value, 'filament_used': value}, None)
    assert summary == {'filename': 'part.gcode'}


def test_empty_or_unreadable_files_are_not_bound(tmp_path):
    empty = tmp_path / 'empty.gcode'
    empty.write_text('')
    screen = _completion_screen()
    with open(empty, 'rb') as stream:
        screen._observe_completion({'state': 'printing', 'filename': 'empty.gcode'}, stream)
    assert screen._completed_file is None
    screen._observe_completion({'state': 'printing', 'filename': 'part.gcode'}, object())
    assert screen._completed_file is None
    assert screen._observe_completion({'state': 'complete', 'filename': 'empty.gcode'}, None) == {
        'filename': 'empty.gcode'}


# The shape WMP_START_PRINT leaves after a screen start (live dev-preview-5).
SCREEN_ID = 'wm-2463191007-1841178378-1'


def _screen_started(screen, filename):
    screen.material.print_submission = {'id': SCREEN_ID, 'session': '49195ff1',
                                        'file': filename, 'state': 'submitted'}


def test_a_screen_start_bound_after_dispatch_completes_with_its_submission(tmp_path):
    """openACE opens the SD stream after WMP_START_PRINT returns, so the
    explicit bind is skipped; the printing observation adopts the submission."""
    path = tmp_path / 'WMP_DP5_MESH_T0_60.gcode'
    path.write_text('G28\nG1 X10\n')
    screen = _completion_screen()
    _screen_started(screen, path.name)
    with open(path, 'rb') as stream:
        screen._observe_completion({'state': 'printing', 'filename': path.name}, stream)
    summary = screen._observe_completion({'state': 'complete', 'filename': path.name,
                                          'print_duration': 1796.5, 'filament_used': 836.5}, None)
    assert summary == {'filename': path.name, 'file_revision': _revision(path),
                       'print_duration': 1796.5, 'filament_used': 836.5, 'submission_id': SCREEN_ID}
    # print_submission stays "submitted"; completion does not change it.
    assert screen.material.print_submission['state'] == 'submitted'


def test_a_reopened_stream_of_the_same_job_keeps_the_submission(tmp_path):
    path = tmp_path / 'part.gcode'
    path.write_text('G28\n')
    screen = _completion_screen()
    _screen_started(screen, 'part.gcode')
    with open(path, 'rb') as stream, open(path, 'rb') as reopened:
        screen._observe_completion({'state': 'printing', 'filename': 'part.gcode'}, stream)
        screen.material.print_submission = {}
        screen._observe_completion({'state': 'printing', 'filename': 'part.gcode'}, reopened)
    assert screen._observe_completion({'state': 'complete', 'filename': 'part.gcode'},
                                      None)['submission_id'] == SCREEN_ID


@pytest.mark.parametrize('end', ['complete', 'cancelled'])
def test_a_later_start_elsewhere_of_the_same_file_has_no_submission(tmp_path, end):
    path = tmp_path / 'part.gcode'
    path.write_text('G28\n')
    screen = _completion_screen()
    _screen_started(screen, 'part.gcode')
    with open(path, 'rb') as stream:
        screen._observe_completion({'state': 'printing', 'filename': 'part.gcode'}, stream)
    screen._observe_completion({'state': end, 'filename': 'part.gcode'}, None)
    # Fluidd starts the same file; the screen record still says "submitted".
    with open(path, 'rb') as again:
        screen._observe_completion({'state': 'printing', 'filename': 'part.gcode'}, again)
    summary = screen._observe_completion({'state': 'complete', 'filename': 'part.gcode'}, None)
    assert 'submission_id' not in summary and summary['file_revision'] == _revision(path)


@pytest.mark.parametrize('change', [{'state': 'unknown'}, {'state': 'refused'}, {'file': 'other.gcode'},
                                    {'session': 'old-session'}, {'id': None}])
def test_only_a_dispatched_submission_of_this_file_and_session_is_adopted(tmp_path, change):
    path = tmp_path / 'part.gcode'
    path.write_text('G28\n')
    screen = _completion_screen()
    _screen_started(screen, 'part.gcode')
    screen.material.print_submission.update(change)
    with open(path, 'rb') as stream:
        screen._observe_completion({'state': 'printing', 'filename': 'part.gcode'}, stream)
    assert 'submission_id' not in screen._observe_completion(
        {'state': 'complete', 'filename': 'part.gcode'}, None)


@pytest.mark.parametrize('end', ['cancelled', 'complete', 'error'])
def test_a_screen_started_job_that_ends_resolves_its_submission(tmp_path, end):
    """Live dev-preview-5: STOP during heating left print_submission
    "submitted" with no outcome, and the screen read it as unconfirmed."""
    path = tmp_path / 'WMP_DP5_MESH_T0_60.gcode'
    path.write_text('G28\n')
    screen = _completion_screen()
    _screen_started(screen, path.name)
    record = screen.material.print_submission
    with open(path, 'rb') as stream:
        screen._observe_completion({'state': 'printing', 'filename': path.name}, stream)
    assert record['job'] == 'printing' and record['state'] == 'submitted'
    if end == 'cancelled':
        screen._reset_completed_file()  # virtual_sdcard:reset_file from the cancel
    screen._observe_completion({'state': end, 'filename': path.name}, None)
    assert record == {'id': SCREEN_ID, 'session': '49195ff1', 'file': path.name,
                      'state': 'submitted', 'job': end}
    screen._observe_completion({'state': 'standby', 'filename': ''}, None)
    assert record['job'] == end


def test_a_start_with_no_job_observed_has_no_outcome(tmp_path):
    screen = _completion_screen()
    _screen_started(screen, 'part.gcode')
    for state in ('standby', 'cancelled'):
        screen._observe_completion({'state': state, 'filename': 'part.gcode'}, None)
    assert 'job' not in screen.material.print_submission


# Live dev-preview-5 151a091a: WMP_DP5_TOWER_T0.gcode started from the screen
# completed with no submission_id.
LIVE_ID = 'wm-1033099410-3565064278-2'


@pytest.mark.parametrize('submitted_at', ['printing', 'complete'])
def test_a_job_seen_printing_while_the_start_is_pending_completes_with_its_submission(
        tmp_path, caplog, submitted_at):
    """The SD job runs (file scan, openACE start) before WMP_START_PRINT
    returns, so the first printing observation sees print_submission still
    "pending" and binds the stream without an id. It is adopted once the
    record is "submitted"."""
    path = tmp_path / 'WMP_DP5_TOWER_T0.gcode'
    path.write_text('G28\nG1 X10\n')
    screen = _completion_screen()
    screen.material.session_id = '3e76ca70'
    record = {'id': LIVE_ID, 'session': '3e76ca70', 'file': path.name, 'state': 'pending'}
    screen.material.print_submission = record
    screen._observe_completion({'state': 'standby', 'filename': ''}, None)
    with open(path, 'rb') as stream:
        printing = {'state': 'printing', 'filename': path.name}
        screen._observe_completion(printing, stream)
        assert screen._completed_file[3] is None
        if submitted_at == 'printing':
            record['state'] = 'submitted'
            with caplog.at_level('INFO'):
                screen._observe_completion(printing, stream)
            assert 'adopted screen submission %s' % LIVE_ID in caplog.text
            assert record['job'] == 'printing'
    record['state'] = 'submitted'
    summary = screen._observe_completion({'state': 'complete', 'filename': path.name,
                                          'print_duration': 612.3, 'filament_used': 1695.8}, None)
    assert summary == {'filename': path.name, 'file_revision': _revision(path),
                       'print_duration': 612.3, 'filament_used': 1695.8, 'submission_id': LIVE_ID}
    assert record['job'] == 'complete'


def test_a_completion_without_a_screen_submission_is_logged_once(tmp_path, caplog):
    path = tmp_path / 'part.gcode'
    path.write_text('G28\n')
    screen = _completion_screen()
    with open(path, 'rb') as stream:
        screen._observe_completion({'state': 'printing', 'filename': 'part.gcode'}, stream)
    with caplog.at_level('INFO'):
        for _ in range(3):
            assert 'submission_id' not in screen._observe_completion(
                {'state': 'complete', 'filename': 'part.gcode'}, None)
    assert caplog.text.count('has no screen submission') == 1


# Live dev-preview-5 65acd15b, WMP_DP5_FAN_T0.gcode: "bound at dispatch",
# then completion "has no screen submission ... finished=<same id>", job
# "ended". set_current_file() leaves print_stats in standby with the new
# filename until openACE resumes the SD job; that standby ended the job.
FAN_ID = 'wm-353319886-3022034248-1'


@pytest.mark.parametrize('reopen', [False, True])
def test_a_dispatch_bound_job_keeps_its_submission_through_the_standby_before_resume(
        tmp_path, caplog, reopen):
    path = tmp_path / 'WMP_DP5_FAN_T0.gcode'
    path.write_text('G28\nG1 X10\n')
    screen = _completion_screen()
    record = {'id': FAN_ID, 'session': '49195ff1', 'file': path.name, 'state': 'submitted'}
    screen.material.print_submission = record
    standby = {'state': 'standby', 'filename': path.name}
    printing = {'state': 'printing', 'filename': path.name}
    with open(path, 'rb') as stream, open(path, 'rb') as reopened:
        screen.bind_completed_file(path.name, stream, FAN_ID)  # WMP_START_PRINT, at dispatch
        for _ in range(3):
            assert screen._observe_completion(standby, stream) == {}
        assert record['job'] == 'printing' and screen._completed_file[3] == FAN_ID
        screen._observe_completion(printing, stream)
        if reopen:
            with caplog.at_level('INFO'):
                screen._sd_reset_file()
            assert 'dropped by reset_file' in caplog.text
            screen._observe_completion(printing, reopened)
        screen._observe_completion(printing, reopened if reopen else stream)
    summary = screen._observe_completion({'state': 'complete', 'filename': path.name,
                                          'print_duration': 1085., 'filament_used': 900.}, None)
    assert summary['submission_id'] == FAN_ID and summary['file_revision'] == _revision(path)
    assert record['job'] == 'complete'
    # A later start of the same file elsewhere does not inherit the id.
    screen._observe_completion({'state': 'standby', 'filename': path.name}, None)
    with open(path, 'rb') as again:
        screen._observe_completion(printing, again)
    later = screen._observe_completion({'state': 'complete', 'filename': path.name}, None)
    assert 'submission_id' not in later and record['job'] == 'complete'


def test_a_running_job_that_returns_to_standby_ends(tmp_path):
    path = tmp_path / 'part.gcode'
    path.write_text('G28\n')
    screen = _completion_screen()
    _screen_started(screen, 'part.gcode')
    with open(path, 'rb') as stream:
        screen.bind_completed_file('part.gcode', stream, SCREEN_ID)
        screen._observe_completion({'state': 'printing', 'filename': 'part.gcode'}, stream)
    screen._observe_completion({'state': 'standby', 'filename': 'part.gcode'}, None)
    assert screen.material.print_submission['job'] == 'ended'


def test_preload_is_a_live_screen_field(cached_service):
    """AUTO-PRELOAD: the subscription carries the same dict as wm_material.preload."""
    import wmp_preload
    m, objects, values, plans=cached_service
    screen=MaterialScreen(m)
    assert publish(screen, 2.)['preload']==wmp_preload.status_of(m)
    held={'enabled': True, 'protocol': 1, 'revision': 3, 'holding': True,
          'heads': [{'head': 'h1', 'state': 'gripped', 'error': '', 'since': 1.0, 'fed': False}],
          'load': wmp_preload.idle_load()}
    m._preload=type('Held', (), {'status': lambda self: copy.deepcopy(held)})()
    assert publish(screen, 2.25)['preload']==held


def test_attention_is_a_live_screen_field(cached_service):
    """ATTENTION-ALERTS: the screen sees when to send wmp/attention/ack on a touch."""
    from types import SimpleNamespace
    import wmp_attention
    m, objects, values, plans=cached_service
    screen=MaterialScreen(m)
    assert publish(screen, 2.)['attention']=={'active': False, 'owners': [], 'waits': [], 'shake': False, 'shake_strength': 'normal'}
    alert={'active': True, 'owners': ['filament:h2'], 'waits': ['filament:h2'], 'shake': True}
    objects['wmp_attention']=SimpleNamespace(get_status=lambda now: dict(alert))
    assert publish(screen, 2.25)['attention']==alert


@pytest.mark.parametrize('enabled,usable', [(True, True), (True, False), (False, True)])
def test_case_light_field_carries_the_attention_setting(cached_service, enabled, usable):
    """The screen's "Flash the case light" row reads it from the subscribed feed."""
    from types import SimpleNamespace
    m, objects, values, plans=cached_service
    objects['wmp_case_light']=SimpleNamespace(enabled=True, attention_enabled=enabled, attention_usable=usable)
    screen=MaterialScreen(m)
    assert publish(screen, 2.)['case_light']=={'enabled': True, 'policy_version': 2,
                                               'attention_enabled': enabled and usable}


# WM-75 round 3: the observe tick runs every 0.5 s at idle and every 0.25 s
# while anything is happening, so the screen stays snappy where it matters.

def tick(screen, now):
    screen._running = True
    screen._files = None
    return screen._tick(now) - now


@pytest.fixture
def screen(cached_service):
    m, objects, values, plans = cached_service
    s = MaterialScreen(m)
    tick(s, 10.)
    tick(s, 20.)                                    # past any start-up activity window
    return s, m, objects, values


def test_idle_tick_is_half_a_second(screen):
    s, m, objects, values = screen
    assert tick(s, 30.) == pytest.approx(.5)


@pytest.mark.parametrize('change', ['filament', 'toolhead', 'printing', 'paused', 'door', 'preload', 'attention'])
def test_activity_keeps_the_quarter_second_tick(screen, change):
    from types import SimpleNamespace
    s, m, objects, values = screen
    if change == 'filament':
        m.filament_operation = {'state': 'running', 'head': 'h2'}
    elif change == 'toolhead':
        m.toolhead_operation = {'state': 'pending'}
    elif change in ('printing', 'paused'):
        read = s._object
        s._object = lambda name, now: (dict(read(name, now), state=change) if name == 'print_stats'
                                       else read(name, now))
    elif change == 'door':
        objects['gcode_button Door_button1'] = SimpleNamespace(get_status=lambda now=None: {'state': 'RELEASED'})
    elif change == 'preload':
        m._preload = SimpleNamespace(status=lambda: {'enabled': True, 'protocol': 1, 'revision': 1, 'holding': True,
                                                     'heads': [], 'load': {'state': 'idle'}})
    elif change == 'attention':
        objects['wmp_attention'] = SimpleNamespace(get_status=lambda now: {'active': True, 'owners': ['pause'],
                                                                         'waits': ['pause'], 'shake': True})
    assert tick(s, 30.) == pytest.approx(.25)


def test_a_sensor_edge_or_a_command_keeps_it_fast_for_two_seconds(screen):
    s, m, objects, values = screen
    values['filament_switch_sensor filament2']['filament_detected'] = (
        not values['filament_switch_sensor filament2']['filament_detected'])
    assert tick(s, 30.) == pytest.approx(.25)
    assert tick(s, 31.9) == pytest.approx(.25)
    assert tick(s, 32.1) == pytest.approx(.5)
    m._command_generation = getattr(m, '_command_generation', 0) + 1
    assert tick(s, 40.) == pytest.approx(.25)
    assert tick(s, 42.1) == pytest.approx(.5)


def test_cached_misses_are_counted_by_name(screen):
    s, m, objects, values = screen
    before = dict(s.memo_misses)
    tick(s, 30.)
    assert sum(s.memo_misses.values()) == sum(before.values())     # an idle tick hits every cache
    m._command_generation = getattr(m, '_command_generation', 0) + 1
    tick(s, 31.)
    assert sum(s.memo_misses.values()) > sum(before.values())
