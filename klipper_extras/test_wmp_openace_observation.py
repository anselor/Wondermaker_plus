"""Public telemetry reuse never supplies cached command admission evidence."""
from types import SimpleNamespace as NS
import pytest
from wmp_openace_adapter import openace_status
from wmp_material_status import MaterialStatus
from wmp_material_owners import MaterialOwners
from wmp_material_settings import MaterialSettings
from wmp_openace_dryer_service import DryerService
from test_wmp_extruder_service import Printer
from test_wmp_openace_dryer_service import Port
from wmp_openace_adapter import OpenAceAdapter


class Host:
    def __init__(self):
        self.status = dict(session_id=4, config_revision=12, job=None, operation=None,
                           units=[dict(id='ace0')], default_tool_map={})
        self.dryers = Port()

    def get_status(self, now):
        return self.status


@pytest.fixture
def publication(tmp_path):
    host = Host()
    host.status.update(job=None, operation=None)
    calls = []
    def read(now):
        calls.append(now)
        return host.status
    host.get_status = read
    printer = Printer()
    printer.objects['openace'] = host
    owner = NS(printer=printer, session_id='helper', profile_path=str(tmp_path/'filaments.json'))
    adapter = OpenAceAdapter(printer, None)
    owner._status_observation_cache = None
    owner._drain_async_completions = lambda now: None
    owner._idle_for_filament_settings = lambda now: True
    owner.printer.objects.update(wm_material=owner,
        pause_resume=NS(get_status=lambda now: {'is_paused': False}),
        virtual_sdcard=NS(is_active=lambda: False, is_cmd_from_sd=lambda: False))
    owners = MaterialOwners.__new__(MaterialOwners)
    owners.material = owner
    owner._openace_idle_status = owners._openace_idle_status
    settings = MaterialSettings.__new__(MaterialSettings)
    settings.material = owner
    dryer = DryerService(owner)
    publisher = MaterialStatus.__new__(MaterialStatus)
    publisher.material = owner
    def snapshot(now):
        return dict(dryer=dryer.status(),
                    nozzle_problem=settings._nozzle_edit_problem(now, ace_status_cache={}))
    publisher._status_snapshot = snapshot
    return owner, host, calls, publisher, adapter, settings


def test_one_publication_shares_snapshot_across_dryer_and_nozzle(publication):
    owner, host, calls, publisher, adapter, settings = publication
    baseline = publisher._status_snapshot(0.)
    assert len(calls) == 2
    calls.clear()
    first = publisher.get_status(1.)
    assert first == baseline
    assert len(calls) == 1
    assert set(first['dryer']['dryers']) == {'ace0'}
    assert first['nozzle_problem'] == ''
    assert owner._status_observation_cache is None
    assert publisher.get_status(2.) == first
    assert len(calls) == 2  # No reuse across publications, even if values match.


def test_command_admission_remains_fresh_inside_publication(publication):
    owner, host, calls, publisher, adapter, settings = publication
    owner._status_observation_cache = {}
    assert settings._nozzle_edit_problem(1., ace_status_cache={}) == ''
    host.status['operation'] = 'loading'
    assert 'Wait for the current openACE operation' in settings._nozzle_edit_problem(1.)
    assert len(calls) == 2
    host.status['config_revision'] += 1
    assert adapter.tool_map_snapshot()['config_revision'] == 13
    assert len(calls) == 3


def test_observations_are_independent_and_owner_replacement_invalidates(publication):
    owner, host, calls, publisher, adapter, settings = publication
    owner._status_observation_cache = {}
    first = openace_status(owner.printer, publication=True)
    first['units'][0]['id'] = 'draft'
    host.status['units'][0]['id'] = 'producer-change'
    assert openace_status(owner.printer, publication=True)['units'][0]['id'] == 'ace0'
    replacement = Host()
    replacement.status['session_id'] = 99
    owner.printer.objects['openace'] = replacement
    assert openace_status(owner.printer, publication=True)['session_id'] == 99
    assert len(calls) == 1


def test_failed_publication_drops_cache_and_failed_read_can_retry(publication):
    owner, host, calls, publisher, adapter, settings = publication
    def fail(now):
        openace_status(owner.printer, now, publication=True)
        raise RuntimeError('failed publication')
    publisher._status_snapshot = fail
    with pytest.raises(RuntimeError, match='failed publication'):
        publisher.get_status(1.)
    assert owner._status_observation_cache is None
    openace_status(owner.printer, publication=True)
    assert len(calls) == 2
    owner._status_observation_cache = {}
    original = host.get_status
    host.get_status = lambda now: (_ for _ in ()).throw(ValueError('offline'))
    with pytest.raises(ValueError, match='offline'):
        openace_status(owner.printer, publication=True)
    host.get_status = original
    assert openace_status(owner.printer, publication=True)['session_id'] == 4


