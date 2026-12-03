"""Screen Load/Unload presses forwarded to openACE without journals or reviews."""
from types import SimpleNamespace
import pytest
from wmp_openace_filament_service import FilamentService


class Adapter:
    """Minimal public filament service: plan, execute, lookup, cancel, continue."""
    def __init__(self):
        self.calls, self.allowed, self.result_state = [], True, 'complete'

    def prepare_filament(self, session, request_id, head, action, source=None):
        self.calls.append(('plan', session, request_id, head, action))
        request = SimpleNamespace(client_session=session, request_id=request_id,
                                  head=head, action=action, source=source)
        return ('binding', request, dict(allowed=self.allowed, reason='' if self.allowed else 'Head 3 is busy',
                                         selected_source='ace0:1', backend_session='backend'))

    def run_filament(self, prepared):
        self.calls.append(('execute', prepared[1].request_id))
        waiting = dict(continuation='insert', context='c1') if self.result_state == 'waiting' else None
        return dict(state=self.result_state, reason='', operation_id='op-1', waiting=waiting)

    def lookup_filament(self, *args):
        self.calls.append(('lookup',))
        return dict(state='complete', reason='', operation_id='op-1')

    def cancel_filament(self, record):
        self.calls.append(('cancel', record['operation_id']))
        return dict(state='interrupted', reason='Stopped', operation_id='op-1')

    def continue_filament(self, record, request_id):
        self.calls.append(('continue', request_id))
        return dict(state='complete', reason='', operation_id='op-1',
                    last_continuation=dict(request_id=request_id, outcome='accepted'))


class Request:
    def __init__(self, **values): self.values, self.response = values, None
    def get_str(self, name, default=None): return self.values.get(name, default)
    def get(self, name, default=None, types=None): return self.values.get(name, default)
    def send(self, value): self.response = value
    def error(self, message): return ValueError(message)


@pytest.fixture
def service():
    queue = []
    printer = SimpleNamespace(
        get_reactor=lambda: SimpleNamespace(register_callback=queue.append),
        lookup_object=lambda name, default=None: SimpleNamespace(get_mutex=lambda: _Mutex()) if name == 'gcode' else default)
    owner = SimpleNamespace(printer=printer, session_id='helper')
    return FilamentService(owner, Adapter()), queue


class _Mutex:
    def __enter__(self): return self
    def __exit__(self, *args): return False


def test_submit_needs_no_review_or_token_and_runs_after_the_reply(service):
    svc, queue = service
    web = Request(head='h2', action='load')
    svc.handle_submit(web)
    assert web.response['state'] == 'running' and queue
    assert ('execute',) not in [call[:1] for call in svc.adapter.calls]
    queue.pop()(1.)
    assert svc.status()['state'] == 'complete'
    assert not svc.unresolved()


def test_old_review_token_and_ids_are_accepted_but_not_checked(service):
    svc, queue = service
    review = Request(session='old-session', id='r1', head='h2', action='load')
    svc.handle_review(review)
    assert len(review.response['token']) == 64
    web = Request(session='other', id='r1', head='h2', action='load', token='stale')
    svc.handle_submit(web)
    queue.pop()(1.)
    assert svc.status()['state'] == 'complete'


def test_stop_before_dispatch_prevents_execute(service):
    svc, queue = service
    svc.handle_submit(Request(head='h2', action='unload'))
    stop = Request(session='anything', id='other', head='h0')
    svc.handle_cancel(stop)
    queue.pop()(1.)
    assert svc.status()['state'] == 'refused'
    assert not any(call[0] == 'execute' for call in svc.adapter.calls)


def test_stop_during_a_waiting_prompt_is_forwarded(service):
    svc, queue = service
    svc.adapter.result_state = 'waiting'
    svc.handle_submit(Request(head='h2', action='load'))
    queue.pop()(1.)
    assert svc.unresolved()
    stop = Request()
    svc.handle_cancel(stop)
    assert ('cancel', 'op-1') in svc.adapter.calls
    assert stop.response['state'] == 'interrupted'


def test_stop_with_nothing_running_is_a_noop(service):
    svc, _ = service
    stop = Request()
    svc.handle_cancel(stop)
    assert stop.response == {'state': 'noop'}


def test_continue_forwards_the_press_to_the_current_prompt(service):
    svc, queue = service
    svc.adapter.result_state = 'waiting'
    svc.handle_submit(Request(head='h2', action='load'))
    queue.pop()(1.)
    svc.handle_continue(Request(continuation_id='press-1'))
    queue.pop()(1.)
    assert ('continue', 'press-1') in svc.adapter.calls
    assert svc.status()['state'] == 'complete'


def test_refused_plan_says_why_in_plain_words(service):
    svc, queue = service
    svc.adapter.allowed = False
    web = Request(head='h2', action='load')
    with pytest.raises(ValueError, match='Head 3 is busy'):
        svc.handle_submit(web)
    assert not queue


def test_nothing_is_saved_or_restored(service, tmp_path):
    svc, queue = service
    svc.handle_submit(Request(head='h2', action='load'))
    restarted = FilamentService(svc.owner, svc.adapter)
    assert restarted.status() == {} and not restarted.unresolved()
    assert not list(tmp_path.iterdir())


def test_refresh_and_recover_never_dispatch(service):
    svc, queue = service
    svc.adapter.result_state = 'waiting'
    svc.handle_submit(Request(head='h2', action='load'))
    queue.pop()(1.)
    calls = len(svc.adapter.calls)
    refresh = Request()
    svc.handle_refresh(refresh)
    assert refresh.response['state'] == 'complete'
    assert not any(call[0] == 'execute' for call in svc.adapter.calls[calls:])
    recover = Request()
    svc.handle_recover(recover)
    assert recover.response['state'] == 'recovered'
