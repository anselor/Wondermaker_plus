"""Consumer checks for the optional public atomic mapping port."""
from types import SimpleNamespace

import pytest

from wmp_openace_adapter import OpenAceAdapter


class PublicHost:
    def __init__(self):
        self.status = dict(session_id=8, config_revision=12, default_tool_map={
            '0': dict(head='h0', unit='ace0', slot=0),
            '9': dict(head='h3', unit=None, slot=None)})
        self.tool_maps = SimpleNamespace(apply=self.apply)
        self.calls = []
        self.reply = dict(ok=True, state='committed', reason='', config_revision=13)
        self.fail_after_save = False

    def get_status(self, eventtime):
        return self.status

    def apply(self, revision, changes):
        self.calls.append((revision, changes))
        if self.reply.get('ok'):
            self.status['config_revision'] += 1
            for change in changes:
                tool = str(change['tool'])
                if change.get('remove'):
                    self.status['default_tool_map'].pop(tool, None)
                else:
                    self.status['default_tool_map'][tool] = {
                        key: change.get(key) for key in ('head', 'unit', 'slot')}
        if self.fail_after_save:
            raise TimeoutError('response lost after save')
        return self.reply


def adapter(host):
    printer = SimpleNamespace(
        lookup_object=lambda name, default=None: host if name == 'openace' else default,
        get_reactor=lambda: SimpleNamespace(monotonic=lambda: 0.))
    return OpenAceAdapter(printer, None)


def test_mapping_does_not_require_motion_provider_or_optional_import():
    assert not adapter(None).tool_maps_available
    assert not adapter(SimpleNamespace()).tool_maps_available
    host = PublicHost()
    ace = adapter(host)
    assert ace.tool_maps_available
    assert not ace.ready
    result = ace.apply_tool_map(8, 12, [dict(tool=0, head='h2', unit='ace0', slot=0)])
    assert result == dict(state='committed', reason='', config_revision=13, reply_received=True)
    snapshot = ace.tool_map_snapshot()
    assert snapshot['table']['0']['head'] == 'h2'
    assert snapshot['table']['9'] == dict(head='h3', unit=None, slot=None)
    snapshot['table'].clear()
    assert len(host.status['default_tool_map']) == 2


@pytest.mark.parametrize('session,revision', [(7, 12), (8, 11), (True, 12), (8, False)])
def test_old_context_refuses_before_dispatch(session, revision):
    host = PublicHost()
    with pytest.raises(ValueError):
        adapter(host).apply_tool_map(session, revision, [dict(tool=0, remove=True)])
    assert host.calls == []


def test_invocation_exception_stays_unknown_and_never_resubmits():
    host = PublicHost()
    host.fail_after_save = True
    ace = adapter(host)
    result = ace.apply_tool_map(8, 12, [dict(tool=0, remove=True)])
    assert result['state'] == 'unknown' and result['reply_received'] is True
    assert ace.tool_map_snapshot() == dict(session=8, config_revision=13,
        table={'9': dict(head='h3', unit=None, slot=None)})
    assert len(host.calls) == 1
    with pytest.raises(ValueError):
        ace.apply_tool_map(8, 12, [dict(tool=0, remove=True)])
    assert len(host.calls) == 1


@pytest.mark.parametrize('state', ['refused', 'unknown'])
def test_backend_outcomes_are_retained_without_retry(state):
    host = PublicHost()
    host.reply = dict(ok=False, state=state, reason='storage or route conflict', config_revision=12)
    result = adapter(host).apply_tool_map(8, 12, [dict(tool=0, remove=True)])
    assert result == dict(state=state, reason=host.reply['reason'],
                          config_revision=12, reply_received=True)
    assert len(host.calls) == 1


@pytest.mark.parametrize('reply', [None, {},
    dict(ok=True, state='refused', reason='', config_revision=12),
    dict(ok=True, state='committed', reason='', config_revision=12),
    dict(ok=True, state='committed', reason='', config_revision=True)])
def test_malformed_reply_is_unknown(reply):
    host = PublicHost()
    host.tool_maps.apply = lambda revision, changes: reply
    assert adapter(host).apply_tool_map(8, 12, [dict(tool=0, remove=True)])['state'] == 'unknown'