def test_owner_replacement_during_read_never_publishes_old_snapshot(publication):
    owner, host, calls, publisher, adapter, settings = publication
    owner._status_observation_cache = {}
    def replaced(now):
        owner.printer.objects['openace'] = Host()
        return host.status
    host.get_status = replaced
    with pytest.raises(ValueError, match='changed during status observation'):
        openace_status(owner.printer, publication=True)
    assert owner._status_observation_cache == {}


@pytest.mark.parametrize('idle_first', [True, False])
def test_compact_context_reads_once_per_publication(publication, idle_first):
    from wmp_openace_adapter import openace_screen_context
    owner, *_ = publication
    reads = []
    live = dict(session_id='one', config_revision=2, connected={'ace0': True},
                operation={'state': 'original'})
    material = dict(session_id='one', legacy_session_id=7, job={'state': 'original'})

    def producer(payload):
        def read(now):
            reads.append(now)
            return payload
        return NS(get_status=read)

    objects = owner.printer.objects
    objects.update(openace_live=producer(live), openace_material_state=producer(material))
    owner._status_observation_cache = {}
    def observe(idle):
        return openace_screen_context(owner.printer, idle_status=idle)

    observe(idle_first)
    observe(not idle_first)
    idle = observe(True)
    idle['operation']['state'] = idle['job']['state'] = 'changed'
    assert observe(True)['job'] == material['job'] == {'state': 'original'}
    assert observe(True)['operation'] == live['operation'] == {'state': 'original'}
    assert len(reads) == 2
    objects['openace_live'] = producer(dict(live, config_revision=3))
    assert observe(False)['config_revision'] == 3
    assert len(reads) == 4
    owner._status_observation_cache = {}
    observe(True)
    assert len(reads) == 6


def test_identification_check_reads_live_identification_only(publication):
    owner, _, _, _, _, settings = publication
    state = {'state': 'pending'}
    recovery = NS(identification_status=lambda: state,
                  get_status=lambda now: pytest.fail('read unrelated recovery fields'))
    owner.printer.objects['wmp_recovery'] = recovery
    assert settings._identification_pending(1.)
    state['state'] = 'complete'
    assert not settings._identification_pending(1.)
    recovery.identification_status = lambda: None
    assert settings._identification_pending(1.)
    del recovery.identification_status
    recovery.get_status = lambda now: {'identification': {'state': 'running'}}
    assert settings._identification_pending(1.)


def _ui_context(publication, monkeypatch, status):
    import wmp_openace_adapter
    owner, *_ = publication
    derived = []
    original = wmp_openace_adapter._derive_ui_context
    def counting(state):
        derived.append(state.get('revision'))
        return original(state)
    monkeypatch.setattr(wmp_openace_adapter, '_derive_ui_context', counting)
    owner.printer.objects['openace_ui'] = NS(get_status=lambda now: status)
    def observe(idle=False):
        return wmp_openace_adapter.openace_screen_context(owner.printer, idle_status=idle)
    return owner, derived, observe


UI = dict(schema=1, revision=5, session='42', config_revision=3, units=[dict(id='ace0')],
          busy={'kind': 'load'}, job=dict(active=False))


def test_screen_context_same_ui_revision_is_not_derived_again(publication, monkeypatch):
    owner, derived, observe = _ui_context(publication, monkeypatch, dict(UI))
    first = observe()
    idle = observe(True)
    assert derived == [5]
    assert first == dict(session=42, lifetime='42', config_revision=3, units=['ace0'])
    assert idle == dict(session_id=42, config_revision=3, operation={'kind': 'load'}, job=dict(active=False))
    idle['operation']['kind'] = 'changed'  # callers may enrich their copy
    assert observe(True)['operation'] == {'kind': 'load'} and derived == [5]


def test_screen_context_new_ui_revision_is_derived_again(publication, monkeypatch):
    status = dict(UI)
    owner, derived, observe = _ui_context(publication, monkeypatch, status)
    observe()
    status.update(revision=6, config_revision=4, busy=None)
    assert observe()['config_revision'] == 4 and observe(True)['operation'] is None
    assert derived == [5, 6]


@pytest.mark.parametrize('replaced', ['openace', 'openace_ui'])
def test_screen_context_replaced_openace_objects_are_derived_again(publication, monkeypatch, replaced):
    owner, derived, observe = _ui_context(publication, monkeypatch, dict(UI))
    observe()
    objects = owner.printer.objects
    objects[replaced] = (NS(get_status=lambda now: dict(UI, session='43')) if replaced == 'openace_ui'
                         else NS(get_status=objects['openace'].get_status))
    observe()
    assert derived == [5, 5]


def test_screen_context_without_revision_is_derived_every_time(publication, monkeypatch):
    status = {k: v for k, v in UI.items() if k != 'revision'}
    owner, derived, observe = _ui_context(publication, monkeypatch, status)
    observe(); observe(True)
    assert derived == [None, None]
