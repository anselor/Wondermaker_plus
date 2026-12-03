"""Idle display previews may be reused; command admission must remain live."""
import json
from pathlib import Path
import pytest
from test_wm_material import material, sequence_material, service_material, profile_command


@pytest.fixture
def cached_service(service_material, tmp_path, monkeypatch):
    m, objects, state = service_material
    m.ini_path = str(tmp_path / 'tmt1.ini')
    Path(m.ini_path).write_text('[slot]\nmaterial0=0\n')
    m._mtime, m._slots, m.print_submission = None, {}, {}
    calls = []
    original = m._filament_plan
    def observed(head, action, now, cache=None):
        calls.append((head, action))
        return original(head, action, now, cache)
    monkeypatch.setattr(m, '_filament_plan', observed)
    m.get_status(1., detailed=True)
    assert len(calls) == 8
    assert m._material_status()._procedure_status_cache is not None
    return m, objects, state, calls


def test_idle_status_reuses_previews_without_sharing_mutable_output(cached_service):
    m, _, _, calls = cached_service
    first = m.get_status(2., detailed=True)
    assert len(calls) == 8
    assert first['filament_procedures']
    first['filament_procedures'][0]['identity']['brand'] = 'Local draft'
    assert m.get_status(3., detailed=True)['filament_procedures'][0]['identity']['brand'] != 'Local draft'
    assert len(calls) == 8
    # The direct command-side planner does not consult the display cache.
    m._filament_plan(2, 'load', 3.)
    assert len(calls) == 9


@pytest.mark.parametrize('change', ['dock','offset','homing','attachment','sensor',
                                  'generation','feed','purge','history','limit','macro','profile'])
def test_plan_context_changes_rebuild_idle_previews(cached_service, monkeypatch, change):
    m, objects, state, calls = cached_service
    saved = state['save_variables']['variables']
    if change == 'dock': saved['t2_position'][0] += .1
    elif change == 'offset': saved['t2_offset'][2] += .01
    elif change == 'homing': state['toolhead']['homed_axes'] = 'z'
    elif change == 'attachment': monkeypatch.setattr(m._material_status(), '_attachment', lambda now: {'state':'empty','head':''})
    elif change == 'sensor': state['filament_switch_sensor filament2']['filament_detected'] = True
    elif change == 'generation': m._command_generation = getattr(m, '_command_generation', 0) + 1
    elif change == 'feed': m.load_feed_mm = 71.
    elif change == 'purge': m.load_purge_mm = 62.
    elif change == 'history': monkeypatch.setattr(m, '_hotend_material_history', lambda: {'h2': {'material':'ABS'}})
    elif change == 'limit':
        config = objects['configfile'].get_status(2.)
        config['settings']['extruder2']['max_temp'] = 249.
        objects['configfile'].get_status = lambda now: config
    elif change == 'macro': del objects['gcode_macro WIPE_NOZZLE']
    elif change == 'profile': m.cmd_SET_FILAMENT(profile_command(m, PROFILE=json.dumps({'brand':'Updated','material':'PETG','color':'#ab1234'}).encode().hex()))
    m.get_status(2., detailed=True)
    assert len(calls) == 16


def test_active_or_paused_work_never_uses_idle_preview_cache(cached_service):
    m, _, _, calls = cached_service
    m.printer.state = 'printing'
    m.get_status(2., detailed=True)
    assert len(calls) == 16 and m._material_status()._procedure_status_cache is None
    m.get_status(3., detailed=True)
    assert len(calls) == 24


def test_background_status_does_not_prepare_unused_operations(cached_service, monkeypatch):
    m, _, _, calls = cached_service
    calls.clear()
    def unused(*args, **kwargs):
        pytest.fail('Background status attempted filament-view work')
    monkeypatch.setattr(m, '_recipe_write_status', unused)
    monkeypatch.setattr(m._material_status(), '_procedure_status', unused)
    for now in (2., 3., 4.):
        status = m.get_status(now)
        assert status['filament_details_protocol'] == 1
        assert status['filament_procedures'] == []
        assert status['filament_recipe_write'] == {}
        assert status['filament_catalogue'] == []
        assert status['filament_presence']  # Live sensing remains available.
    assert calls == []


def test_details_endpoint_is_read_only_and_revalidates_context(cached_service):
    from types import SimpleNamespace
    m, _, state, calls = cached_service
    responses = []
    m._material_status().handle_details(SimpleNamespace(send=responses.append))
    assert responses[-1]['filament_procedures']
    state['save_variables']['variables']['t2_position'][0] += .1
    m._material_status().handle_details(SimpleNamespace(send=responses.append))
    assert len(calls) == 16
    assert responses[-1]['filament_procedures'] != responses[-2]['filament_procedures']


