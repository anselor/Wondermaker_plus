# SPDX-License-Identifier: GPL-3.0-or-later
"""WM-owned feature observations feeding a cached change-only screen object.

The observer runs on the reactor, independently of screen requests. Subscription
reads never call this observer. Storage/configuration and action reviews remain
explicit demand reads. Physical sensors without an event API are sampled here;
unchanged observations retain their previously published nested values.
"""
import collections
import copy
import logging
import math
import os
import stat
try:
    from .wmp_screen_state import ScreenState, StaleMetadata
    from .wmp_screen_files import ScreenFiles
    from . import wmp_attention
    from . import wmp_preload
    from . import wmp_unload_hold
except ImportError:
    from wmp_screen_state import ScreenState, StaleMetadata
    from wmp_screen_files import ScreenFiles
    import wmp_attention
    import wmp_preload
    import wmp_unload_hold

# JSON operation records already owned by WM+. No parallel operation authority.
RECORDS = {
    'filament_operation': 'filament_operation', 'toolhead_operation': 'toolhead_operation',
    'print_submission': 'print_submission', 'print_cancel': '_print_cancel',
    'print_cancel_resolution': '_print_cancel_resolution', 'recovery_resolution': '_recovery_resolution',
    'recovery_retirement': '_recovery_retirement_result', 'recovery_submission': '_recovery_submission',
    'recovery_temperatures': '_recovery_temperatures', 'resume_progress': '_resume_progress',
    'nozzle_save': 'nozzle_save',
}
MAINTENANCE = ('bed_clearance', 'bed_clearance_protocol', 'bed_raise_available', 'bed_mesh_discard_available', 'bed_temperature_max', 'platform_stall_recovery_pending', 'z_reference_valid', 'homing', 'calibration_failed', 'calibration_active',
               'calibration_active_reason', 'probe_editor', 'calibration_session',
               'calibration_checkpoint', 'calibration_save_result', 'calibration_attempt_protocol',
               'calibration_cancel_protocol', 'homing_operation_protocol',
               'homing_raw_protocol', 'calibration_checkpoint_protocol',
               'calibration_attempt', 'nozzle_scrub', 'xy_probe_height', 'calibration_progress', 'nozzle_touch', 'identification',
               'bed_level')


def schema():
    values = dict.fromkeys(RECORDS, {})
    values.update(owner='unknown', available=False, command_generation=0,
                  filament_request_sequence=0, toolhead_request_sequence=0, print_request_sequence=0,
                  afc_metadata={}, attachment={}, filament_presence={}, filament_loaded={},
                  filament_service={}, filament_service_hold=False, filament_service_error='',
                  extruder_service={}, extruder_service_ready=False, extruder_service_reverse=False,
                  extruder_service_reverse_heads={}, extruder_service_reverse_reason='',
                  toolhead_service_available=False, toolhead_paused_available=False,
                  tool_map_available=False, slot_assignment_available=False, atomic_adoption_available=False, tool_map_operation={},
                  dryers={}, dryer_operations={},
                  openace_print_control={}, openace_print_cancel={}, recovery_attempt={},
                  recovery_restore_error='', saved_print_offer={}, print_preparation={}, completed_print={}, paused_filament={},
                  paused_toolhead_actions={}, toolchange_pause={}, filament_position={},
                  physical_mapping=[], case_light={}, door_1=None, door_2=None,
                  attention={'active': False, 'owners': [], 'waits': [], 'shake': False, 'shake_strength': 'normal'},
                  preload=wmp_preload.status_of(None),
                  unload_hold=wmp_unload_hold.idle_status(),
                  nozzle_edit_ready=False, nozzle_edit_reason='')
    values.update(('maintenance__'+key, None) for key in MAINTENANCE)
    return values


