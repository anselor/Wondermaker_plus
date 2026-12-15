"""Consumer contract tests; optional public DTOs, no backend implementation access."""
import copy
import importlib.util
import os
import sys
from types import SimpleNamespace
import pytest
from test_wmp_extruder_service import service


@pytest.fixture
def contract(monkeypatch):
    path = os.environ.get('OPENACE_FILAMENT_CONTRACT_PATH')
    if path:
        name = 'openace.interfaces.filament_service'
        spec = importlib.util.spec_from_file_location(name, path)
        module = importlib.util.module_from_spec(spec)
        monkeypatch.setitem(sys.modules, name, module)
        spec.loader.exec_module(module)
        return module
    return pytest.importorskip('openace.interfaces.filament_service')


@pytest.fixture
def facade(tmp_path, contract):
    adapter = service(tmp_path).ace
    class PublicFacade:
        def __init__(self):
            self.calls = []
            self.record = None
            self.allowed = True
            self.no_op = False
            self.on_call = lambda: None
        def plan(self, request):
            self.calls.append(('plan', request))
            source = None if self.no_op else 'source-choice'
            choices = () if self.no_op else (contract.FilamentSourceChoice(source, request.head, 'direct', 'External spool'),)
            plan = contract.FilamentServicePlan('backend', request, True, self.allowed,
                'Choose a source' if not self.allowed else '', choices, source,
                'review-context' if self.allowed else None, no_op=self.no_op)
            self.on_call()
            return plan.status()
        def execute(self, request, context):
            self.calls.append(('execute', request, context))
            self.record = contract.FilamentServiceResult('backend', request.client_session, request.request_id,
                'operation', request.head, request.action, None if self.no_op else 'source-choice', 'running').status()
            self.on_call()
            return copy.deepcopy(self.record)
        def lookup(self, session, request_id):
            self.calls.append(('lookup', session, request_id)); self.on_call()
            return copy.deepcopy(self.record)
        def status(self, operation_id, backend_session):
            self.calls.append(('status', operation_id, backend_session)); self.on_call()
            return copy.deepcopy(self.record)
        def cancel(self, operation_id, backend_session):
            self.calls.append(('cancel', operation_id, backend_session)); self.on_call()
            return copy.deepcopy(self.record)
        def continue_operation(self, operation_id, backend_session, continuation, context, request_id):
            self.calls.append(('continue', operation_id, backend_session, continuation, context, request_id))
            self.record.update(state='running', waiting=None,
                last_continuation=dict(request_id=request_id, continuation=continuation, context=context, outcome='running'))
            self.on_call()
            return copy.deepcopy(self.record)
    port = PublicFacade()
    adapter.printer.objects['openace'] = SimpleNamespace(filament_services=port)
    return adapter, port


def start(adapter, action='load'):
    return adapter.run_filament(adapter.prepare_filament('ui-session', 'request', 'h2', action))


def test_filament_facade_plan_execute_lookup_are_distinct(facade):
    adapter, port = facade
    assert adapter.filament_services_available
    prepared = adapter.prepare_filament('ui-session', 'request', 'h2', 'load')
    assert len(port.calls) == 1 and prepared[2]['selected_source'] == 'source-choice'
    record = adapter.run_filament(prepared)
    for _ in range(3):
        assert adapter.lookup_filament('ui-session', 'request', 'h2', 'load', 'source-choice') == record
        assert adapter.status_filament(record) == record
    assert sum(call[0] == 'execute' for call in port.calls) == 1
    assert not adapter.printer.gcode.commands


def test_refused_plan_keeps_choices_without_dispatch(facade):
    adapter, port = facade
    port.allowed = False
    prepared = adapter.prepare_filament('ui-session', 'request', 'h2', 'load')
    assert prepared[2]['choices'][0]['id'] == 'source-choice'
    with pytest.raises(ValueError, match='Choose a source'): adapter.run_filament(prepared)
    assert [call[0] for call in port.calls] == ['plan']


def test_empty_unload_plan_does_not_invent_completion_or_source(facade):
    adapter, port = facade
    port.no_op = True
    prepared = adapter.prepare_filament('ui-session', 'request', 'h2', 'unload')
    assert prepared[2]['no_op'] and prepared[2]['selected_source'] is None
    assert adapter.run_filament(prepared)['state'] == 'running'
    assert [call[0] for call in port.calls] == ['plan', 'execute']


