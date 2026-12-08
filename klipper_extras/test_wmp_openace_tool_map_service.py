"""Durable mapping receipts; all backend interaction uses the public port."""
import copy
import json
from types import SimpleNamespace

import pytest

import wmp_openace_tool_map_service as module
from test_wmp_extruder_service import Printer
from test_wmp_tool_maps import PublicHost


def service(tmp_path, host=None, session='helper'):
    printer = Printer()
    printer.objects['openace'] = host or PublicHost()
    return module.ToolMapService(SimpleNamespace(printer=printer, session_id=session,
        profile_path=str(tmp_path/'filaments.json')))


def request(svc):
    snapshot = svc.ace.tool_map_snapshot()
    after = copy.deepcopy(snapshot['table'])
    after['0']['head'] = 'h2'
    after['3'] = dict(head='h1', unit='ace0', slot=1)
    return dict(backend_session=snapshot['session'], config_revision=snapshot['config_revision'],
                before=snapshot['table'], after=after)


def eligible_transport_loss(svc):
    # Exercise historical/positively identified transport-loss receipts, not
    # generic exceptions from the current in-process producer invocation.
    apply = svc.ace.apply_tool_map
    def lost(*args):
        result = apply(*args)
        result['reply_received'] = False
        return result
    svc.ace.apply_tool_map = lost


def test_one_atomic_save_and_duplicate_survives_restart(tmp_path):
    host = PublicHost()
    svc = service(tmp_path, host)
    reviewed = request(svc)
    assert svc.submit('helper', 'r1', reviewed)['state'] == 'complete'
    assert host.calls == [(12, [dict(tool=0, head='h2', unit='ace0', slot=0),
                                dict(tool=3, head='h1', unit='ace0', slot=1)])]
    assert host.status['default_tool_map']['9'] == reviewed['before']['9']
    restored = service(tmp_path, host, session='new-helper')
    assert restored.submit('helper', 'r1', reviewed)['state'] == 'complete'
    assert len(host.calls) == 1
    changed = copy.deepcopy(reviewed)
    changed['after']['0']['head'] = 'h3'
    with pytest.raises(ValueError, match='reused'):
        restored.submit('helper', 'r1', changed)
    result = restored.submit('helper', 'r2', reviewed)
    assert result['state'] == 'refused'
    assert 'Tool map changed' in result['reason']
    assert len(host.calls) == 1


def test_refusal_is_correlated_and_persisted(tmp_path):
    host = PublicHost()
    svc = service(tmp_path, host)
    reviewed = request(svc)
    host.status['config_revision'] = 13
    result = svc.submit('helper', 'stale', reviewed)
    assert result['state'] == 'refused'
    assert (result['session'], result['id']) == ('helper', 'stale')
    assert host.calls == []
    assert service(tmp_path, host).status()['tool_map_operation']['state'] == 'refused'


def test_lost_reply_can_be_observed_after_restart_without_resend(tmp_path):
    host = PublicHost()
    host.fail_after_save = True
    svc = service(tmp_path, host)
    eligible_transport_loss(svc)
    reviewed = request(svc)
    assert svc.submit('helper', 'lost', reviewed)['state'] == 'unknown'
    assert svc.status()['tool_map_available']
    restored = service(tmp_path, host, session='new-helper')
    assert restored.refresh('helper', 'lost')['state'] == 'complete'
    assert restored.status()['tool_map_available']
    assert len(host.calls) == 1
    assert service(tmp_path, host).status()['tool_map_operation']['state'] == 'complete'


def test_explicit_storage_unknown_never_uses_live_table_as_success(tmp_path):
    host = PublicHost()
    svc = service(tmp_path, host)
    reviewed = request(svc)
    host.reply = dict(ok=False, state='unknown', reason='storage repair failed', config_revision=13)
    assert svc.submit('helper', 'uncertain', reviewed)['state'] == 'unknown'
    host.status.update(config_revision=13, default_tool_map=reviewed['after'])
    restored = service(tmp_path, host)
    assert restored.refresh('helper', 'uncertain')['state'] == 'unknown'
    assert restored.status()['tool_map_available']
    assert len(host.calls) == 1


