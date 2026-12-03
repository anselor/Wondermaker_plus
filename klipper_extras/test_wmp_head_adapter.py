"""WM+ translation against the agreed public head-service DTO contract.

Until the producer publishes these types, local DTO substitutes exercise only
translation. Paired qualification must use the producer's real public types.
"""
from dataclasses import make_dataclass
from types import SimpleNamespace as NS

import pytest

from wmp_openace_adapter import OpenAceAdapter
from test_wmp_head_motion import machine, paused_machine


@pytest.fixture
def adapter(machine, monkeypatch):
    public = pytest.importorskip('openace.interfaces.printer_service')
    fields = {
        'HeadAttachment': [('state', str), ('head', object, None)],
        'HeadChangeCapabilities': [('supported', bool, True), ('idle', bool, True),
                                   ('paused', bool, False), ('version', int, 1)],
        'HeadChangeResult': [('execution_id', str), ('head', str), ('action', str),
                             ('dispatch', str), ('barrier', str), ('parser', str),
                             ('attachment', object), ('reason', str, '')],
    }
    for name, definition in fields.items():
        if not hasattr(public, name):
            monkeypatch.setattr(public, name, make_dataclass(name, definition), raising=False)
    motion, state, commands, objects = machine
    value = OpenAceAdapter(motion.printer, None, head_change=motion.move,
                           head_attachment=motion.attachment)
    return value, state, commands, public


def test_head_provider_has_distinct_idle_capability_and_typed_result(adapter):
    value, state, commands, public = adapter
    caps = value.head_change_capabilities('h2', 'take')
    assert caps.supported and caps.idle and not caps.paused and caps.version == 1
    request = NS(execution_id='physical-1', head='h2', action='take')
    result = value.execute_head_change(request)
    assert isinstance(result, public.HeadChangeResult)
    assert result.dispatch == 'completed' and result.parser == 'restored'
    assert result.attachment == public.HeadAttachment('attached', 'h2')
    assert not hasattr(result, 'settled_mm')
    assert value.head_attachment() == result.attachment


def test_head_provider_native_failure_keeps_typed_and_local_receipts(adapter):
    value, state, commands, public = adapter
    original = RuntimeError('native coupling failed')
    state['fail']['_CHANGE_TOOL T=2'] = original
    with pytest.raises(RuntimeError) as caught:
        value.execute_head_change(NS(execution_id='physical-1', head='h2', action='take'))
    assert caught.value is original
    receipt = original.head_change_result
    assert isinstance(receipt, public.HeadChangeResult)
    assert receipt.execution_id == 'physical-1' and receipt.dispatch == 'submitted'
    assert receipt.barrier == 'settled' and receipt.parser == 'restored'
    assert receipt.attachment == public.HeadAttachment('attached', 'h1')
    assert original.head_motion_result['reason'] == 'native coupling failed'


@pytest.mark.parametrize('head,action', [('h8', 'take'), ('h2', 'load')])
def test_head_provider_rejects_unrelated_capability_without_motion(adapter, head, action):
    value, state, commands, public = adapter
    assert not value.head_change_capabilities(head, action).supported
    with pytest.raises(ValueError, match='unavailable'):
        value.execute_head_change(NS(execution_id='physical-1', head=head, action=action))
    assert commands == []


def test_missing_head_executor_does_not_advertise_or_fall_back(adapter):
    value, state, commands, public = adapter
    value._head_change = None
    assert not value.head_change_capabilities('h2', 'take').supported
    with pytest.raises(ValueError, match='unavailable'):
        value.execute_head_change(NS(execution_id='physical-1', head='h2', action='take'))
    assert commands == []


@pytest.mark.parametrize('observation', [dict(state='unknown', head=None),
                                      dict(state='attached', head='h9'),
                                      dict(state='empty', head='h2')])
def test_attachment_does_not_invent_a_head_or_empty_carriage(adapter, observation):
    value, state, commands, public = adapter
    state['attachment'] = observation
    assert value.head_attachment() == public.HeadAttachment('unknown')
    assert commands == []


