# SPDX-License-Identifier: GPL-3.0-or-later
"""Real WM feature observations without the legacy material snapshot hot path."""
import copy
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
