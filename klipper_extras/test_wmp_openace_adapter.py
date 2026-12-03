"""WM+ consumer tests against the public types; no backend tracking access."""
from types import SimpleNamespace
import pytest

pytest.importorskip('openace.interfaces.printer_service')
from openace.interfaces.printer_service import BoundedERequest
from test_wmp_extruder_service import service


class PublicApi:
    def __init__(self):
        self.provider = None
        self.calls = []
        self.result = None
        self.lost_reply = False

    def register_provider(self, provider): self.provider = provider

    def plan(self, request):
        self.calls.append(('plan', request))
        return {'supported': True, 'allowed': True, 'context': 'public-context'}

    def execute(self, request, context):
        assert context == 'public-context'
        self.calls.append(('execute', request))
        physical = self.provider.execute(BoundedERequest(
            request.head, request.distance_mm, request.feed_mm_min, 'op'))
        self.result = dict(client_session=request.client_session, request_id=request.request_id,
                           head=request.head, requested_mm=request.distance_mm,
                           state='complete', settled_mm=physical.settled_mm,
                           motion_settled=True, assist_cleanup='not_needed', backend_session='backend', operation_id='op')
        if self.lost_reply: raise TimeoutError('reply lost')
        return self.result

    def lookup(self, session, request_id):
        self.calls.append(('lookup', session, request_id))
        return self.result


def connect(svc):
    api = PublicApi()
    svc.printer.objects['openace'] = SimpleNamespace(printer_services=api)
    svc._ready()
    return api


def test_public_callback_moves_once_without_recursive_dispatch(tmp_path):
    svc = service(tmp_path)
    api = connect(svc)
    assert svc.submit('session', 'r', 'h2', 10)['state'] == 'complete'
    assert [call[0] for call in api.calls] == ['plan', 'execute']
    assert sum(c.startswith('G1') for c in svc.printer.gcode.commands) == 1
    assert svc.owner._filament_checks == {'h2': True}  # No standalone bookkeeping under ACE.
    svc.submit('session', 'r', 'h2', 10)
    assert len(api.calls) == 2


def test_lost_reply_uses_matching_public_result_without_replaying(tmp_path):
    svc = service(tmp_path)
    api = connect(svc)
    api.lost_reply = True
    with pytest.raises(TimeoutError): svc.submit('session', 'r', 'h2', 10)
    assert svc.result['state'] == 'complete'
    assert svc.result['settled_mm'] == 10
    assert svc.submit('session', 'r', 'h2', 10)['state'] == 'complete'
    assert sum(c.startswith('G1') for c in svc.printer.gcode.commands) == 1


def test_backend_replacement_requires_provider_registration(tmp_path):
    svc = service(tmp_path)
    connect(svc)
    svc.printer.objects['openace'] = SimpleNamespace(printer_services=PublicApi())
    assert not svc.status()['extruder_service_ready']
    with pytest.raises(ValueError, match='unavailable'): svc.submit('session', 'r', 'h2', 10)
    assert not svc.printer.gcode.commands


def test_public_provider_declares_direction_and_integer_steps(tmp_path):
    svc = service(tmp_path)
    api = connect(svc)
    caps = api.provider.capabilities('h2')
    assert not caps.problem(BoundedERequest('h2', -10, 300, 'op'))
    assert caps.problem(BoundedERequest('h2', 1.5, 300, 'op'))
    assert not caps.problem(BoundedERequest('h2', 10, 300, 'op'))


def test_signed_retract_uses_same_provider_once_and_preserves_negative_result(tmp_path):
    svc = service(tmp_path)
    api = connect(svc)
    result = svc.submit('session', 'retract', 'h2', -10)
    assert result['state'] == 'complete' and result['settled_mm'] == -10
    assert api.calls[0][1].kind == 'bounded_e'
    assert svc.printer.gcode.commands.count('G1 E-20 F150') == 1
    svc.submit('session', 'retract', 'h2', -10)
    assert len(api.calls) == 2


def test_old_forward_only_host_refuses_reverse_without_standalone_fallback(tmp_path):
    svc = service(tmp_path)
    api = connect(svc)
    api.plan = lambda request: dict(supported=request.kind == 'forward_e', allowed=False,
                                    reason='Signed service unsupported')
    with pytest.raises(ValueError, match='unsupported'):
        svc.submit('session', 'old', 'h2', -10)
    assert svc.result['state'] == 'refused'
    assert svc.printer.gcode.commands == []


def test_reverse_native_failure_keeps_signed_partial_when_lookup_unavailable(tmp_path):
    svc = service(tmp_path)
    api = connect(svc)
    svc.printer.gcode.fail = 'RESTORE_GCODE_STATE'
    with pytest.raises(RuntimeError, match='native safety failure'):
        svc.submit('session', 'partial', 'h2', -10)
    assert svc.result['state'] == 'unknown' and svc.result['settled_mm'] == -10
    assert svc.result['bounded_e']['parser'] == 'failed'
    assert api.result is None
    restored = service(tmp_path)
    assert restored.result['settled_mm'] == -10
    restored.submit('session', 'partial', 'h2', -10)
    assert restored.printer.gcode.commands == []