@pytest.fixture
def completed():
    return dict(version=1, backend_session=2, client_session='wm-session', request_id='take-1',
                operation_id='service-1', head='h2', action='take', state='complete', reason='',
                attachment=dict(state='attached', head='h2'), dispatch='completed',
                barrier='settled', parser='restored', motion_settled=True, assist_cleanup='confirmed')


@pytest.mark.parametrize('change', ['motion', 'cleanup', 'attachment', 'dispatch', 'barrier', 'parser'])
def test_consumer_does_not_infer_completion_from_attached_head(completed, change):
    changes = dict(motion=('motion_settled', False), cleanup=('assist_cleanup', 'unconfirmed'),
                   attachment=('attachment', dict(state='unknown', head=None)),
                   dispatch=('dispatch', 'submitted'), barrier=('barrier', 'failed'), parser=('parser', 'failed'))
    key, value = changes[change]
    completed[key] = value
    result = OpenAceAdapter._head_result(completed, 'wm-session', 'take-1', 'h2', 'take')
    assert result['state'] == 'unknown'


@pytest.mark.parametrize('noop', [False, True])
def test_consumer_accepts_correlated_physical_or_no_motion_completion(completed, noop):
    if noop: completed.update(dispatch='not_submitted', barrier='not_needed', parser='not_needed')
    result = OpenAceAdapter._head_result(completed, 'wm-session', 'take-1', 'h2', 'take')
    assert result['state'] == 'complete'
    assert 'requested_mm' not in result and 'settled_mm' not in result
    assert 'client_session' not in result  # Backend cannot overwrite helper identity.


@pytest.mark.parametrize('field', ['client_session', 'request_id', 'head', 'action', 'version'])
def test_consumer_rejects_uncorrelated_head_receipt(completed, field):
    completed[field] = 'another'
    with pytest.raises(ValueError, match='Uncorrelated'):
        OpenAceAdapter._head_result(completed, 'wm-session', 'take-1', 'h2', 'take')


def test_consumer_keeps_interrupted_achieved_attachment_as_interrupted(completed):
    completed['state'] = 'interrupted'
    assert OpenAceAdapter._head_result(completed, 'wm-session', 'take-1', 'h2', 'take')['state'] == 'interrupted'
    completed['assist_cleanup'] = 'unconfirmed'
    assert OpenAceAdapter._head_result(completed, 'wm-session', 'take-1', 'h2', 'take')['state'] == 'unknown'


def test_interrupted_target_settlement_does_not_erase_provider_barrier_failure(completed):
    completed.update(state='interrupted', barrier='failed')
    result = OpenAceAdapter._head_result(completed, 'wm-session', 'take-1', 'h2', 'take')
    assert result['state'] == 'interrupted' and result['barrier'] == 'failed'
    completed['parser'] = 'failed'
    assert OpenAceAdapter._head_result(completed, 'wm-session', 'take-1', 'h2', 'take')['state'] == 'unknown'


def test_missing_lookup_is_not_an_uncorrelated_success():
    with pytest.raises(ValueError, match='Uncorrelated'):
        OpenAceAdapter._head_result(dict(version=1, backend_session=2, state='unknown', reason='Not found'),
                                    'wm-session', 'take-1', 'h2', 'take')


def test_paused_provider_capability_and_typed_execution(adapter, paused_machine):
    public = adapter[3]
    motion, state, commands, objects = paused_machine
    value = OpenAceAdapter(motion.printer, None, head_change=motion.move,
                           head_attachment=motion.attachment, head_change_paused=True)
    assert value.head_change_capabilities('h2', 'take').paused
    stream = objects['virtual_sdcard'].current_file
    for action in ('take', 'dock'):
        result = value.execute_head_change(NS(execution_id='paused-' + action, head='h2', action=action))
        assert isinstance(result, public.HeadChangeResult)
        assert result.dispatch == 'completed' and result.parser == 'restored'
    assert objects['virtual_sdcard'].current_file is stream
    assert objects['virtual_sdcard'].file_position == 123
    assert state['paused'] and state['print_state'] == 'paused'
    value._head_change = None
    assert not value.head_change_capabilities('h2', 'take').paused