def test_new_deliberate_review_after_repair_does_not_rewrite_old_unknown(tmp_path):
    host = PublicHost()
    svc = service(tmp_path, host)
    reviewed = request(svc)
    host.reply = dict(ok=False, state='unknown', reason='storage repair failed', config_revision=12)
    svc.submit('helper', 'old', reviewed)
    # Operator repaired storage and restarted. The current map is reviewed
    # again, including the case where it already looks like the requested map.
    host.status.update(session_id=9, config_revision=13, default_tool_map=reviewed['after'])
    host.reply = dict(ok=True, state='committed', reason='', config_revision=14)
    restored = service(tmp_path, host, session='new-helper')
    current = restored.ace.tool_map_snapshot()
    reaffirm = dict(backend_session=9, config_revision=13,
                    before=current['table'], after=current['table'])
    assert restored.submit('new-helper', 'review', reaffirm)['state'] == 'complete'
    assert restored.records['helper:old']['state'] == 'unknown'
    assert len(host.calls) == 2
    assert host.calls[-1][0] == 13


def test_whole_table_and_revision_required_for_lost_reply_readback(tmp_path):
    host = PublicHost()
    svc = service(tmp_path, host)
    eligible_transport_loss(svc)
    reviewed = request(svc)
    host.fail_after_save = True
    svc.submit('helper', 'lost', reviewed)
    host.status['default_tool_map']['9']['head'] = 'h0'
    assert svc.refresh('helper', 'lost')['state'] == 'unknown'
    host.status['default_tool_map'] = copy.deepcopy(reviewed['after'])
    host.status['config_revision'] = 12
    assert svc.refresh('helper', 'lost')['state'] == 'unknown'
    assert len(host.calls) == 1


def test_write_ahead_failure_never_dispatches(tmp_path, monkeypatch):
    svc = service(tmp_path)
    host = svc.owner.printer.lookup_object('openace')
    def fail(*args):
        raise OSError('disk full')
    monkeypatch.setattr(module, 'write_json', fail)
    reviewed = request(svc)
    assert svc.submit('helper', 'disk', reviewed)['state'] == 'refused'
    assert host.calls == []
    assert svc.status()['tool_map_available']


def test_result_write_failure_restores_conservative_pending_receipt(tmp_path, monkeypatch):
    host = PublicHost()
    svc = service(tmp_path, host)
    reviewed = request(svc)
    write = module.write_json
    calls = []
    def fail_second(*args):
        calls.append(1)
        if len(calls) == 2:
            raise OSError('result not durable')
        write(*args)
    monkeypatch.setattr(module, 'write_json', fail_second)
    assert svc.submit('helper', 'disk', reviewed)['state'] == 'unknown'
    restored = service(tmp_path, host)
    assert restored.refresh('helper', 'disk')['state'] == 'unknown'
    assert restored.submit('helper', 'disk', reviewed)['state'] == 'unknown'
    assert len(host.calls) == 1


def test_malformed_journal_can_be_replaced_by_a_fresh_review(tmp_path):
    (tmp_path/'wmp_tool_maps.json').write_text('{')
    svc = service(tmp_path)
    assert svc.status()['tool_map_available']
    assert svc.submit('helper', 'fresh', request(svc))['state'] == 'complete'
    assert len(svc.owner.printer.lookup_object('openace').calls) == 1
    assert not svc.journal_error


def test_command_decodes_review_and_refresh_is_read_only(tmp_path):
    svc = service(tmp_path)
    reviewed = request(svc)
    replies = []
    args = dict(SESSION='helper', ID='command', REQUEST=json.dumps(reviewed).encode().hex())
    cmd = SimpleNamespace(get=args.__getitem__, respond_info=replies.append, error=ValueError)
    svc.command(cmd)
    svc.refresh_command(cmd)
    assert replies == ['Tool map command: complete'] * 2
    assert len(svc.owner.printer.lookup_object('openace').calls) == 1
    args['REQUEST'] = '0' * 65537
    with pytest.raises(ValueError):
        svc.command(cmd)


def test_only_explicit_removed_route_is_unmapped(tmp_path):
    svc = service(tmp_path)
    reviewed = request(svc)
    reviewed['after'] = {'9': reviewed['before']['9']}
    assert svc.submit('helper', 'remove', reviewed)['state'] == 'complete'
    assert svc.owner.printer.lookup_object('openace').calls == [(12, [dict(tool=0, remove=True)])]


