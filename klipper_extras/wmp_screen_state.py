# SPDX-License-Identifier: GPL-3.0-or-later
"""Change-driven screen publication storage.

Feature owners publish changes at observation/mutation boundaries. The Klipper
subscription read only returns the current publication: it never runs feature
readers, constructs plans, serializes data, accesses files or loads metadata.
Published nested values are replaced, never mutated, because Klipper retains
previous field values by reference when constructing subscription deltas.
"""
import copy
import json
import math


class StaleMetadata(ValueError):
    """The caller must read the current session and section revision again."""


class ScreenState:
    RESERVED = frozenset(('protocol', 'session_id', 'state_revision',
                          'observed_ms', 'healthy', 'metadata_revisions'))

    def __init__(self, session, fields, loaders=None, max_field_bytes=65536):
        if not isinstance(session, str) or not session or len(session) > 128:
            raise ValueError('Invalid screen session')
        if (not isinstance(fields, dict) or not fields or len(fields) > 128
                or any(not isinstance(key, str) or not key or key in self.RESERVED
                       for key in fields)):
            raise ValueError('Invalid screen field schema')
        self._limit = max_field_bytes
        self._loaders = dict(loaders or {})
        if any(not isinstance(key, str) or not callable(loader)
               for key, loader in self._loaders.items()):
            raise ValueError('Invalid screen metadata loaders')
        values = {key: self._value(value) for key, value in fields.items()}
        self._fields = frozenset(values)
        self._metadata = {}
        self._observed = -1
        self._state = dict(protocol=1, session_id=session, state_revision=0,
                           observed_ms=-1, healthy=False,
                           metadata_revisions=dict.fromkeys(self._loaders, 0), **values)

    def _value(self, value):
        encoded = json.dumps(value, allow_nan=False, separators=(',', ':'))
        if len(encoded.encode()) > self._limit:
            raise ValueError('Screen field exceeds budget')
        return copy.deepcopy(value)

    @staticmethod
    def _time(now):
        if type(now) not in (int, float) or not math.isfinite(now) or now < 0:
            raise ValueError('Invalid screen observation time')
        return int(now * 1000)

    def publish(self, changes, observed_at):
        """Commit observed feature changes atomically, retaining unchanged values.

        Passing no changes is an explicit successful observation heartbeat, not
        an invitation to read the feature from get_status(). Metadata invalidation
        and metadata reads do not advance this timestamp.
        """
        observed = self._time(observed_at)
        if observed < self._observed:
            raise ValueError('Screen observation moved backwards')
        if not isinstance(changes, dict) or not set(changes) <= self._fields:
            raise ValueError('Unknown screen field')
        updates = {}
        for key, value in changes.items():
            if value != self._state[key]:
                updates[key] = self._value(value)
        if not updates and self._state['healthy'] and observed == self._observed:
            return
        next_state = self._state.copy()
        if updates or not next_state['healthy']:
            next_state['state_revision'] += 1
        next_state.update(updates)
        next_state.update(observed_ms=observed, healthy=True)
        self._state, self._observed = next_state, observed

    def unavailable(self):
        if self._state['healthy']:
            next_state = self._state.copy()
            next_state.update(healthy=False, state_revision=next_state['state_revision'] + 1)
            self._state = next_state

    def get_status(self, eventtime):
        # Read-only publication. Never mutate a value returned by this method.
        return self._state

    def invalidate_metadata(self, section):
        if section not in self._loaders:
            raise ValueError('Unknown screen metadata section')
        revisions = self._state['metadata_revisions'].copy()
        revisions[section] += 1
        next_state = self._state.copy()
        next_state.update(metadata_revisions=revisions,
                          state_revision=next_state['state_revision'] + 1)
        self._state = next_state
        self._metadata.pop(section, None)

    def metadata(self, session, section, revision):
        """Explicit demand read; context is checked again after a loader yields."""
        def current():
            return (session == self._state['session_id'] and section in self._loaders
                    and type(revision) is int
                    and revision == self._state['metadata_revisions'][section])
        if not current():
            raise StaleMetadata('Screen metadata context changed')
        if section not in self._metadata:
            values = self._value(self._loaders[section]())
            if not current():
                raise StaleMetadata('Screen metadata changed during read')
            self._metadata[section] = values
        return dict(session_id=session, section=section, revision=revision,
                    values=copy.deepcopy(self._metadata[section]))