def test_background_nozzle_metadata_reuses_supported_session_capability(material, tmp_path, monkeypatch):
    from types import SimpleNamespace
    from wmp_nozzles import NozzleSettings
    config, ini = tmp_path/'printer.cfg', tmp_path/'tmt1.ini'
    config.write_text('[extruder2]\nnozzle_diameter: 0.4\n')
    ini.write_text('[nozzle]\ntype2=0\n')
    material._nozzles = NozzleSettings(config, ini)
    original = material.printer.lookup_object
    material.printer.lookup_object = lambda name, default=None: SimpleNamespace(get_status=lambda now: {'settings': {'extruder2': {'nozzle_diameter': .4}}}) if name == 'configfile' else original(name, default)
    checks = []
    monkeypatch.setattr(material._material_settings()._nozzle_runtime, 'supported', lambda name: (checks.append(name), True)[1])
    for now in (1., 2., 3.):
        assert material._nozzle_status(now, detailed=False)['nozzles']['h2']['diameter'] == .4
    assert checks == ['extruder2']
    material._nozzle_status(4., detailed=True)
    assert checks == ['extruder2', 'extruder2']


def test_screen_details_excludes_catalogue_and_full_status(cached_service, monkeypatch):
    from types import SimpleNamespace
    import wmp_material_status
    m, _, state, calls = cached_service
    def forbidden(*args, **kwargs):
        pytest.fail('Touchscreen attempted to load unused catalogue')
    monkeypatch.setattr(wmp_material_status.wmp_orca_profiles, 'read_catalogue', forbidden)
    m._status_catalogue_snapshot = None
    responses = []
    m._material_status().handle_screen_details(SimpleNamespace(send=responses.append))
    first = responses[-1]
    assert set(first) == {'session_id', 'command_generation', 'filament_details_ready',
                          'filament_recipe_write', 'filament_procedures', 'filament_procedure_errors'}
    assert first['filament_details_ready'] and first['filament_procedures']
    assert m._status_catalogue_snapshot is None
    state['save_variables']['variables']['t2_position'][0] += .1
    m._material_status().handle_screen_details(SimpleNamespace(send=responses.append))
    assert responses[-1]['filament_procedures'] != first['filament_procedures']


def test_screen_receipt_revision_tracks_nested_updates(cached_service):
    m, _, _, _ = cached_service
    m.filament_operation = {"id": "one", "state": "complete", "steps": ["done"]}
    revision = m.get_status(2.)["screen_receipt_revision"]
    assert m.get_status(3.)["screen_receipt_revision"] == revision
    m.filament_operation["steps"].append("cleanup complete")
    assert m.get_status(4.)["screen_receipt_revision"] == revision + 1


def test_nozzle_status_uses_compact_owner_but_command_checks_full_owner():
    from types import SimpleNamespace as NS
    from wmp_material_owners import MaterialOwners
    from wmp_material_settings import MaterialSettings

    full_reads = []
    live = dict(session_id='ace', config_revision=3, connected={}, operation=None)
    material_state = dict(session_id='ace', legacy_session_id=42, job=None)
    objects = {
        'openace': NS(get_status=lambda now: full_reads.append(now) or
                      dict(session_id=42, config_revision=3, operation='loading', job=None)),
        'openace_live': NS(get_status=lambda now: live),
        'openace_material_state': NS(get_status=lambda now: material_state),
        'print_stats': NS(get_status=lambda now: {'state': 'standby'}),
        'pause_resume': NS(get_status=lambda now: {'is_paused': False}),
        'virtual_sdcard': NS(is_active=lambda: False, is_cmd_from_sd=lambda: False),
    }
    m = NS(printer=NS(lookup_object=objects.get, get_reactor=lambda: NS(monotonic=lambda: 1.0)),
           _idle_for_filament_settings=lambda now: True)
    settings = NS(material=m)
    m._openace_idle_status = lambda now, cache: MaterialOwners._openace_idle_status(settings, now, cache)
    edit_problem = MaterialSettings._nozzle_edit_problem
    assert edit_problem(settings, 1., {}) == ''
    live['operation'] = 'loading'
    assert 'operation' in edit_problem(settings, 1., {})
    assert full_reads == []
    assert 'operation' in edit_problem(settings, 1.)
    assert full_reads == [1.]



def test_openace_busy_refusal_reads_only_live_busy_fields():
    # DC-3: a finished operation or a lingering job record must not refuse.
    from types import SimpleNamespace as NS
    from wmp_material_owners import openace_busy_now
    objects = {}
    printer = NS(lookup_object=lambda name, default=None: objects.get(name, default))
    assert openace_busy_now(printer, 0) is False
    assert openace_busy_now(printer, 0, {'operation': None, 'job': {'active': True}}) is False
    assert openace_busy_now(printer, 0, {'operation': {'kind': 'load'}}) is True
    objects['openace_ui'] = NS(get_status=lambda now: {'busy': None, 'job': {'active': True}})
    assert openace_busy_now(printer, 0, {'operation': {'kind': 'load'}}) is False
    objects['openace_ui'] = NS(get_status=lambda now: {'busy': {'kind': 'load'}})
    assert openace_busy_now(printer, 0) is True
    owner = NS(operation=None, job_active=True)
    objects['openace'] = owner
    assert openace_busy_now(printer, 0) is False  # the live owner wins over published fields
    owner.operation = 'load'
    assert openace_busy_now(printer, 0) is True
