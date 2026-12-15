"""Startup bookkeeping yields with both tiny lines and huge comment chunks."""
import pytest
from types import SimpleNamespace
from wmp_plr_jobs import _ScanCooperator


def test_short_slow_lines_yield_before_a_megabyte():
    clock = [0.]
    pauses = []
    def pause(when):
        pauses.append(when)
        clock[0] = when
    worker = _ScanCooperator(SimpleNamespace(monotonic=lambda: clock[0], pause=pause))
    for _ in range(64):
        clock[0] += .001
        worker.advance(4)
    assert len(pauses) == 8                      # every 8 ms of 1 ms lines (plus the 1 ms pauses)
    assert all(later - earlier <= .010 for earlier, later in zip([0.] + pauses, pauses))


def test_comment_chunks_yield_without_waiting_for_time():
    pauses = []
    worker = _ScanCooperator(SimpleNamespace(monotonic=lambda: 0., pause=pauses.append))
    worker.advance(65536)
    assert pauses == [.001]


def test_fast_lines_do_not_pause_before_the_time_slice():
    clock, pauses = [0.], []
    worker = _ScanCooperator(SimpleNamespace(monotonic=lambda: clock[0], pause=pauses.append))
    for _ in range(100):
        clock[0] += .00001
        worker.advance(32)
    assert pauses == []


@pytest.mark.parametrize('line_seconds', [.00016, .0005, .001])
def test_a_megabyte_file_never_holds_the_reactor_more_than_about_10_ms(line_seconds):
    """WM-75 (2026-12-10): the 1 MB active-sd scan held the reactor ~58 ms per slice,
    longer than the 50 ms trsync window of the multi-MCU X home."""
    clock, gaps, last = [0.], [], [0.]
    def pause(when):
        gaps.append(clock[0] - last[0])
        clock[0] = when + .0005                   # other reactor work runs meanwhile
        last[0] = clock[0]
    worker = _ScanCooperator(SimpleNamespace(monotonic=lambda: clock[0], pause=pause))
    for _ in range(1048576 // 32):
        clock[0] += line_seconds
        worker.advance(32)
    gaps.append(clock[0] - last[0])
    assert max(gaps) <= .010 + 1e-9


def test_progress_is_published_before_reactor_yield_and_scan_logs_once(caplog):
    import logging
    clock, events = [0.], []
    def pause(when):
        assert events[-1] == ('progress', 65536)
        events.append(('pause', when))
        clock[0] = when
    worker = _ScanCooperator(SimpleNamespace(monotonic=lambda: clock[0], pause=pause),
                            progress=lambda done: events.append(('progress', done)),
                            source='active-sd')
    worker.advance(65536)
    with caplog.at_level(logging.INFO):
        worker.finish()
    assert events[-1] == ('progress', 65536)
    records = [record for record in caplog.records if 'WM+ startup file scan:' in record.message]
    assert len(records) == 1
    assert 'source=active-sd bytes=65536' in records[0].message
    assert 'yields=1' in records[0].message