def test_no_openace_does_not_offer_mapping(tmp_path):
    svc = service(tmp_path)
    reviewed = request(svc)
    del svc.owner.printer.objects['openace']
    assert not svc.status()['tool_map_available']
    assert svc.submit('helper', 'missing', reviewed)['state'] == 'refused'


def test_lost_reply_cannot_be_confirmed_by_replacement_backend_session(tmp_path):
    host = PublicHost()
    svc = service(tmp_path, host)
    eligible_transport_loss(svc)
    reviewed = request(svc)
    host.fail_after_save = True
    svc.submit('helper', 'lost', reviewed)
    host.status['session_id'] += 1
    assert host.status['default_tool_map'] == reviewed['after']
    assert svc.refresh('helper', 'lost')['state'] == 'unknown'
    assert len(host.calls) == 1


def test_malformed_reply_never_upgrades_from_matching_ram(tmp_path):
    host = PublicHost()
    svc = service(tmp_path, host)
    reviewed = request(svc)
    host.reply = dict(ok=True, state='unknown', reason='Malformed storage outcome', config_revision=13)
    result = svc.submit('helper', 'bad-reply', reviewed)
    assert result['state'] == 'unknown' and not result['readback_allowed']
    assert host.status['default_tool_map'] == reviewed['after']
    assert svc.refresh('helper', 'bad-reply')['state'] == 'unknown'
    assert len(host.calls) == 1


def test_in_process_mapping_exception_is_not_durable_readback_evidence(tmp_path):
    host = PublicHost(); host.fail_after_save = True
    svc = service(tmp_path, host); reviewed = request(svc)
    result = svc.submit('helper', 'unexpected', reviewed)
    assert result['state'] == 'unknown' and not result['readback_allowed']
    assert host.status['default_tool_map'] == reviewed['after']
    restored = service(tmp_path, host)
    assert restored.refresh('helper', 'unexpected')['state'] == 'unknown'
    assert len(host.calls) == 1


def test_slot_assignments_use_one_revision_bound_write(tmp_path, monkeypatch):
    svc = service(tmp_path)
    reviewed = request(svc)
    del reviewed['after']
    reviewed['slots'] = [dict(head='h2', unit='ace0', slot=0),
                         dict(head=None, unit='ace0', slot=1)]
    calls = []

    def apply(session_id, revision, slots):
        calls.append((session_id, revision, copy.deepcopy(slots)))
        return dict(state='committed', reason='', config_revision=revision + 1,
                    reply_received=True)

    monkeypatch.setattr(svc.ace, 'apply_slot_assignments', apply)
    assert svc.submit('helper', 'slots', reviewed)['state'] == 'complete'
    assert svc.submit('helper', 'slots', reviewed)['state'] == 'complete'
    assert calls == [(reviewed['backend_session'], reviewed['config_revision'],
                      reviewed['slots'])]


def test_coded_refusal_survives_mapping_receipt_readback(tmp_path):
    host = PublicHost()
    svc = service(tmp_path, host)
    reviewed = request(svc)

    def refuse(revision, changes):
        host.calls.append((revision, changes))
        return dict(ok=False, state='refused', reason='Configuration changed',
                    config_revision=revision + 1, code='stale_revision')

    host.tool_maps.apply = refuse
    result = svc.submit('helper', 'coded', reviewed)
    assert result['state'] == 'refused' and result['code'] == 'stale_revision'
    assert service(tmp_path, host).status()['tool_map_operation']['code'] == 'stale_revision'
    assert len(host.calls) == 1


