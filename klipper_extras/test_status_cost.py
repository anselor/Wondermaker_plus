"""_WMP_STATUS_COST (WM-75): time get_status of the WM+ and openACE status
objects on the board. It only reads status; no motion, no state change."""
from types import SimpleNamespace

import pytest

import wmp_status_cost


def world(objects):
    handlers = {}
    gcode = SimpleNamespace(register_command=lambda name, fn, desc=None: handlers.__setitem__(name, fn))
    clock = [0.]
    def lookup(name, default=None):
        return gcode if name == 'gcode' else objects.get(name, default)
    printer = SimpleNamespace(lookup_object=lookup, get_reactor=lambda: SimpleNamespace(monotonic=lambda: clock[0]))
    wmp_status_cost.StatusCost(printer)
    return handlers['_WMP_STATUS_COST']


def command(**params):
    replies = []
    return SimpleNamespace(get_int=lambda name, default=None, minval=None, maxval=None: int(params.get(name, default)),
                           respond_info=replies.append, replies=replies)


def test_times_each_present_object_and_reports_ms_and_size():
    calls = []
    objects = {'wm_material': SimpleNamespace(get_status=lambda now: calls.append('wm') or {'a': 'x' * 100}),
               'openace': SimpleNamespace(get_status=lambda now: calls.append('ace') or {'b': 1})}
    handler = world(objects)
    gcmd = command(COUNT=5)
    handler(gcmd)
    assert calls.count('wm') == 5 and calls.count('ace') == 5
    text = gcmd.replies[0]
    assert text.startswith('Status cost (5 calls each):')
    assert 'wm_material ' in text and ' ms/call, ' in text and ' bytes' in text and 'openace ' in text
    assert 'wmp_screen' not in text                     # absent objects are skipped


def test_an_object_that_fails_is_named_not_raised():
    objects = {'wm_material': SimpleNamespace(get_status=lambda now: (_ for _ in ()).throw(RuntimeError('boom')))}
    handler = world(objects)
    gcmd = command()
    handler(gcmd)
    assert 'wm_material failed: boom' in gcmd.replies[0]


def test_wm_material_registers_the_command():
    from pathlib import Path
    assert 'wmp_status_cost.StatusCost(self.printer)' in (Path(__file__).resolve().parent / 'wm_material.py').read_text()


def test_profile_logs_the_slowest_functions_of_wm_material(caplog):
    import logging

    def inner():
        return sum(range(2000))

    def status(now):
        inner()
        return {'a': 1}
    objects = {'wm_material': SimpleNamespace(get_status=status),
               'openace': SimpleNamespace(get_status=lambda now: {'b': 1})}
    handler = world(objects)
    gcmd = command(COUNT=3, PROFILE=1)
    with caplog.at_level(logging.INFO):
        handler(gcmd)
    logged = '\n'.join(r.getMessage() for r in caplog.records if 'wm_material profile' in r.getMessage())
    assert 'cumulative' in logged and 'inner' in logged
    assert any(reply.startswith('wm_material profile (3 calls), top functions by cumulative time:')
               for reply in gcmd.replies)


def test_profile_times_the_filament_settings_read_separately(tmp_path):
    path = tmp_path / 'wmp_filaments.json'
    path.write_text('{"h0": {"brand": "Generic", "material": "PLA", "color": "#FFFFFF"}}')
    reads = []
    material = SimpleNamespace(get_status=lambda now: {'a': 1}, profile_path=str(path),
                               _profiles=lambda: reads.append(1) or ({}, 'rev'))
    handler = world({'wm_material': material})
    gcmd = command(COUNT=4, PROFILE=1)
    handler(gcmd)
    assert len(reads) == 4
    text = [reply for reply in gcmd.replies if reply.startswith('Filament settings:')][0]
    assert '_profiles() ' in text and ' ms/call' in text and 'file read + sha256 ' in text and ' bytes' in text


def test_the_wmp_screen_observe_tick_is_timed_like_the_timer_runs_it():
    seen = []
    material = SimpleNamespace(get_status=lambda now: {}, _status_observation_cache=None)
    def observe(now):
        seen.append(material._status_observation_cache)
        return {}
    screen = SimpleNamespace(get_status=lambda now: {}, observe=observe)
    handler = world({'wm_material': material, 'wmp_screen': screen})
    gcmd = command(COUNT=3)
    handler(gcmd)
    assert len(seen) == 3 and all(cache == {} for cache in seen)
    assert len({id(cache) for cache in seen}) == 3          # a fresh publication each call
    assert material._status_observation_cache is None       # restored
    assert 'wmp_screen observe ' in gcmd.replies[0] and ' ms/call' in gcmd.replies[0]


def test_profile_reports_observe_cache_misses_and_deepcopy_callers(caplog):
    import copy
    import logging
    import collections
    material = SimpleNamespace(get_status=lambda now: {}, _status_observation_cache=None)
    screen = SimpleNamespace(get_status=lambda now: {}, memo_misses=collections.Counter())
    def observe(now):
        screen.memo_misses['extruder'] += 1
        copy.deepcopy({'a': [1]})
        return {}
    screen.observe = observe
    handler = world({'wm_material': material, 'wmp_screen': screen})
    gcmd = command(COUNT=2, PROFILE=1)
    with caplog.at_level(logging.INFO):
        handler(gcmd)
    assert 'wmp_screen observe cache misses in 2 ticks: extruder 2' in gcmd.replies
    logged = '\n'.join(r.getMessage() for r in caplog.records)
    assert 'was called by' in logged
