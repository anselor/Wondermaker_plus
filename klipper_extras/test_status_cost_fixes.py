"""WM-75 board profile fixes for wm_material status: the openACE part of the
nozzle edit check is reused until openACE's UI status moves, and the status
snapshot embeds its shared observations without copying them."""
from types import SimpleNamespace

import pytest

from wmp_material_settings import MaterialSettings


def settings_world():
    ui_status = {'session': 's1', 'revision': 4, 'busy': None}
    objects = {'openace': object(), 'openace_ui': SimpleNamespace(get_status=lambda now: ui_status)}
    printer = SimpleNamespace(lookup_object=lambda name, default=None: objects.get(name, default))
    material = SimpleNamespace(printer=printer, filament_operation={}, toolhead_operation={},
                               _extruder_service=SimpleNamespace(result={}, journal_error=''),
                               _idle_for_filament_settings=lambda now: True)
    settings = MaterialSettings.__new__(MaterialSettings)
    settings.material = material
    reads = []
    material._openace_idle_status = lambda now, cache=None: reads.append(now) or {}
    return settings, material, objects, ui_status, reads


def test_status_reuses_the_openace_idle_check_until_openace_ui_moves(monkeypatch):
    import wmp_material_settings
    monkeypatch.setattr(wmp_material_settings, 'openace_screen_context', lambda printer, idle_status: None)
    settings, material, objects, ui_status, reads = settings_world()
    assert settings._nozzle_status_problem(1.) == ''
    assert settings._nozzle_status_problem(2.) == ''
    assert len(reads) == 1
    ui_status['revision'] = 5                     # openACE content changed
    assert settings._nozzle_status_problem(3.) == ''
    assert len(reads) == 2
    objects['openace'] = object()                 # a new openACE host
    settings._nozzle_status_problem(4.)
    assert len(reads) == 3


def test_live_conditions_are_never_reused(monkeypatch):
    import wmp_material_settings
    monkeypatch.setattr(wmp_material_settings, 'openace_screen_context', lambda printer, idle_status: None)
    settings, material, objects, ui_status, reads = settings_world()
    assert settings._nozzle_status_problem(1.) == ''
    material.filament_operation = {'state': 'running'}
    assert settings._nozzle_status_problem(2.) == 'Wait for the current operation before editing the nozzle'
    material.filament_operation = {}
    material._idle_for_filament_settings = lambda now: False
    assert settings._nozzle_status_problem(3.) == 'Nozzle settings can only change while idle'


def test_a_failing_openace_check_is_reused_as_failing_until_ui_moves(monkeypatch):
    import wmp_material_settings
    monkeypatch.setattr(wmp_material_settings, 'openace_screen_context', lambda printer, idle_status: None)
    settings, material, objects, ui_status, reads = settings_world()
    def busy(now, cache=None):
        reads.append(now)
        raise ValueError('openACE is busy')
    material._openace_idle_status = busy
    assert settings._nozzle_status_problem(1.).endswith('openACE is busy')
    assert settings._nozzle_status_problem(2.).endswith('openACE is busy') and len(reads) == 1


def test_borrowed_observations_are_the_shared_value_and_others_still_get_copies():
    from wmp_observation import _status_observation, borrow_observation

    class Source:
        def __init__(self):
            self._status_observation_cache = {}
            self.calls = 0

        @_status_observation
        def records(self, now):
            self.calls += 1
            return {'h0': {'state': 'loaded'}}
    source = Source()
    borrowed = borrow_observation(source.records, 1.)
    copied = source.records(1.)
    assert source.calls == 1 and copied == borrowed and copied is not borrowed
    copied['h0']['state'] = 'edited'
    assert borrowed['h0']['state'] == 'loaded'
    assert borrow_observation(source.records, 1.) is borrowed
    source._status_observation_cache = None          # outside a publication: plain call
    assert borrow_observation(source.records, 2.) == {'h0': {'state': 'loaded'}} and source.calls == 2