@pytest.mark.parametrize('outcome,changed,attempts', [
    ('stale_revision', False, 2),
    ('stale_revision', True, 1),
    ('busy', False, 1),
    ('unknown', False, 1),
])
def test_slot_save_retries_only_a_known_stale_revision(tmp_path, monkeypatch, outcome, changed, attempts):
    svc = service(tmp_path)
    reviewed = request(svc)
    del reviewed['after']
    reviewed['slots'] = [dict(head='h2', unit='ace0', slot=0)]
    reviewed['physical_before'] = {'ace0:0': 'h0', 'ace0:1': None}
    reviewed['registration'] = {'field': 'usb_serial', 'value': 'ace-serial'}
    current = dict(reviewed['physical_before'])
    if changed:
        current['ace0:1'] = 'h1'
    calls = []

    def apply(session, revision, slots):
        calls.append(revision)
        if len(calls) == 2:
            return dict(state='committed', reason='', config_revision=revision + 1,
                        reply_received=True)
        return dict(state='unknown' if outcome == 'unknown' else 'refused',
                    reason='First attempt failed', config_revision=revision + 1,
                    reply_received=True, code=outcome)

    monkeypatch.setattr(svc.ace, 'apply_slot_assignments', apply)
    monkeypatch.setattr(svc.ace, 'physical_assignment_snapshot',
                        lambda unit, registration: (reviewed['backend_session'], reviewed['config_revision'] + 1, current))
    result = svc.submit('helper', 'slot-race', reviewed)
    assert len(calls) == attempts
    assert (result['state'] == 'complete') == (attempts == 2)
    if attempts == 2:
        assert calls == [reviewed['config_revision'], reviewed['config_revision'] + 1]
    assert svc.submit('helper', 'slot-race', reviewed) == result
    assert len(calls) == attempts


@pytest.mark.parametrize('current_assignments', [
    {'ace0:0': 'h0', 'ace0:1': None},
    {'ace0:0': 'h0', 'ace0:1': 'h2'},
    None,
])
def test_advanced_revision_before_slot_dispatch_rechecks_physical_inventory(
        tmp_path, monkeypatch, current_assignments):
    host = PublicHost()
    svc = service(tmp_path, host)
    reviewed = request(svc)
    del reviewed['after']
    reviewed['slots'] = [dict(head='h2', unit='ace0', slot=0)]
    reviewed['physical_before'] = {'ace0:0': 'h0', 'ace0:1': None}
    reviewed['registration'] = {'field': 'usb_serial', 'value': 'ace-serial'}
    host.status['config_revision'] += 1
    host.status['default_tool_map']['9']['head'] = 'h1'
    compact = None if current_assignments is None else (
        reviewed['backend_session'], host.status['config_revision'], current_assignments)
    monkeypatch.setattr(svc.ace, 'physical_assignment_snapshot', lambda unit, registration: compact)
    calls = []

    def apply(session, revision, slots):
        calls.append((session, revision, slots))
        return dict(state='committed', config_revision=revision + 1, reason='',
                    reply_received=True)

    monkeypatch.setattr(svc.ace, 'apply_slot_assignments', apply)
    result = svc.submit('helper', 'preflight-race', reviewed)
    if current_assignments == reviewed['physical_before']:
        assert result['state'] == 'complete'
        assert calls == [(reviewed['backend_session'], host.status['config_revision'],
                          reviewed['slots'])]
    else:
        assert result['state'] == 'refused' and not calls


def test_retry_snapshot_rejects_replaced_ace_with_unchanged_assignments(tmp_path):
    svc = service(tmp_path)
    registration = {'field': 'usb_serial', 'value': 'original'}
    physical = {'index': 0, 'head': 'h0'}
    status = dict(schema=1, session='42', config_revision=5, editor_revision=8,
                  units=[dict(id='ace0', slots=[physical])])
    editor = dict(session='42', revision=8,
                  units={'ace0': dict(usb_serial='original', replacement=False)})
    svc.ace.printer.objects.update(
        openace_ui=SimpleNamespace(get_status=lambda now: status),
        openace_editor=SimpleNamespace(get_status=lambda now: editor))
    assert svc.ace.physical_assignment_snapshot('ace0', registration) == (42, 5, {'ace0:0': 'h0'})
    editor['units']['ace0']['replacement'] = True
    assert svc.ace.physical_assignment_snapshot('ace0', registration) is None
    editor['units']['ace0'].update(replacement=False, usb_serial='replacement')
    assert svc.ace.physical_assignment_snapshot('ace0', registration) is None