@pytest.mark.parametrize('phase', ['plan', 'before_execute', 'execute', 'lookup', 'status', 'cancel', 'continue'])
def test_filament_owner_replacement_never_falls_back_or_accepts_old_receipt(facade, phase):
    adapter, port = facade
    def replace(): adapter.printer.objects['openace'] = SimpleNamespace(filament_services=port)
    if phase == 'plan':
        port.on_call = replace
        with pytest.raises(ValueError, match='owner changed'): adapter.prepare_filament('ui-session', 'request', 'h2', 'load')
    elif phase == 'before_execute':
        prepared = adapter.prepare_filament('ui-session', 'request', 'h2', 'load')
        replace()
        with pytest.raises(ValueError, match='owner changed'): adapter.run_filament(prepared)
        assert not any(call[0] == 'execute' for call in port.calls)
    elif phase == 'execute':
        prepared = adapter.prepare_filament('ui-session', 'request', 'h2', 'load')
        port.on_call = replace
        with pytest.raises(ValueError, match='owner changed'): adapter.run_filament(prepared)
    else:
        record = start(adapter)
        if phase == 'continue': record = waiting(port)
        port.on_call = replace
        with pytest.raises(ValueError, match='owner changed'):
            if phase == 'lookup': adapter.lookup_filament('ui-session', 'request', 'h2', 'load', 'source-choice')
            elif phase == 'continue': adapter.continue_filament(record, 'continuation')
            else: getattr(adapter, phase + '_filament')(record)
    assert not adapter.printer.gcode.commands


@pytest.mark.parametrize('field,value', [('backend_session','other'),('client_session','other'),('request_id','other'),
    ('operation_id','other'),('head','h1'),('action','unload'),('source','other')])
def test_filament_lookup_requires_all_known_correlation_fields(facade, field, value):
    adapter, port = facade
    record = start(adapter)
    port.record[field] = value
    with pytest.raises(ValueError, match='Uncorrelated'):
        adapter.lookup_filament('ui-session', 'request', 'h2', 'load', 'source-choice', 'backend', 'operation')
    assert sum(call[0] == 'execute' for call in port.calls) == 1


def test_missing_receipt_does_not_repeat_execution(facade):
    adapter, port = facade
    start(adapter)
    port.record = None
    assert adapter.lookup_filament('ui-session', 'request', 'h2', 'load', 'source-choice') is None
    assert sum(call[0] == 'execute' for call in port.calls) == 1


def waiting(port):
    port.record.update(state='waiting', waiting=dict(kind='insert_filament', instruction='Insert filament',
        continuation='check_inserted', context='offer-context', sensor_continuation=False))
    return copy.deepcopy(port.record)


def test_continuation_and_cancel_use_operation_identity_and_readback(facade):
    adapter, port = facade
    record = start(adapter)
    # Stop acceptance is not settlement: preserve the owner's running result.
    assert adapter.cancel_filament(record)['state'] == 'running'
    record = waiting(port)
    result = adapter.continue_filament(record, 'continue-1')
    assert port.calls[-1] == ('continue', 'operation', 'backend', 'check_inserted', 'offer-context', 'continue-1')
    assert result['last_continuation']['request_id'] == 'continue-1'
    assert adapter.status_filament(result)['last_continuation'] == result['last_continuation']
    with pytest.raises(ValueError, match='No Load/Unload continuation'): adapter.continue_filament(result, 'continue-2')
    assert sum(call[0] == 'continue' for call in port.calls) == 1


def test_lost_continuation_reply_is_observed_without_repeating_it(facade):
    adapter, port = facade
    start(adapter)
    record = waiting(port)
    def lost(): raise TimeoutError('Reply lost')
    port.on_call = lost
    with pytest.raises(TimeoutError): adapter.continue_filament(record, 'continue-1')
    port.on_call = lambda: None
    observed = adapter.status_filament(record)
    assert observed['last_continuation']['request_id'] == 'continue-1'
    assert sum(call[0] == 'continue' for call in port.calls) == 1