def test_borrowing_a_replaced_plain_function_just_calls_it():
    from wmp_observation import borrow_observation
    assert borrow_observation(lambda now: {'state': 'empty'}, 1.) == {'state': 'empty'}


def test_presence_reads_profiles_without_copying_all_of_them_and_stays_isolated(monkeypatch):
    import json
    import wmp_filament_state
    from test_wm_material import WMMaterial  # noqa: F401
    from test_wm_material import FakeCommand
    calls = []
    real = wmp_filament_state.borrow_observation
    monkeypatch.setattr(wmp_filament_state, 'borrow_observation',
                        lambda method, *a, **k: calls.append(method.__name__) or real(method, *a, **k))
    state = SimpleNamespace(material=SimpleNamespace(
        printer=SimpleNamespace(lookup_object=lambda name, default=None: SimpleNamespace(
            get_status=lambda now: {'filament_detected': True}) if name.startswith('filament_switch_sensor') else default),
        session_id='s', _status_observation_cache={}))
    profiles = {'h2': {'brand': 'G', 'material': 'PLA', 'color': '#112233', 'appearance': 'gradient',
                       'additional_colors': ['#445566']}}
    settings = SimpleNamespace(material=state.material)
    from wmp_observation import _status_observation
    class Settings:
        def __init__(self):
            self.material = state.material
        @_status_observation
        def _profiles(self):
            return profiles, 'rev'
    store = Settings()
    state.material._profiles = store._profiles
    state.material._material_settings = lambda: store
    filament = wmp_filament_state.FilamentState.__new__(wmp_filament_state.FilamentState)
    filament.material = state.material
    records = wmp_filament_state.FilamentState._sensor_filament_status.__wrapped__(filament, 1.)
    assert calls == ['_profiles']
    records['h2']['identity']['additional_colors'].append('#778899')
    assert profiles['h2']['additional_colors'] == ['#445566']


def test_tool_map_status_copies_its_record_without_deepcopy(monkeypatch):
    import copy
    from wmp_openace_tool_map_service import ToolMapService
    service = ToolMapService.__new__(ToolMapService)
    service.records = {'k': {'state': 'complete'}}
    service.result = {'state': 'complete', 'request': {'tools': {'0': {'head': 'h1'}}}, 'reason': ''}
    service.ace = SimpleNamespace(tool_maps_available=True, slot_assignments_available=True,
                                  unit_adoption_available=False)
    monkeypatch.setattr(copy, 'deepcopy', lambda *a, **k: pytest.fail('deepcopy'))
    status = service.status()
    status['tool_map_operation']['request']['tools']['0']['head'] = 'h3'
    assert service.result['request']['tools']['0']['head'] == 'h1'
    assert status['tool_map_available'] is True and status['atomic_adoption_available'] is False


def test_idle_check_is_computed_once_per_publication_with_its_refusal(monkeypatch):
    from wmp_material_settings import MaterialSettings
    settings = MaterialSettings.__new__(MaterialSettings)
    calls = []
    material = SimpleNamespace(_status_observation_cache={})
    settings.material = material
    def compute(self, now, allow_invalid_recovery=False, filament_request=None):
        calls.append((allow_invalid_recovery, filament_request))
        self._idle_settings_refusal = 'A print is running.'
        return False
    monkeypatch.setattr(MaterialSettings, '_compute_idle_for_filament_settings', compute)
    assert settings._idle_for_filament_settings(1.) is False
    settings._idle_settings_refusal = ''
    assert settings._idle_for_filament_settings(1.) is False
    assert settings._idle_settings_refusal == 'A print is running.'     # the refusal comes back too
    assert settings._idle_for_filament_settings(1., allow_invalid_recovery=True) is False
    assert len(calls) == 2
    material._status_observation_cache = None                           # commands: always fresh
    settings._idle_for_filament_settings(1.)
    settings._idle_for_filament_settings(1.)
    assert len(calls) == 4