def test_retry_snapshot_ignores_an_int11_unidentified_row(tmp_path):
    svc = service(tmp_path)
    registration = {'field': 'usb_serial', 'value': 'original'}
    status = dict(schema=1, session='42', config_revision=5, editor_revision=8,
                  units=[dict(id='ace0', slots=[{'index': 0, 'head': 'h0'}])])
    # openACE unit-is-its-UID (int-11) editor row: `unidentified`, no `replacement`.
    editor = dict(session='42', revision=8,
                  units={'ace0': dict(usb_serial='original', unidentified=True)})
    svc.ace.printer.objects.update(
        openace_ui=SimpleNamespace(get_status=lambda now: status),
        openace_editor=SimpleNamespace(get_status=lambda now: editor))
    assert svc.ace.physical_assignment_snapshot('ace0', registration) == (42, 5, {'ace0:0': 'h0'})
    editor['units']['ace0']['usb_serial'] = 'other'
    assert svc.ace.physical_assignment_snapshot('ace0', registration) is None


def test_adoption_commits_one_reviewed_unit_and_replays_receipt(tmp_path):
    host = PublicHost()
    calls = []

    def adopt_unit(revision, settings):
        calls.append((revision, settings))
        host.status['config_revision'] = revision + 1
        return dict(ok=True, state='committed', reason='', config_revision=revision + 1,
                    unit='ace1', detail='ACE B adopted; ACE B unavailable: device disconnected')

    host.tool_maps.adopt_unit = adopt_unit
    svc = service(tmp_path, host)
    reviewed = dict(backend_session=svc.ace.tool_map_snapshot()['session'],
                    config_revision=12,
                    adopt=dict(usb_serial='stable-device', name='',
                               slots=[dict(slot=i, head='h1' if i == 0 else None)
                                      for i in range(4)]))
    assert svc.status()['atomic_adoption_available']
    result = svc.submit('helper', 'adopt-r1', reviewed)
    assert result['state'] == 'complete'
    assert (result['unit'], result['config_revision']) == ('ace1', 13)
    assert result['detail'] == 'ACE B adopted; ACE B unavailable: device disconnected'
    assert service(tmp_path, host).submit('helper', 'adopt-r1', reviewed) == result
    assert svc.submit('helper', 'adopt-r2', reviewed)['state'] == 'refused'
    assert calls == [(12, reviewed['adopt'])]


# openACE int-11 ("a unit is its UID", openACE fd83cfd): editor unit rows lose
# `replacement` and gain `unidentified`; candidates gain `uid`; adoption is
# refused during a print ("busy") and for a known UID.
def test_int11_editor_rows_without_replacement_still_bind_slot_assignments(tmp_path):
    svc = service(tmp_path)
    registration = {'field': 'usb_serial', 'value': 'original'}
    status = dict(schema=1, session='42', config_revision=5, editor_revision=8,
                  units=[dict(id='ace0', slots=[{'index': 0, 'head': 'h0'}])])
    editor = dict(session='42', revision=8,
                  units={'ace0': dict(usb_serial='original', usb_path=None, device='8f3b395a47b091083536364b',
                                      unidentified=False, observed_device=None, slots=[])},
                  candidates=[dict(usb_serial='new', uid='1234abcd', claimed_by=None, label='C', slots=4)])
    svc.ace.printer.objects.update(
        openace_ui=SimpleNamespace(get_status=lambda now: status),
        openace_editor=SimpleNamespace(get_status=lambda now: editor))
    assert svc.ace.physical_assignment_snapshot('ace0', registration) == (42, 5, {'ace0:0': 'h0'})
    # A UID-less unit with records is still the registered unit; openACE offers Remove.
    editor['units']['ace0']['unidentified'] = True
    assert svc.ace.physical_assignment_snapshot('ace0', registration) == (42, 5, {'ace0:0': 'h0'})


@pytest.mark.parametrize('reason, code', [
    ('a print is in progress; adopt the unit when it has finished', 'busy'),
    ('that is ACE A; nothing added', 'refused')])
def test_int11_adoption_refusals_pass_through_plainly(tmp_path, reason, code):
    host = PublicHost()
    def adopt_unit(revision, settings):
        return dict(ok=False, state='refused', reason=reason, code=code,
                    config_revision=revision, unit=None, detail=reason)
    host.tool_maps.adopt_unit = adopt_unit
    svc = service(tmp_path, host)
    reviewed = dict(backend_session=svc.ace.tool_map_snapshot()['session'], config_revision=12,
                    adopt=dict(usb_serial='new', name='', slots=[dict(slot=i, head=None) for i in range(4)]))
    result = svc.submit('helper', 'adopt-busy', reviewed)
    assert result['state'] == 'refused' and reason in result.get('reason', '') + result.get('error', '')
