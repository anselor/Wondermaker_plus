# SPDX-License-Identifier: GPL-3.0-or-later
"""Subscription snapshot ownership and hot-read regression checks."""
import pytest
import wmp_screen_state as module


def state(loaders=None):
    return module.ScreenState('boot', {'attachment': None, 'operation': None,
                                      'loaded': {}, 'owner': 'standalone'}, loaders)


def test_subscription_reads_do_no_work_and_do_not_renew_observation(monkeypatch):
    loads = []
    view = state({'filaments': lambda: loads.append(1) or {'color': 'blue'}})
    view.publish({}, 1)
    first = view.get_status(1)
    def forbidden(*args, **kwargs):
        pytest.fail('Subscription read constructed or serialized a snapshot')
    monkeypatch.setattr(module.json, 'dumps', forbidden)
    monkeypatch.setattr(module.copy, 'deepcopy', forbidden)
    for now in range(2, 100):
        assert view.get_status(now) is first
        assert view.get_status(now)['observed_ms'] == 1000
    assert loads == []


def test_updates_replace_nested_values_without_mutating_klipper_previous_refs():
    view = state()
    source = {'h0': {'state': 'loaded', 'identity': {'color': 'green'}}}
    view.publish({'loaded': source}, 1)
    old = view.get_status(1)
    source['h0']['identity']['color'] = 'blue'
    assert old['loaded']['h0']['identity']['color'] == 'green'
    view.publish({'loaded': source}, 2)
    new = view.get_status(2)
    assert new['loaded']['h0']['identity']['color'] == 'blue'
    assert old['loaded']['h0']['identity']['color'] == 'green'
    assert old['state_revision'] + 1 == new['state_revision']
    view.publish({'operation': None}, 3)
    assert view.get_status(3)['loaded'] is new['loaded']
    assert view.get_status(3)['state_revision'] == new['state_revision']


def test_explicit_clears_and_failed_publications_are_atomic():
    view = state()
    view.publish({'operation': {'id': 'load'}}, 1)
    before = view.get_status(1)
    with pytest.raises(ValueError):
        view.publish({'operation': None, 'unknown': True}, 2)
    assert view.get_status(2) is before
    with pytest.raises(ValueError):
        view.publish({'loaded': {'blob': 'x' * 65536}, 'operation': None}, 2)
    assert view.get_status(2) is before
    view.publish({'operation': None, 'loaded': {}}, 2)
    assert view.get_status(2)['operation'] is None
    view.unavailable()
    failed = view.get_status(100)
    assert not failed['healthy'] and failed['observed_ms'] == 2000
    view.publish({}, 101)
    assert view.get_status(101)['healthy']


def test_metadata_revision_and_loader_race_do_not_renew_live_evidence():
    view = state()
    def changed():
        view.invalidate_metadata('filaments')
        return {'old': True}
    view = state({'filaments': changed})
    view.publish({}, 1)
    old = view.get_status(1)
    with pytest.raises(ValueError, match='during read'):
        view.metadata('boot', 'filaments', 0)
    assert old['metadata_revisions']['filaments'] == 0
    assert view.get_status(10)['metadata_revisions']['filaments'] == 1
    assert view.get_status(10)['observed_ms'] == 1000
    view._loaders['filaments'] = lambda: {'color': 'blue'}
    reply = view.metadata('boot', 'filaments', 1)
    reply['values']['color'] = 'edited client draft'
    assert view.metadata('boot', 'filaments', 1)['values']['color'] == 'blue'


@pytest.mark.parametrize('now', [-1, True, float('inf'), float('nan')])
def test_bad_observation_cannot_publish_a_healthy_heartbeat(now):
    view = state()
    with pytest.raises(ValueError):
        view.publish({}, now)
    assert not view.get_status(1)['healthy']