class MaterialScreen:
    PERIOD = .25
    # WM-75: at idle the observe tick runs every 0.5 s; anything happening
    # (an operation, a print, preload, an alert, calibration, an open door, a
    # sensor edge or a command in the last ACTIVE_S) keeps it at PERIOD.
    IDLE_PERIOD = .5
    ACTIVE_S = 2.

    def __init__(self, material):
        self.material, self.printer = material, material.printer
        self.reactor = self.printer.get_reactor()
        self._memo, self._files, self._timer = {}, None, None
        self.memo_misses = collections.Counter()
        self._active_until = 0.
        self._activity_signature = None
        self._fast = True
        self._running = False
        self._last_files = -1.
        self._empty_settle = None
        self._meta_epoch = 0
        self._last_error = None
        self._completed_file = None
        self._finished_submission = None
        self._job_submission = None
        self._job_running = False
        self.state = ScreenState(material.session_id, schema(), {'core': self._core,
            'filament': lambda: material._material_status().screen_details()})

    def install(self):
        self.printer.add_object('wmp_screen', self)
        self.printer.lookup_object('webhooks').register_endpoint('wmp/screen/metadata', self.handle_metadata)
        self.printer.register_event_handler('virtual_sdcard:reset_file', self._sd_reset_file)
        self.printer.register_event_handler('klippy:ready', self.ready)
        for event in ('klippy:shutdown', 'klippy:disconnect'):
            self.printer.register_event_handler(event, self.stop)

    def get_status(self, eventtime):
        return self.state.get_status(eventtime)

    def ready(self):
        if self._running:
            return
        self._running = True
        m = self.material
        paths = {m.ini_path: ('core',), m.profile_path: ('core',)}
        history = os.path.join(os.path.dirname(m.profile_path), 'wmp_hotend_materials.json')
        paths[history] = ('filament',)
        config = self.printer.get_start_args().get('config_file')
        if config:
            paths[config] = ('core',)
        self._files = ScreenFiles(self.reactor, paths, self.invalidate_metadata)
        self._timer = self.reactor.register_timer(self._tick, self.reactor.monotonic())

    def stop(self, *args):
        self._reset_completed_file()
        self._running = False
        self.state.unavailable()
        if self._timer is not None:
            self.reactor.unregister_timer(self._timer)
            self._timer = None
        if self._files is not None:
            self._files.close()
            self._files = None

    def invalidate_metadata(self, section='core'):
        self.state.invalidate_metadata(section)
        if section == 'filament':
            return
        self.state.invalidate_metadata('filament')
        self._meta_epoch += 1
        # Supported writes already update this snapshot. An external edit must
        # retire it as well, including same-size/timestamp-preserving writes.
        settings = self.material._material_settings()
        settings._status_profiles_snapshot = None
        self.material._mtime = None
        self.material._refresh()

    def _core(self):
        # Explicit demand only. Preserve the complete existing configuration and
        # capability contract while the live stream overrides operational fields.
        now = self.reactor.monotonic()
        snapshot = self.material.get_status(now)
        return {key: value for key, value in snapshot.items()
                if key not in self.state._fields and key not in ('ini_path', 'filament_catalogue',
                                                               'filament_procedures', 'filament_procedure_errors')}

    def handle_metadata(self, request):
        session = request.get_str('session_id')
        section = request.get_str('section')
        revision = request.get_int('revision')
        try:
            data = self.state.metadata(session, section, revision)
        except StaleMetadata as exc:
            raise request.error(str(exc)) from exc
        request.send(data)

    def _object(self, name, now):
        obj = self.printer.lookup_object(name, None)
        return obj.get_status(now) if obj is not None else {}

    def _cached(self, name, key, read):
        previous = self._memo.get(name)
        if previous is not None and previous[0] == key:
            return previous[1]
        # Copy input before a reader which may update its own observation state.
        self.memo_misses[name] += 1
        frozen = copy.deepcopy(key)
        value = read()
        self._memo[name] = (frozen, value)
        return value

    def _presence(self, now, owner):
        m = self.material
        raw = m._sensor_filament_status(now, include_identity=False)
        if owner != 'standalone':
            return raw, raw  # ACE owns loaded identity; WM owns sensor evidence.
        flags = m._filament_state()._load_filament_flags()
        # Preserve the existing .25 second confirmed-empty bookkeeping without
        # doing persistence or migration from a subscription get_status call.
        # Filament WM+ did not load reads as loaded only at idle, so idle state
        # is part of the key; a print that ends must recompute the dots.
        idle = (m._idle_for_filament_settings(now)
                and not any(getattr(m, name, {}).get("state") in ("pending", "running", "unknown")
                            for name in ("filament_operation", "toolhead_operation")))
        key = (raw, flags, self._meta_epoch, idle)
        old = self._memo.get('loaded')
        if old is None or old[0] != key:
            self._empty_settle = now + .25 if any(row['state'] == 'empty' for row in raw.values()) else None
        settle = self._empty_settle is not None and now >= self._empty_settle
        if settle:
            self._memo.pop('loaded', None)
            self._empty_settle = None
        loaded = self._cached('loaded', key, lambda: m._loaded_filament_status(now))
        return raw, loaded

    def _reset_completed_file(self, *args):
        self._completed_file = None

    def _sd_reset_file(self, *args):
        current = self._completed_file
        if current is not None and current[3] is not None:
            # The job's submission is kept apart and re-attached when the
            # job is observed again (_dispatched_submission).
            logging.info('WM+ stream binding of screen submission %s dropped by reset_file', current[3])
        self._reset_completed_file()

    def bind_completed_file(self, filename, stream, submission_id=None):
        self._reset_completed_file()
        if not filename or stream is None:
            return
        try:
            info = os.fstat(stream.fileno())
        except (AttributeError, OSError, ValueError):
            return
        if stat.S_ISREG(info.st_mode) and info.st_size > 0:
            sec, nsec = divmod(info.st_mtime_ns, 10**9)
            self._completed_file = (stream, filename,
                                    [info.st_dev, info.st_ino, info.st_size, sec, nsec],
                                    submission_id)
            if submission_id is not None and submission_id != self._job_submission:
                self._job_submission = submission_id
                self._job_running = False
                self._publish_job(submission_id, 'printing')

    def _publish_job(self, submission_id, job):
        """Record on print_submission what became of its SD job.

        "printing" once the job is observed, then "complete", "cancelled",
        "error" or "ended". The screen reads any of these as a confirmed
        start; state stays "submitted" for older readers.
        """
        record = getattr(getattr(self, 'material', None), 'print_submission', None)
        if isinstance(record, dict) and record.get('id') == submission_id:
            record['job'] = job

    def _end_job(self, state):
        if self._job_submission is None:
            return
        outcome = state if state in ('complete', 'cancelled', 'error') else 'ended'
        logging.info('WM+ screen submission %s job %s', self._job_submission, outcome)
        self._publish_job(self._job_submission, outcome)
        self._finished_submission = self._job_submission
        self._job_submission = None
        self._job_running = False

    def _dispatched_submission(self, filename):
        """The screen submission whose SD start this stream may be.

        An openACE (or deferred) start can open the SD stream after
        WMP_START_PRINT returns, so the explicit bind there misses it. A
        submission is adopted once: after its job completes or ends it is
        never attached to a later stream of the same file.
        """
        material = getattr(self, 'material', None)
        record = getattr(material, 'print_submission', None)
        if (isinstance(record, dict) and record.get('state') == 'submitted'
                and record.get('file') == filename
                and record.get('session') == getattr(material, 'session_id', None)
                and isinstance(record.get('id'), str) and record['id'] != self._finished_submission):
            return record['id']
        return None

    def _adopt_submission(self, filename, seen):
        current = self._completed_file
        if current is None or current[1] != filename or current[3] is not None:
            return
        adopted = self._dispatched_submission(filename)
        record = getattr(getattr(self, 'material', None), 'print_submission', None)
        if adopted is None:
            if seen == 'complete' and getattr(self, '_unadopted_logged', None) is not current[0]:
                self._unadopted_logged = current[0]
                record = record if isinstance(record, dict) else {}
                logging.info('WM+ completion of %s has no screen submission: id=%s state=%s file=%s '
                             'session_matches=%s finished=%s', filename, record.get('id'),
                             record.get('state'), record.get('file'),
                             record.get('session') == getattr(self.material, 'session_id', None),
                             self._finished_submission)
            return
        self._completed_file = current[:3] + (adopted,)
        self._job_submission = adopted
        self._job_running = seen == 'printing'
        self._publish_job(adopted, 'printing')
        logging.info('WM+ adopted screen submission %s for %s (%s)', adopted, filename, seen)

    def _observe_completion(self, stats, stream):
        state, filename = stats.get('state'), stats.get('filename')
        if state in ('printing', 'paused') and filename:
            current = self._completed_file
            if stream is not None and (current is None or current[0] is not stream):
                # A reopened stream of the same unfinished job keeps its submission.
                kept = (current[3] if current is not None and current[1] == filename
                        and current[3] != self._finished_submission else None)
                adopted = None if kept else self._dispatched_submission(filename)
                self.bind_completed_file(filename, stream, kept or adopted)
                if adopted is not None:
                    logging.info('WM+ adopted screen submission %s for %s (stream)', adopted, filename)
            # The job may be observed printing while WMP_START_PRINT is still
            # "pending" (file scan, openACE start); adopt once it is submitted.
            self._adopt_submission(filename, 'printing')
            current = self._completed_file
            if current is not None and current[3] is not None and current[3] == self._job_submission:
                self._job_running = True
        elif state == 'complete' and filename:
            summary = {'filename': filename}
            self._adopt_submission(filename, 'complete')
            current = self._completed_file
            if current is not None and current[1] == filename:
                summary['file_revision'] = current[2]
                if current[3] is not None:
                    summary['submission_id'] = current[3]
                    self._finished_submission = current[3]
            self._end_job('complete')
            for field in ('print_duration', 'filament_used'):
                value = stats.get(field)
                if type(value) in (int, float) and math.isfinite(value) and value >= 0:
                    summary[field] = value
            return summary
        else:
            # print_stats.set_current_file() resets the state to standby with
            # the new filename, and an openACE start resumes the SD job later.
            # A submission bound at dispatch is not ended by that standby:
            # only a job observed printing ends on standby.
            current = self._completed_file
            if (state == 'standby' and self._job_submission is not None and not self._job_running
                    and current is not None and current[3] == self._job_submission):
                return {}
            # virtual_sdcard:reset_file (a cancel) may already have dropped
            # the stream binding; the job's submission is tracked apart.
            current = self._completed_file
            if current is not None and current[3] is not None:
                self._finished_submission = current[3]
            if state in ('standby', 'cancelled', 'error'):
                self._end_job(state)
            self._reset_completed_file()
        return {}

    def observe(self, now):
        m = self.material
        m._drain_async_completions(now)
        ace = self.printer.lookup_object('openace', None)
        owner = 'openace' if ace is not None else 'AFC' if self.printer.lookup_object('AFC', None) is not None else 'standalone'
        changes = {key: getattr(m, attribute, {}) for key, attribute in RECORDS.items()}
        changes.update(owner=owner, available=getattr(m, '_mtime', None) is not None,
                       command_generation=getattr(m, '_command_generation', 0),
                       afc_metadata=dict(owner=owner, error=getattr(m, '_afc_error', '')),
                       recovery_restore_error=getattr(m, '_recovery_restore_error', ''),
                       toolhead_service_available=False, toolhead_paused_available=False,
                       dryers={}, dryer_operations={}, openace_print_control={}, openace_print_cancel={})
        for key in ('filament_request_sequence', 'toolhead_request_sequence', 'print_request_sequence'):
            changes[key] = getattr(m, '_'+key, 0)
        changes['attachment'] = m._attachment(now)
        raw, loaded = self._presence(now, owner)
        changes.update(filament_presence=raw, filament_loaded=loaded,
                       filament_position=m._filament_position_status(now),
                       recovery_attempt=m._recovery_attempt_status(),
                       print_preparation=m._print_preparation().get_status(now))
        service = getattr(m, '_filament_service', None)
        coordinated = (owner == 'openace' and service is not None
                       and service.adapter.filament_services_available)
        changes.update(filament_service=service.screen_record() if coordinated else {},
                       filament_service_hold=m._filament_service_unresolved() if coordinated else False,
                       filament_service_error=service.journal_error if coordinated else '')
        stats = self._object('print_stats', now)
        if owner in ('standalone', 'openace') and stats.get('state') in ('standby', 'complete', 'cancelled', 'error'):
            storage = getattr(m, '_recovery_storage', None)
            changes['saved_print_offer'] = storage().saved_print_offer() if storage is not None else {}
        else:
            changes['saved_print_offer'] = {}
        sd = self.printer.lookup_object('virtual_sdcard', None)
        stream = getattr(sd, 'current_file', None)
        changes['completed_print'] = self._observe_completion(stats, stream)
        pause = self._object('pause_resume', now)
        th = self._object('toolhead', now)
        heater_status = {name: self._object(name, now) for name in ('extruder', 'extruder1', 'extruder2', 'extruder3')}
        heaters = {name: {key: value.get(key) for key in ('target', 'can_extrude')} for name, value in heater_status.items()}
        ace_live = self._object('openace_live', now) if owner == 'openace' else {}
        ace_material = self._object('openace_material_state', now) if owner == 'openace' else {}
        ace_ui = self._object('openace_ui', now) if owner == 'openace' else {}
        ace_ui_idle = (ace_ui.get('schema'), ace_ui.get('session'), ace_ui.get('config_revision'),
                       'busy' in ace_ui, ace_ui.get('busy'), ace_ui.get('job'))
        ace_context = (ace_live.get('session_id'), ace_live.get('config_revision'),
                       ace_live.get('operation'), ace_material.get('loaded'), ace_material.get('job'),
                       ace_live.get('fault_sequence'), ace_live.get('connected'),
                       ace_material.get('blocked_tools'), ace_material.get('manual_flow'),
                       ace_material.get('active_tool_map'))
        saved = self._object('save_variables', now).get('variables', {})
        maintenance = self._maintenance(now, th, saved.get('probe_position'))
        changes.update(maintenance)
        # Only paused/stopped admission uses a byte offset. Active printing
        # would otherwise invalidate every cached service review as it advances.
        streaming = stats.get('state') == 'printing' and pause.get('is_paused') is False
        stream_state = (None if streaming else getattr(sd, 'file_position', None),
                        sd.is_active() if sd else None, sd.is_cmd_from_sd() if sd else None,
                        id(stream), getattr(stream, 'closed', None))
        mapping = [saved.get('box_modify_t%d' % i) for i in range(4)]
        configuration = (owner, ace_context[:2],
                         [getattr(self.printer.lookup_object(name, None), 'nozzle_diameter', None) for name in heater_status],
                         self.material._material_settings()._nozzle_runtime.pending,
                         self.material._material_settings()._nozzle_runtime.errors,
                         mapping)
        previous_config = self._memo.get('configuration')
        if previous_config != configuration:
            if previous_config is not None:
                self.invalidate_metadata('core')
            self._memo['configuration'] = copy.deepcopy(configuration)
        context = (owner, changes['command_generation'], changes['attachment'], raw,
                   stats.get('state'), pause.get('is_paused'), th.get('extruder'), th.get('homed_axes'),
                   heaters, changes['filament_service'], changes['filament_service_hold'], self._meta_epoch, ace_context,
                   tuple(changes[key] for key in RECORDS), stream_state,
                   maintenance.get('maintenance__calibration_active'), maintenance.get('maintenance__homing'))
        extruder = getattr(m, '_extruder_service', None)
        if extruder:
            key = (context, extruder.result, extruder.journal_error, extruder.ace.ready,
                   getattr(ace, 'operation', None), getattr(ace, 'job_active', None))
            changes.update({k: v for k, v in self._cached('extruder', key, extruder.status).items() if k in self.state._fields})
            changes.update(toolhead_service_available=extruder.ace.head_services_available,
                           toolhead_paused_available=extruder.ace.head_paused_available)
        if owner == 'openace' and m._toolheads()._openace_local_mode():
            try:
                m._toolheads()._check_openace_local_idle(now)
            except (ValueError, AttributeError, KeyError, TypeError):
                pass
            else:
                changes['toolhead_service_available'] = True
        def nozzle_admission():
            bridge = dict(session_id=ace_material.get('legacy_session_id'),
                          config_revision=ace_live.get('config_revision'),
                          job=ace_material.get('job'), operation=ace_live.get('operation'))
            cache = {'status': bridge} if not ace_ui and type(bridge.get('session_id')) is int else {}
            problem = m._material_settings()._nozzle_edit_problem(now, ace_status_cache=cache)
            return dict(nozzle_edit_ready=not problem, nozzle_edit_reason=problem)
        identification = maintenance.get('maintenance__identification') or {}
        nozzle_context = (context, ace_ui_idle, identification.get('state'), m._recovery_attempt_active(),
                         m._print_cancel_active(), getattr(extruder, 'result', None),
                         getattr(extruder, 'journal_error', ''))
        changes.update(self._cached('nozzle_admission', nozzle_context, nozzle_admission))
        tool_map = getattr(m, '_tool_map_service', None)
        if tool_map:
            changes.update({k: v for k, v in tool_map.status().items() if k in self.state._fields})
        dryer = getattr(m, '_dryer_service', None)
        if dryer and owner == 'openace':
            changes.update(dryer.screen_status(now, ace_live.get('session_id')))
        if owner == 'openace':
            changes.update(m._openace_cancel_port().status())
        origin = getattr(m, '_pause_origin', None) or {}
        repair = getattr(m, '_toolchange_pause', None) or {}
        dock_preflight = None
        if repair.get('fault_reason') == 'dock_sensor':
            dock_preflight = (id(repair), repair.get('dock_rehome_request'), repair.get('dock_rehome_required'),
                              repair.get('dock_rehome_complete'), repair.get('dock_rehome_result'),
                              maintenance.get('maintenance__z_reference_valid'),
                              getattr(self.printer, 'quick_stop_flag', False),
                              m._print_cancel_active(), m._recovery_attempt_active(), mapping)
        pause_key = (context, {k: origin.get(k) for k in ('id', 'head', 'serviced', 'ready', 'filament_required',
                     'filament_change', 'declared_filament', 'declaration_note')},
                     id(getattr(self.printer.lookup_object('virtual_sdcard', None), 'current_file', None)),
                     repair.get('state'), dock_preflight)
        changes.update(self._cached('paused', pause_key, lambda: dict(
            paused_filament=m._paused_filament_status(now),
            paused_toolhead_actions=m._ordinary_paused_toolhead_status(now),
            toolchange_pause=m._toolchange_pause_status())))
        geometry = tuple(saved.get(key) for key in ('probe_tool', 'current_extruder', 'fail_flag', 'is_nozzle_setting'))
        geometry += tuple(saved.get('t%d_%s' % (head, field)) for head in range(4)
                          for field in ('offset', 'position'))
        review = (context, geometry, th.get('axis_minimum'), th.get('axis_maximum'),
                  stats.get('filename'), changes['filament_loaded'], changes['filament_position'],
                  changes['recovery_attempt'], changes['recovery_restore_error'],
                  id(getattr(m._material_settings(), '_recipe_usage_observation', None)),
                  tuple(self.printer.lookup_object(name, None) is not None for name in
                        ('gcode_macro WIPE_NOZZLE', 'gcode_macro _TIP_SHAPE_MOVES')),
                  changes['paused_filament'], maintenance.get('maintenance__identification'),
                  ace_live.get('tag_revision'), ace_live.get('slot_presence'),
                  ace_material.get('filament_repair'), ace_live.get('recovery_pending'),
                  getattr(m, 'load_feed_mm', 80.), getattr(m, 'load_purge_mm', 50.),
                  getattr(m, 'cross_material_purge_mm', None))
        previous = self._memo.get('filament_review')
        if previous != review:
            self._memo['filament_review'] = copy.deepcopy(review)
            if previous is not None:
                self.state.invalidate_metadata('filament')
        changes['physical_mapping'] = [saved.get('box_modify_t%d' % i) for i in range(4)]
        light = self.printer.lookup_object('wmp_case_light', None)
        changes['case_light'] = dict(enabled=light.enabled, policy_version=2,
            attention_enabled=bool(getattr(light, 'attention_enabled', False) and getattr(light, 'attention_usable', False))
        ) if light is not None else {}
        changes['attention'] = wmp_attention.status_of(self.printer)
        changes['preload'] = wmp_preload.status_of(m)
        changes['unload_hold'] = wmp_unload_hold.status_of(m)
        for index in (1, 2):
            changes['door_%d' % index] = self._object('gcode_button Door_button%d' % index, now).get('state')
        self._fast = self._activity(now, changes, stats, pause)
        return changes

    def _activity(self, now, changes, stats, pause):
        """Whether the next tick comes after PERIOD (True) or IDLE_PERIOD."""
        signature = (changes.get('command_generation'), changes.get('filament_request_sequence'),
                     changes.get('toolhead_request_sequence'), changes.get('print_request_sequence'),
                     tuple(sorted((key, row.get('state')) for key, row in (changes.get('filament_presence') or {}).items())))
        if signature != self._activity_signature:
            self._active_until = now + self.ACTIVE_S     # also right after start-up
            self._activity_signature = signature
        operations = (changes.get('filament_operation') or {}, changes.get('toolhead_operation') or {})
        preload = changes.get('preload') or {}
        return (now < self._active_until
                or any(op.get('state') in ('pending', 'running') for op in operations)
                or stats.get('state') in ('printing', 'paused') or pause.get('is_paused') is True
                or preload.get('holding') or (preload.get('load') or {}).get('state') == 'running'
                or (changes.get('attention') or {}).get('active') is True
                or bool(changes.get('maintenance__calibration_active')) or bool(changes.get('maintenance__homing'))
                or 'RELEASED' in (changes.get('door_1'), changes.get('door_2')))

    def _maintenance(self, now, toolhead, probe_position=None):
        recovery = self.printer.lookup_object('wmp_recovery', None)
        if recovery is None:
            return {}
        cal = getattr(recovery, 'calibration', None)
        if cal is None:
            # Compatibility harness/older backend without extracted features.
            return {'maintenance__'+key: value for key, value in recovery.get_status(now).items() if key in MAINTENANCE}
        def fields(obj, names):
            return {name: getattr(obj, name, None) for name in names}
        editor = cal.probe_editor
        receipt = getattr(editor, 'receipt', None)
        identity = getattr(recovery, 'identification', None)
        key = (self._meta_epoch, probe_position, getattr(recovery, 'valid', False), getattr(recovery, 'active', False),
               toolhead.get('homed_axes'), toolhead.get('position') if receipt is not None else None,
               fields(recovery, ('clearance', 'platform_stall_pending')),
               fields(cal, ('active', 'failure', 'session', 'checkpoint', 'save_result', 'attempt_result')),
               fields(editor, ('request', 'state', 'error', 'sequence', 'stop_requested', 'action_refused',
                               'save_review_required', 'save_review_sequence', 'save_review_confirmable',
                               'diagnostic_warning', 'failure_token', 'save_review_result')),
               id(receipt), fields(receipt, ('state', 'position', 'token')),
               fields(cal.nozzle_scrub, ('head', 'phase', 'temp', 'error', 'request')),
               fields(cal.progress, ('head', 'phase', 'request', 'measured', 'measuring')),
               fields(cal.nozzle_touch, ('request', 'heads')),
               fields(getattr(cal, 'offset_snapshot', None), ('state',)),
               fields(identity, ('failure', 'request_result')),
               {name: (getattr(identity, '_request_scope', None) or {}).get(name)
                for name in ('session', 'request', 'cancel_requested', 'cancel_phase', 'publishing')},
               fields(getattr(identity, 'operation', None), ('state', 'completed', 'failure', 'mode_cleanup', 'toolchange_cleanup')))
        # Sets occur in calibration progress; deepcopy preserves them as keys.
        observed = self._cached('maintenance', key, lambda: recovery.get_status(now))
        return {'maintenance__'+name: value for name, value in observed.items() if name in MAINTENANCE}

    def _tick(self, now):
        if not self._running:
            return self.reactor.NEVER
        previous = getattr(self.material, '_status_observation_cache', None)
        self.material._status_observation_cache = {}
        try:
            if self._files is not None and now-self._last_files >= 1.:
                self._files.poll_fallback()
                self._last_files = now
            self.state.publish(self.observe(now), int(now))
            self._last_error = None
        except Exception as error:
            signature = (type(error).__name__, str(error)[:256])
            if signature != self._last_error:
                logging.exception('WM+ screen observation failed')
                self._last_error = signature
            self.state.unavailable()
        finally:
            self.material._status_observation_cache = previous
        return now + (self.PERIOD if self._fast else self.IDLE_PERIOD)
