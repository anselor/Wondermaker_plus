"""WM endpoints consume public print_control without a physical fallback."""
import copy
import importlib.util
import os
from types import SimpleNamespace
import pytest
from wm_material import WMMaterial


class Request:
    def __init__(self, **values): self.values, self.response = values, None
    def get_str(self, name, default=None): return self.values.get(name, default)
    def send(self, value): self.response = value
    def error(self, message): return ValueError(message)


class Port:
    def __init__(self):
        self.context = 'opaque-print-A'
        self.calls, self.receipts = [], {}
        self.lost = False
    def status(self): return dict(active=True, state='printing', context=self.context)
    def cancel(self, **request):
        self.calls.append(request)
        if request['context'] != self.context: raise ValueError('Print changed')
        if request['request_id'] in self.receipts:  # The producer de-duplicates repeats.
            return copy.deepcopy(self.receipts[request['request_id']])
        receipt = dict(request, state='pending', reason='')
        self.receipts[request['request_id']] = receipt
        if self.lost: raise OSError('Lost reply')
        return copy.deepcopy(receipt)
    def lookup(self, request_id): return copy.deepcopy(self.receipts.get(request_id))


def owner(port):
    obj = WMMaterial.__new__(WMMaterial)
    obj.session_id = 'wm-session'
    objects = dict(openace=SimpleNamespace(print_control=port),
                   print_stats=SimpleNamespace(filename='part.gcode'))
    # No G-code object, mutex, SD file handle, or physical cleanup is supplied.
    obj.printer = SimpleNamespace(lookup_object=lambda key, default=None: objects.get(key, default))
    return obj


def review(obj, id='click-1', context='opaque-print-A'):
    r = Request(id=id, session='wm-session', file='part.gcode', context=context)
    obj._handle_print_cancel_review(r)
    return Request(**r.response['request'])


def test_actual_endpoints_lookup_without_resend_after_lost_reply():
    port = Port(); obj = owner(port); r = review(obj)
    assert not port.calls
    port.lost = True
    obj._handle_print_cancel(r)
    assert r.response['state'] == 'pending'
    port.receipts[r.response['request_id']]['state'] = 'complete'
    port.lost = False
    obj._handle_print_cancel(r)  # A repeated press is forwarded; the producer de-duplicates.
    assert r.response['state'] == 'complete' and len(port.calls) == 2
    assert obj._openace_cancel_port().status()['openace_print_cancel']['state'] == 'complete'


@pytest.mark.parametrize('state', ['pending', 'dispatching', 'complete', 'held', 'failed', 'superseded', 'no_op'])
def test_preserves_owner_outcomes(state):
    port = Port(); obj = owner(port); r = review(obj); obj._handle_print_cancel(r)
    port.receipts[r.response['request_id']].update(state=state, reason='Owner explanation')
    record = obj._openace_cancel_port().status()['openace_print_cancel']
    assert record['state'] == state and record['message'] == 'Owner explanation'
    assert record['owner_result']['state'] == state
    assert len(port.calls) == 1


def test_cancel_uses_the_print_active_now():
    port = Port(); obj = owner(port); r = review(obj)
    port.context = 'opaque-print-B'
    obj._handle_print_cancel(r)
    assert r.response['state'] == 'pending'
    assert port.calls == [dict(request_id=r.response['request_id'], context='opaque-print-B')]


def test_cancel_needs_no_review_or_matching_identity():
    port = Port(); obj = owner(port)
    r = Request(id='click-9', session='old-session', file='other.gcode', token='stale', context='other')
    obj._handle_print_cancel(r)
    assert r.response['state'] == 'pending'
    assert port.calls[0]['context'] == 'opaque-print-A'
    bare = Request()
    obj._handle_print_cancel(bare)
    assert bare.response['state'] == 'pending'


def test_actual_producer_cancel_pairing(tmp_path):
    path = os.environ.get('OPENACE_CANCEL_FACTORY')
    if not path: pytest.skip('Optional actual-producer factory not supplied')
    spec = importlib.util.spec_from_file_location('public_cancel_pairing', path)
    module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module)
    case = module.boot(tmp_path)
    try:
        obj = owner(case.host.print_control)
        context = obj._openace_cancel_port().status()['openace_print_control']['context']
        r = review(obj, context=context); obj._handle_print_cancel(r)
        assert r.response['state'] == 'pending'
        case.wait(lambda: obj._openace_cancel_port().status()['openace_print_cancel']['state'] == 'complete')
        obj._handle_print_cancel(r)
        assert r.response['state'] == 'complete'
    finally: case.close()
