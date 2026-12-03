"""Public dryer consumer: command receipts never manufacture device state."""
import copy
from types import SimpleNamespace
import pytest
from wmp_openace_dryer_service import DryerService


class Request:
    def __init__(self, **values): self.values, self.response = values, None
    def get_str(self, name, default=None): return self.values.get(name, default)
    def get_int(self, name, default=None): return self.values.get(name, default)
    def send(self, value): self.response = value
    def error(self, message): return ValueError(message)


class Port:
    def __init__(self):
        self.calls, self.receipts = [], {}
        self.observed = dict(unit='ace0', session=1, connected=True, supported=True,
            state='stop', temperature_c=28, humidity_percent=41, target_c=0,
            remaining_minutes=0, duration_minutes=0, sample_age_s=0,
            limits=dict(minimum_c=15, maximum_c=65, maximum_minutes=1440))
    def status(self, unit): return copy.deepcopy(self.observed)
    def lookup(self, request_id): return copy.deepcopy(self.receipts.get(request_id))
    def start(self, **request): return self.execute('start', request)
    def stop(self, **request): return self.execute('stop', request)
    def execute(self, action, request):
        self.calls.append((action, request))
        receipt = dict(request, session=1, state='pending', reason='')
        self.receipts[request['request_id']] = receipt
        return copy.deepcopy(receipt)


@pytest.fixture
def setup():
    port = Port()
    host = SimpleNamespace(dryers=port, get_status=lambda now: dict(units=[dict(id='ace0')]))
    objects = {'openace': host}
    printer = SimpleNamespace(lookup_object=lambda name, default=None: objects.get(name, default),
        get_reactor=lambda: SimpleNamespace(monotonic=lambda: 1.))
    service = DryerService(SimpleNamespace(printer=printer, session_id='wm-session'))
    return service, port, objects


def request(id='start-1', **kwargs):
    return Request(session='wm-session', id=id, unit='ace0', unit_session=1,
                   temperature_c=45, duration_minutes=1440, **kwargs)


def test_start_receipt_does_not_override_observed_state_and_duplicates_do_not_dispatch(setup):
    service, port, objects = setup
    r = request(); service.handle_start(r)
    assert r.response['result']['state'] == 'pending'
    public_id = r.response['request_id']
    port.receipts[public_id]['state'] = 'acknowledged'
    status = service.status()
    assert status['dryer_operations']['ace0']['result']['state'] == 'acknowledged'
    assert status['dryers']['ace0']['state'] == 'stop'
    service.handle_start(request())  # A repeated press is simply sent again.
    assert len(port.calls) == 2


def test_stop_can_supersede_pending_start(setup):
    service, port, objects = setup
    service.handle_start(request())
    r = request('stop-1'); service.handle_stop(r)
    assert [call[0] for call in port.calls] == ['start', 'stop']
    assert r.response['action'] == 'stop'


@pytest.mark.parametrize('change', ['temperature', 'duration', 'unsupported', 'disconnected'])
def test_invalid_start_never_dispatches(setup, change):
    service, port, objects = setup
    r = request()
    if change == 'temperature': r.values['temperature_c'] = 66
    elif change == 'duration': r.values['duration_minutes'] = 1441
    elif change == 'unsupported': port.observed['supported'] = False
    else: port.observed['connected'] = False
    with pytest.raises(ValueError): service.handle_start(r)
    assert not port.calls


def test_start_accepts_previous_helper_session_with_same_live_device(setup):
    service, port, _ = setup
    r = request()
    r.values['session'] = 'old'
    service.handle_start(r)
    assert [call[0] for call in port.calls] == ['start']


def test_stop_is_forwarded_without_identity_or_device_checks(setup):
    service, port, objects = setup
    port.observed['connected'] = False
    r = Request(unit='ace0')
    service.handle_stop(r)
    assert [call[0] for call in port.calls] == ['stop']
    assert r.response['action'] == 'stop'


def test_absent_owner_exposes_no_dryers(setup):
    service, port, objects = setup
    objects.clear()
    assert service.status() == dict(dryers={}, dryer_operations={})


def test_public_producer_start_stop_pairing(tmp_path):
    import importlib.util
    import os
    path = os.environ.get('OPENACE_DRYER_FACTORY')
    if not path:
        pytest.skip('Supply the public offline dryer factory')
    spec = importlib.util.spec_from_file_location('public_dryer_pairing', path)
    factory = importlib.util.module_from_spec(spec); spec.loader.exec_module(factory)
    case = factory.boot(tmp_path / 'producer')
    try:
        printer = SimpleNamespace(lookup_object=lambda name, default=None: case.host if name == 'openace' else default,
            get_reactor=lambda: SimpleNamespace(monotonic=lambda: 100.))
        service = DryerService(SimpleNamespace(printer=printer, session_id='wm-session'))
        assert service.status()['dryers']['ace0']['supported']
        start = request(); start.values['unit_session'] = case.host.dryers.status('ace0')['session']
        service.handle_start(start)
        case.wait(lambda: case.host.dryers.lookup(start.response['request_id'])['state'] != 'pending')
        result = service.status()['dryer_operations']['ace0']['result']
        assert result['state'] == 'acknowledged', result
        service.handle_start(start)
        assert start.response['result'] == result
        stop = request('stop-1'); stop.values['unit_session'] = start.values['unit_session']
        service.handle_stop(stop)
        case.wait(lambda: case.host.dryers.lookup(stop.response['request_id'])['state'] != 'pending')
        result = service.status()['dryer_operations']['ace0']['result']
        assert result['state'] == 'acknowledged', result
    finally:
        case.close()
