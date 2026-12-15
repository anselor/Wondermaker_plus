# SPDX-License-Identifier: GPL-3.0-or-later
"""_WMP_STATUS_COST [COUNT=20] [PROFILE=1]: time get_status of the status objects that
clients subscribe to, as ms per call and JSON size (WM-75). It only reads
status: no motion and no state change. Objects that are not installed are
skipped; an object whose status fails is named with the error."""
import io
import json
import logging
import time

OBJECTS = ('wm_material', 'wmp_screen', 'wmp_recovery', 'wmp_attention', 'openace', 'openace_ui')


class StatusCost:
    def __init__(self, printer):
        self.printer = printer
        printer.lookup_object('gcode').register_command(
            '_WMP_STATUS_COST', self.cmd_STATUS_COST,
            desc='Time get_status of the WM+ and openACE status objects (read-only)')

    def cmd_STATUS_COST(self, gcmd):
        count = gcmd.get_int('COUNT', 20, minval=1, maxval=1000)
        reactor = self.printer.get_reactor()
        parts = []
        for name in OBJECTS:
            obj = self.printer.lookup_object(name, None)
            if obj is None:
                continue
            try:
                started = time.perf_counter()
                for _ in range(count):
                    status = obj.get_status(reactor.monotonic())
                per_call = (time.perf_counter() - started) * 1000. / count
                size = len(json.dumps(status, default=str))
                parts.append('%s %.2f ms/call, %d bytes' % (name, per_call, size))
            except Exception as error:
                parts.append('%s failed: %s' % (name, error))
        observe = self._time_screen_observe(count)
        if observe:
            parts.append(observe)
        gcmd.respond_info('Status cost (%d calls each): %s' % (count, '; '.join(parts) or 'no status objects'))
        if gcmd.get_int('PROFILE', 0, minval=0, maxval=1):
            self._profile(gcmd, count)

    def _time_screen_observe(self, count):
        """wmp_screen's 0.25 s timer work (observe), timed the way the timer
        runs it: each call in a fresh status publication."""
        screen = self.printer.lookup_object('wmp_screen', None)
        material = self.printer.lookup_object('wm_material', None)
        observe = getattr(screen, 'observe', None)
        if not callable(observe) or material is None:
            return ''
        reactor = self.printer.get_reactor()
        previous = getattr(material, '_status_observation_cache', None)
        try:
            started = time.perf_counter()
            for _ in range(count):
                material._status_observation_cache = {}
                observe(reactor.monotonic())
            return 'wmp_screen observe %.2f ms/call' % ((time.perf_counter() - started) * 1000. / count)
        except Exception as error:
            return 'wmp_screen observe failed: %s' % error
        finally:
            material._status_observation_cache = previous

    def _profile(self, gcmd, count):
        """cProfile wm_material.get_status and the wmp_screen observe tick: top 25
        of each to klippy.log, top 8 on the console."""
        material = self.printer.lookup_object('wm_material', None)
        if material is None:
            return
        reactor = self.printer.get_reactor()
        self._profile_one(gcmd, 'wm_material', count, lambda: material.get_status(reactor.monotonic()))
        screen = self.printer.lookup_object('wmp_screen', None)
        if callable(getattr(screen, 'observe', None)):
            previous = getattr(material, '_status_observation_cache', None)
            def tick():
                material._status_observation_cache = {}
                screen.observe(reactor.monotonic())
            misses = dict(getattr(screen, 'memo_misses', {}))
            try:
                self._profile_one(gcmd, 'wmp_screen observe', count, tick, callers='deepcopy')
            finally:
                material._status_observation_cache = previous
            after = getattr(screen, 'memo_misses', {})
            changed = {name: after[name] - misses.get(name, 0) for name in after if after[name] != misses.get(name, 0)}
            text = ', '.join('%s %d' % item for item in sorted(changed.items())) or 'none'
            logging.info('wmp_screen observe cache misses in %d ticks: %s', count, text)
            gcmd.respond_info('wmp_screen observe cache misses in %d ticks: %s' % (count, text))
        self._time_profiles(gcmd, material, count)

    @staticmethod
    def _profile_one(gcmd, label, count, call, callers=None):
        import cProfile
        import pstats
        profiler = cProfile.Profile()
        profiler.enable()
        try:
            for _ in range(count):
                call()
        finally:
            profiler.disable()
        text = io.StringIO()
        stats = pstats.Stats(profiler, stream=text)
        stats.sort_stats('cumulative').print_stats(25)
        if callers:
            stats.print_callers(callers)
        logging.info('%s profile (%d calls):\n%s', label, count, text.getvalue())
        rows = sorted(stats.stats.items(), key=lambda item: item[1][3], reverse=True)
        lines = ['%s:%d %s %.2f ms/call' % (path.rsplit('/', 1)[-1], line, name, cumulative * 1000. / count)
                 for (path, line, name), (_, _, _, cumulative, _) in rows[:10]
                 if name not in ('<lambda>', 'tick', 'call')]
        gcmd.respond_info('%s profile (%d calls), top functions by cumulative time:\n%s'
                          % (label, count, '\n'.join(lines[:8])))

    @staticmethod
    def _time_profiles(gcmd, material, count):
        """The filament settings read on every status call, timed on its own:
        the store's read (file read, cache check, copies) and a bare file read
        with sha256 for comparison."""
        import hashlib
        parts = []
        read = getattr(material, '_profiles', None)
        if callable(read):
            started = time.perf_counter()
            for _ in range(count):
                read()
            parts.append('_profiles() %.2f ms/call' % ((time.perf_counter() - started) * 1000. / count))
        path = getattr(material, 'profile_path', None)
        if path:
            try:
                started = time.perf_counter()
                for _ in range(count):
                    with open(path, 'rb') as stream:
                        data = stream.read()
                    hashlib.sha256(data).hexdigest()
                parts.append('file read + sha256 %.2f ms/call, %d bytes'
                             % ((time.perf_counter() - started) * 1000. / count, len(data)))
            except OSError as error:
                parts.append('file read failed: %s' % error)
        logging.info('Filament settings: %s', '; '.join(parts))
        gcmd.respond_info('Filament settings: %s' % ('; '.join(parts) or 'not available'))