def test_reverse_availability_is_observational_scoped_and_refreshes(tmp_path):
    svc = service(tmp_path)
    api = connect(svc)
    available = svc.status()
    assert available['extruder_service_reverse_heads'] == {'h0': False, 'h1': False, 'h2': True, 'h3': False}
    assert available['extruder_service_reverse'] is True
    assert svc.records == {} and svc.printer.gcode.commands == []
    assert [call[0] for call in api.calls] == ['plan']
    assert api.calls[0][1].kind == 'bounded_e' and api.calls[0][1].distance_mm == -1
    original = api.plan
    api.plan = lambda request: dict(supported=False, allowed=False, reason='Source presence unavailable')
    assert not svc.status()['extruder_service_reverse']
    api.plan = original
    assert svc.status()['extruder_service_reverse']
    svc.owner._attachment = lambda now: dict(state='unknown', head='')
    assert not svc.status()['extruder_service_reverse']
    assert svc.records == {} and svc.printer.gcode.commands == []


def test_reverse_probe_handles_old_public_types_and_broken_optional_api(tmp_path, monkeypatch):
    import openace.interfaces.printer_service as public
    svc = service(tmp_path)
    api = connect(svc)
    original = public.ServiceRequest
    def legacy(*args, **kwargs):
        if kwargs.get('kind') == 'bounded_e':
            raise ValueError('unsupported printer service action')
        return original(*args, **kwargs)
    monkeypatch.setattr(public, 'ServiceRequest', legacy)
    assert not svc.status()['extruder_service_reverse']
    assert not api.calls
    monkeypatch.setattr(public, 'ServiceRequest', original)
    api.plan = lambda request: None
    assert not svc.status()['extruder_service_reverse']
    assert svc.records == {} and svc.printer.gcode.commands == []


def test_refresh_recovers_late_result_after_restart_without_moving(tmp_path):
    svc = service(tmp_path)
    api = connect(svc)
    api.lost_reply = True
    lookup = api.lookup
    api.lookup = lambda *args: None
    with pytest.raises(TimeoutError): svc.submit('session', 'r', 'h2', 10)
    assert svc.result['state'] == 'unknown'
    restored = service(tmp_path)
    restored.owner.session_id = 'restarted'
    restored.printer.objects['openace'] = SimpleNamespace(printer_services=api)
    restored._ready()
    api.lookup = lookup
    assert restored.refresh('session', 'r', 'h2')['state'] == 'complete'
    assert service(tmp_path).result['state'] == 'complete'
    assert not restored.printer.gcode.commands
    assert sum(c[0] == 'execute' for c in api.calls) == 1
    assert restored.submit('session', 'r', 'h2', 10)['state'] == 'complete'


@pytest.mark.parametrize('change', [dict(client_session='other'), dict(request_id='other'),
                                   dict(head='h1'), dict(requested_mm=20)])
def test_refresh_rejects_uncorrelated_result(tmp_path, change):
    svc = service(tmp_path)
    api = connect(svc)
    svc.submit('session', 'r', 'h2', 10)
    svc.result['state'] = 'unknown'
    api.result.update(change)
    with pytest.raises(ValueError, match='Uncorrelated'):
        svc.refresh('session', 'r', 'h2')
    assert svc.result['state'] == 'unknown'


def test_refresh_keeps_unconfirmed_cleanup_unresolved(tmp_path):
    svc = service(tmp_path)
    api = connect(svc)
    svc.submit('session', 'r', 'h2', 10)
    svc.result['state'] = 'unknown'
    api.result.update(state='interrupted', assist_cleanup='unconfirmed')
    assert svc.refresh('session', 'r', 'h2')['state'] == 'unknown'
    with pytest.raises(ValueError, match='unknown'):
        svc.submit('session', 'next', 'h2', 10)
    api.result['assist_cleanup'] = 'confirmed'
    assert svc.refresh('session', 'r', 'h2')['state'] == 'interrupted'


def test_refresh_storage_failure_keeps_uncertainty(tmp_path, monkeypatch):
    svc = service(tmp_path)
    api = connect(svc)
    svc.submit('session', 'r', 'h2', 10)
    svc.result['state'] = 'unknown'
    def fail(): raise OSError('disk full')
    monkeypatch.setattr(svc, '_persist', fail)
    with pytest.raises(OSError): svc.refresh('session', 'r', 'h2')
    assert svc.result['state'] == 'unknown'
    assert not svc.status()['extruder_service_ready']


def test_public_plan_refusal_records_reason_without_executing(tmp_path):
    svc = service(tmp_path)
    api = connect(svc)
    api.plan = lambda request: {'supported': True, 'allowed': False, 'reason': 'Head is held by another operation'}
    with pytest.raises(ValueError, match='held by another operation'):
        svc.submit('session', 'r', 'h2', 10)
    assert svc.result['state'] == 'refused' and svc.result['settled_mm'] == 0
    assert svc.result['reason'] == 'Head is held by another operation'
    assert not api.calls and not svc.printer.gcode.commands
    assert service(tmp_path).result['state'] == 'refused'


def test_optional_registration_failure_does_not_abort_printer_ready(tmp_path, caplog):
    svc = service(tmp_path)
    api = PublicApi()
    def fail(provider): raise RuntimeError('unsupported provider contract')
    api.register_provider = fail
    svc.printer.objects['openace'] = SimpleNamespace(printer_services=api)
    svc._ready()
    assert not svc.status()['extruder_service_ready']
    assert 'could not register' in caplog.text
    with pytest.raises(ValueError, match='unavailable'):
        svc.submit('session', 'r', 'h2', 10)
    assert svc.result['state'] == 'refused'
    assert not svc.printer.gcode.commands