def test_invalid_complete_result_is_not_success(facade):
    adapter, port = facade
    record = start(adapter)
    port.record['state'] = 'complete'
    with pytest.raises(ValueError, match='settled motion'): adapter.status_filament(record)
    assert sum(call[0] == 'execute' for call in port.calls) == 1


@pytest.mark.parametrize('field', ['request_id', 'continuation', 'context'])
def test_continuation_reply_must_acknowledge_exact_offer_and_request(facade, field):
    adapter, port = facade
    start(adapter)
    record = waiting(port)
    port.on_call = lambda: port.record['last_continuation'].update({field:'different'})
    with pytest.raises(ValueError, match='acknowledgement is unavailable'):
        adapter.continue_filament(record, 'continue-1')
    assert sum(call[0] == 'continue' for call in port.calls) == 1


def test_plan_must_echo_original_request(facade):
    adapter, port = facade
    original = port.plan
    def wrong(request):
        plan = original(request)
        plan['request']['request_id'] = 'different'
        return plan
    port.plan = wrong
    with pytest.raises(ValueError, match='Uncorrelated Load/Unload plan'):
        adapter.prepare_filament('ui-session', 'request', 'h2', 'load')
    assert not any(call[0] == 'execute' for call in port.calls)


def test_missing_facade_keeps_capability_unavailable_without_standalone_dispatch(facade):
    adapter, port = facade
    adapter.printer.objects['openace'] = object()
    assert not adapter.filament_services_available
    with pytest.raises(ValueError, match='unavailable'):
        adapter.prepare_filament('ui-session', 'request', 'h2', 'load')
    assert not adapter.printer.gcode.commands


@pytest.mark.parametrize("requested_source", [None, "source-choice"])
def test_synchronous_pre_admission_refusal_uses_request_source_only(facade, requested_source):
    adapter, port = facade
    original = port.execute
    def refuse(request, context):
        result = original(request, context)
        result.update(state='refused', source=request.source, reason='Reviewed conditions changed')
        port.record = copy.deepcopy(result)
        return result
    port.execute = refuse
    prepared = adapter.prepare_filament('ui-session', 'request', 'h2', 'unload', requested_source)
    result = adapter.run_filament(prepared)
    assert result['state'] == 'refused' and result['source'] == requested_source
    if requested_source is None:
        with pytest.raises(ValueError, match='Uncorrelated'):
            adapter.lookup_filament('ui-session', 'request', 'h2', 'unload', 'source-choice')


@pytest.mark.parametrize('field,value', [
    ('backend_session', 'other'), ('client_session', 'other'), ('request_id', 'other'),
    ('head', 'h1'), ('action', 'unload'), ('source', 'other'), ('state', 'unknown'),
    ('facts', dict(loaded=None, withdrawal='partial', removal_pending=None,
                   motion_settled=None, assist_cleanup='unknown', parser='unknown', empty=None)),
    ('progress', dict(phase='heating', temperature_c=None, target_c=220,
                     ready_min_c=None, ready_max_c=None)),
])
def test_source_free_refusal_cannot_mask_changed_identity_or_work(facade, field, value):
    adapter, port = facade
    original = port.execute
    def refuse(request, context):
        result = original(request, context)
        result.update(state='refused', source=None)
        result[field] = value
        return result
    port.execute = refuse
    with pytest.raises(ValueError, match='Uncorrelated'):
        start(adapter)



def test_capability_check_runs_once_per_openace_host(monkeypatch):
    """WM-75 profile: the check ran a failing package import (openace.interfaces is
    not importable on rebuilt openACE) on every wm_material status call, about
    1.5 ms each on the board."""
    import builtins
    from types import SimpleNamespace
    from wmp_openace_adapter import OpenAceAdapter
    objects = {'openace': object()}
    adapter = OpenAceAdapter(SimpleNamespace(lookup_object=lambda name, default=None: objects.get(name, default)), None)
    imports = []
    real_import = builtins.__import__
    def counting(name, *args, **kwargs):
        if name.startswith('openace.interfaces'):
            imports.append(name)
        return real_import(name, *args, **kwargs)
    monkeypatch.setattr(builtins, '__import__', counting)
    first = adapter.filament_services_available
    for _ in range(5):
        assert adapter.filament_services_available is first
    assert len(imports) <= 1
    objects['openace'] = object()                          # a different host is checked again
    adapter.filament_services_available
    assert len(imports) <= 2
