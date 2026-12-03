# SPDX-License-Identifier: GPL-3.0-or-later
"""Physical toolhead service, sensor checks and operation outcomes.

Owns toolhead request/result state. Shared printer access and command generation
remain with the material coordinator; stock motion is preserved and pickup checks
settle after retreat, with final identity confirmation before model travel."""
import json
import copy
import logging
import math
import os
import re
import uuid

try:
    from . import wmp_printer_motion
    from .wmp_filament_types import SLOTS
    from .wmp_openace_adapter import openace_local_owner
    from .wmp_persistence import atomic_write
    from .wmp_pickup_checks import PickupChecks
except ImportError:
    import wmp_printer_motion
    from wmp_filament_types import SLOTS
    from wmp_openace_adapter import openace_local_owner
    from wmp_persistence import atomic_write
    from wmp_pickup_checks import PickupChecks

class ToolheadService(PickupChecks):
    def __init__(self, material):
        self.material = material

    def coupling_regions(self):
        value = getattr(self, '_coupling_regions', None)
        if value is None:
            try:
                from .wmp_coupling_region import CouplingRegions
            except ImportError:
                from wmp_coupling_region import CouplingRegions
            value = self._coupling_regions = CouplingRegions(self)
        return value

    def cmd_COUPLING_BEGIN(self, gcmd):
        return self.coupling_regions().begin(gcmd)

    def cmd_COUPLING_END(self, gcmd):
        return self.coupling_regions().end(gcmd)

    @staticmethod
    def _current_actor():
        from greenlet import getcurrent
        return getcurrent()

    def _scope_owned(self, scope):
        # The generation is the in-process Stop signal: a print Cancel retires
        # head changes queued before it.
        return (self.toolhead_operation is scope['operation']
                and getattr(self.material, '_command_generation', 0) == scope['generation'])

    def wait_owner(self):
        scope = getattr(self, '_boundary_scope', None)
        return (self if scope is not None and scope['actor'] is self._current_actor()
                and self._scope_owned(scope) and self.toolhead_operation.get('state') == 'running'
                else None)

    def check_operation_boundary(self, label):
        scope = getattr(self, '_boundary_scope', None)
        if scope is None or scope['actor'] is not self._current_actor():
            return
        error_type = getattr(self.material.printer, 'command_error', ValueError)
        self._check_printer_fault()
        if not self.toolhead_operation.get('cancel_requested'):
            return
        self.toolhead_operation['cancel_phase'] = label[:160]
        error = error_type('Toolhead operation cancelled; stopped ' + label[:160])
        error.wmp_toolhead_cancel = True
        raise error

    def _check_printer_fault(self):
        error_type = getattr(self.material.printer, 'command_error', ValueError)
        # A real sensor/driver/print-stop fault wins over simultaneous Cancel.
        now = self.material.printer.get_reactor().monotonic()
        saved = self.material.printer.lookup_object('save_variables').get_status(now).get('variables', {})
        if (saved.get('fail_flag', 0) != 0 or self.material.printer.is_shutdown()
                or getattr(self.material.printer, 'quick_stop_flag', False)
                or self.material._print_cancel_active()):
            raise error_type('Toolhead service interrupted by a printer fault or print cancellation')

    def _handle_toolhead_cancel(self, web_request):
        """Stop the head change that is running now.

        Out of band: latch intent only, never acquire the G-code mutex or move.
        ``session``, ``id``, ``head``, ``action`` and ``scope`` are ignored.
        """
        local_openace = self.toolhead_operation.get('local_openace') is True
        if self.toolhead_operation.get("coordinated") or (
                self.material.printer.lookup_object("openace", None) is not None and not local_openace):
            return self._handle_openace_toolhead_cancel(web_request)
        op = self.toolhead_operation
        if op.get('state') not in ('pending', 'running'):
            web_request.send({'state': 'noop'})
            return
        op.update(cancel_requested=True, message='Stopping after the current safe move')
        web_request.send({'id': op.get('id'), 'session': op.get('session'), 'state': 'requested'})

    def _persist_toolhead_operation(self):
        """Head-change results are kept in memory only."""

    def _record_toolhead_result(self):
        """Head-change results are kept in memory only."""

    def _restore_toolhead_operation(self):
        """Nothing is restored after a restart; the attachment sensors are current."""


    def _ordinary_paused_toolhead_context(self, head, action, now, allow_toolhead=False):
        origin = getattr(self.material, "_pause_origin", None)
        if getattr(self.material, "_toolchange_pause", None) or not origin or origin.get("kind") == "toolchange":
            raise ValueError("Ordinary paused print context is unavailable")
        self.material._paused_filament_origin(head, now)
        if origin["head"] != "h%d" % head:
            raise ValueError("Select the original paused Head %d" % (int(origin["head"][1:]) + 1))
        if (self.material.printer.is_shutdown() or self.material._print_cancel_active()
                or self.material.printer.lookup_object("toolhead").get_status(now).get("homed_axes") != "xyz"
                or not self.material.printer.lookup_object("wmp_recovery").get_status(now).get("z_reference_valid")):
            raise ValueError("Paused head repair needs valid XYZ reference and no cancellation")
        if self.material._identification_pending(now):
            raise ValueError("Wait for head identification")
        if (self.material._material_operation_active("filament_operation")
                or (not allow_toolhead and self.material._material_operation_active("toolhead_operation"))):
            raise ValueError("Wait for the current physical operation")
        offset = origin.get("offset")
        if (not isinstance(offset, (list, tuple)) or len(offset) != 3
                or any(type(v) not in (int, float) or not math.isfinite(v) for v in offset)):
            raise ValueError("Captured paused coordinate offset is unavailable")
        attachment = self.material._attachment(now)
        expected = {"state": "attached", "head": origin["head"]} if action == "dock" else {"state": "empty", "head": ""}
        if action not in ("take", "dock") or attachment != expected:
            raise ValueError("Dock the original paused head, or mount it from an empty carriage")
        return origin


    def _ordinary_paused_toolhead_status(self, now):
        result = {"head": "", "actions": [], "reason": ""}
        try:
            origin = getattr(self.material, "_pause_origin", None)
            if not origin or getattr(self.material, "_toolchange_pause", None):
                return result
            result["head"] = origin["head"]
            action = "take" if self.material._attachment(now).get("state") == "empty" else "dock"
            self._ordinary_paused_toolhead_context(int(origin["head"][1:]), action, now)
            result["actions"] = [action]
        except (AttributeError, KeyError, TypeError, ValueError) as error:
            result["reason"] = str(error)
        return result


    def _openace_local_mode(self):
        return openace_local_owner(self.material.printer) is not None

    def _check_openace_local_idle(self, now):
        owner = openace_local_owner(self.material.printer)
        if owner is None or owner.operation is not None or owner.job_active or not self.material._idle_for_filament_settings(now):
            raise ValueError('Wait for openACE and the printer to become idle before changing heads')

    def _toolhead_context(self, head, action, now, fresh=False):
        if self.material._filament_service_unresolved():
            raise ValueError('Wait for the openACE Load or Unload to finish.')
        if self.material.printer.lookup_object("AFC", None) is not None:
            raise ValueError("Another filament manager owns toolhead operations: " + ("openace" if self.material.printer.lookup_object("openace", None) is not None else "AFC"))
        if type(head) is not int or not 0 <= head < SLOTS or action not in ("take", "dock"):
            raise ValueError("Invalid physical toolhead action")
        local_openace = self._openace_local_mode()
        if local_openace:
            self._check_openace_local_idle(now)
        elif self.material.printer.lookup_object("openace", None) is not None:
            self.material._toolhead_adapter()  # Require the registered public owner port.
            if self.material._material_operation_active("filament_operation"):
                raise ValueError("Wait for Load or Unload to finish.")
            attachment = wmp_printer_motion.PrinterHeadMotion(
                self.material.printer, self.material._attachment, allow_paused=True).check('h%d' % head, action)
            return dict(state=attachment['state'], head=attachment['head'] or '')
        if not local_openace and not self.material._idle_for_filament_settings(now):
            # Explicit repair of this stopped fault is not a competing print.
            # Dispatch revalidates the same binding while its own receipt runs.
            if getattr(self.material, "_toolchange_pause", None):
                self.material._fault_pause_context(now, allow_toolhead=True)
            elif (getattr(self.material, "_pause_origin", None)
                  and self.material._pause_origin.get("kind") != "toolchange"):
                self._ordinary_paused_toolhead_context(head, action, now, allow_toolhead=True)
            else:
                raise ValueError(getattr(self.material, "_idle_settings_refusal", "")
                                 or "Head changes are available when the printer is idle or paused.")
            if self.material._identification_pending(now):
                raise ValueError("Head identification is running. Wait for it to finish.")
        if self.material._material_operation_active("filament_operation"):
            raise ValueError("Wait for Load or Unload to finish.")
        attachment = self.material._attachment(now)
        if attachment["state"] not in ("attached", "empty"):
            raise ValueError("Head coupling sensors disagree. Check the head is seated on the carriage or fully docked.")
        if action == "dock" and attachment != {"state": "attached", "head": "h%d" % head}:
            raise ValueError("Head %d is not mounted." % (head + 1))
        macro = "_CHANGE_TOOL" if action == "take" else "PARK_CURRENT_TOOL"
        if self.material.printer.lookup_object("gcode_macro " + macro, None) is None:
            raise ValueError("WM toolchange macro is unavailable")
        saved = self.material.printer.lookup_object("save_variables").get_status(now).get("variables", {})
        # A fault saved by an earlier change is not a refusal; the press clears
        # it and the macros check the live sensors.
        if saved.get("is_nozzle_setting", 0) != 0:
            raise ValueError("Head setup mode is on. Run Head identification to finish it.")
        return attachment


    def cmd_TOOLHEAD_PROGRESS(self, gcmd):
        # Presentation only. Print-driven changes have no matching UI operation;
        # never admit/refuse motion or create a receipt from this notification.
        operation = self.toolhead_operation
        phase = gcmd.get("PHASE", "")
        if (operation.get("state") == "running" and operation.get("action") in ("take", "dock")
                and operation.get("head") == "h" + gcmd.get("T", "")
                and phase in {step["phase"] for step in operation.get("steps", [])}
                and phase in ("homing", "docking", "moving")):
            operation["phase"] = phase
            operation["message"] = ("Homing axes..." if phase == "homing" else
                "Docking Head %d..." % (int(operation["previous_head"][1]) + 1) if phase == "docking" else
                "Mounting Head %d..." % (int(operation["head"][1]) + 1) if operation["action"] == "take" else "Docking head...")

    def cmd_TOOLHEAD_ACTION(self, gcmd):
        if self.material.printer.lookup_object('openace', None) is None or self._openace_local_mode():
            return self._cmd_standalone_toolhead_action(gcmd)
        request_id = self._request_id(gcmd)
        if self.material._material_operation_active("toolhead_operation"):
            raise gcmd.error("A head change is running. Wait for it to finish.")
        head = gcmd.get_int("HEAD", minval=0, maxval=3)
        action = gcmd.get("ACTION")
        reactor = self.material.printer.get_reactor()
        try:
            attachment = self._toolhead_context(head, action, reactor.monotonic())
            paused_origin = getattr(self.material, "_pause_origin", None)
            paused_context = (wmp_printer_motion.PausedHeadState(self.material.printer)
                if self.material.printer.lookup_object('print_stats').get_status(reactor.monotonic()).get('state') == 'paused'
                else None)
            self.material._begin_explicit_physical_action("toolhead " + action)
        except (ValueError, KeyError, AttributeError, TypeError) as error:
            self.toolhead_operation = {"id": request_id, "session": self.material.session_id,
                "head": "h%d" % head, "action": action, "state": "refused",
                "message": str(error)}
            raise gcmd.error(str(error))
        self.toolhead_operation = {"id": request_id, "session": self.material.session_id,
                                   "head": "h%d" % head, "action": action,
                                   "state": "running", "message": "Taking head" if action == "take" else "Docking head",
                                   "phase": "checking", "steps": [
                                       {"phase": "checking", "label": "Check head attachment"},
                                       {"phase": "moving", "label": "Mount head" if action == "take" else "Dock head"},
                                       {"phase": "verifying", "label": "Verify attachment sensors"}]}
        # Record intent for diagnostics. Live ownership and the session/request
        # generation retire callbacks independently of durable acknowledgement.
        self._record_toolhead_result()
        generation = getattr(self.material, "_command_generation", 0)
        session = self.material.session_id
        scheduling_failed = False
        owner = self.material.printer.lookup_object('openace', None)
        self.toolhead_operation.update(coordinated=owner is not None, service_session=session,
                                       openace_recovery_supported=owner is not None,
                                       openace_cancel_supported=owner is not None)
        # Persist intent and public request identity before scheduling movement.
        self._record_toolhead_result()
        def execute(now):
            if scheduling_failed:
                return
            dispatched = False
            adapter = None
            try:
                gcode = self.material.printer.lookup_object("gcode")
                with gcode.get_mutex():
                    if session != self.material.session_id or generation != getattr(self.material, "_command_generation", 0):
                        raise ValueError("Toolhead request invalidated by cancellation or restart")
                    # Read the sensors again under the lock; act on what is there now.
                    self._toolhead_context(head, action, reactor.monotonic())
                    if paused_context is not None:
                        paused_context.check()
                    self.toolhead_operation["phase"] = "moving"
                    adapter = self.material._toolhead_adapter()
                    if adapter is not None:
                        prepared = adapter.prepare_head(session, request_id, 'h%d' % head, action)
                        if self.toolhead_operation.get('cancel_requested'):
                            raise ValueError('Head change stopped before dispatch')
                        dispatched = True
                        self.toolhead_operation['service_dispatched'] = True
                        self.material._head_command_context = dict(session=session, generation=generation, owner=owner,
                            command_pause_check=paused_context.check if paused_context is not None else lambda: None)
                        try:
                            self.material._apply_toolhead_service_result(adapter.run_head(prepared))
                        finally:
                            self.material._head_command_context = None
                        return
                    physical = wmp_printer_motion.PrinterHeadMotion(self.material.printer, self.material._attachment).move(
                        'h%d' % head, action, request_id)
                    self.toolhead_operation['physical_result'] = physical
                    self.toolhead_operation["phase"] = "verifying"
                    self.toolhead_operation.update(state="complete", message="Head mounted" if action == "take" else "Head docked")
            except Exception as error:
                physical = getattr(error, 'head_motion_result', getattr(error, 'head_change_result', None))
                if isinstance(physical, dict):
                    self.toolhead_operation['physical_result'] = physical
                    dispatched = dispatched or physical.get('dispatch') != 'not_submitted'
                self.toolhead_operation.update(state="unknown" if dispatched else "refused", message=str(error))
                if adapter is not None and dispatched:
                    try:
                        self.material._apply_toolhead_service_result(adapter.lookup_head(session, request_id, 'h%d' % head, action))
                    except Exception:
                        pass  # Preserve uncertainty and known physical facts; never replay.
            finally:
                self._record_toolhead_result()
        try:
            reactor.register_callback(execute)
        except Exception as error:
            # A scheduler may enqueue before raising. Retire that callback as
            # well as the receipt, so it cannot move after a reported refusal.
            scheduling_failed = True
            self.toolhead_operation.update(state="refused", message=str(error))
            self._record_toolhead_result()
            raise


    def _local_head_recovery(self, operation):
        previous_session = operation.get("previous_session")
        return self._openace_local_mode() and (operation.get("local_openace") is True
            or bool(previous_session and previous_session != self.material.session_id))

    def cmd_RECOVER_TOOLHEAD(self, gcmd):
        """Wait for queued motion to stop and report the heads from the sensors.

        HEAD is required; SESSION and ID from older screens are not checked.
        Nothing is repeated: no Take/Dock, homing or heating.
        """
        operation = self.toolhead_operation
        gcmd.get_int("HEAD", minval=0, maxval=3)
        if operation.get("state") in ("pending", "running"):
            raise gcmd.error("A head change is running. Press Stop first.")
        if self.material._material_operation_active("filament_operation"):
            raise gcmd.error("Wait for Load or Unload to finish.")
        operation.update(phase="draining", steps=[
            {"phase": "draining", "label": "Wait for motion to stop"},
            {"phase": "verifying", "label": "Verify attachment sensors"}])
        try:
            self.material.printer.lookup_object("gcode").run_script_from_command("M400")
            operation["phase"] = "verifying"
            attachment = self.material._attachment(self.material.printer.get_reactor().monotonic())
            if attachment.get("state") not in ("attached", "empty"):
                raise ValueError("Head coupling sensors disagree. Check the head is seated on the "
                                 "carriage or fully docked.")
        except Exception as error:
            operation.update(message=str(error))
            raise gcmd.error(operation["message"])
        message = ("Stopped. Head %d is mounted." % (int(attachment["head"][1:]) + 1)
                   if attachment["state"] == "attached" else "Stopped. All heads are docked.")
        operation.update(state="failed" if operation.get("id") else operation.get("state", "failed"),
                         recovered=True, recovery_attachment=attachment, message=message)
        gcmd.respond_info(message)


    def _check_head_motion_command(self, gcmd, finish_coupling=False):
        context = getattr(self.material, '_physical_head_context', None)
        if context is None:
            if any(self.material.printer.lookup_object(name, None) is not None for name in ('openace', 'AFC')):
                # With openACE or AFC installed, coupling runs only inside a head change.
                raise gcmd.error('Use Mount or Dock to change heads.')
            self.material._check_command_generation(gcmd, finish_coupling=finish_coupling, coupling_region=True, coupling_owner=self)
            return
        self._check_physical_head_context()


    def _apply_toolhead_service_result(self, result):
        operation = self.material.toolhead_operation
        operation['service_result'] = copy.deepcopy(result)
        state = result['state']
        operation.update(state='failed' if state == 'interrupted' else state,
            phase='verifying', message=result.get('reason') or {
                'complete': 'Head mounted' if operation['action'] == 'take' else 'Head docked',
                'interrupted': 'Head change stopped', 'refused': 'Head change refused',
                'running': 'Changing toolhead', 'unknown': 'Head change outcome is unknown'}[state])


    def _check_physical_head_context(self):
        context = getattr(self.material, '_physical_head_context', None)
        gcode = self.material.printer.lookup_object('gcode')
        if (context is None
                or self.material.printer.lookup_object('AFC', None) is not None
                or self.material._print_cancel_active()
                or not gcode.get_mutex().test()
                or self.material.printer.is_shutdown() or getattr(self.material.printer, 'quick_stop_flag', False)):
            raise ValueError('The head change stopped: the printer was stopped or the print is being cancelled.')
        context.get('command_pause_check', lambda: None)()
        context.get('pause_check', lambda: None)()


    def _execute_physical_head_change(self, head, action, execution_id):
        """Synchronous physical provider entry; no public request recursion.

        This private scope lets the existing macros retain WM+ coupling fault
        handling while the caller coordinates ACE resources. It is not a lease
        or a user command, and never permits another queued command to run.
        """
        if getattr(self.material, '_physical_head_context', None) is not None:
            raise ValueError('A physical head procedure is already executing')
        if (getattr(self.material, '_head_command_context', None) is not None
                and self.material._head_command_context.get('kind') != 'manual_filament'
                and self.material.toolhead_operation.get('cancel_requested')):
            try:
                attachment = wmp_printer_motion.PrinterHeadMotion(self.material.printer, self.material._attachment).observe()
            except Exception:
                attachment = dict(state='unknown', head=None)
            error = ValueError('Head change stopped before physical dispatch')
            error.head_change_result = dict(execution_id=execution_id, head=head, action=action,
                dispatch='not_submitted', barrier='not_needed', parser='not_needed',
                attachment=attachment, reason=str(error))
            raise error
        context = getattr(self.material, '_head_command_context', None) or dict(session=self.material.session_id,
                       generation=getattr(self.material, '_command_generation', 0),
                       owner=self.material.printer.lookup_object('openace', None))
        self.material._physical_head_context = context
        try:
            motion = wmp_printer_motion.PrinterHeadMotion(
                self.material.printer, self.material._attachment, self.material._check_physical_head_context, allow_paused=True)
            context['pause_check'] = motion.check_pause
            return motion.move(head, action, execution_id)
        finally:
            self.material._physical_head_context = None


    def _observe_toolhead_service(self):
        """Follow a public task that outlived its command, without replaying it."""
        operation = getattr(self.material, 'toolhead_operation', {})
        if operation.get('state') == 'unknown' and self._local_head_recovery(operation):
            operation['openace_recovery_supported'] = True
        if (operation.get('state') != 'running' or operation.get('coordinated') is not True
                or not operation.get('service_dispatched')
                or getattr(self.material, '_head_command_context', None) is not None):
            return
        before = copy.deepcopy(operation)
        try:
            adapter = self.material._toolhead_adapter()
            if adapter is None:
                raise ValueError('Recorded head change requires its openACE service')
            self.material._apply_toolhead_service_result(adapter.lookup_head(operation['service_session'], operation['id'],
                                                                        operation['head'], operation['action']))
        except Exception as error:
            operation.update(state='unknown', message='Head result not confirmed: ' + str(error))
        if before != operation:
            try:
                self._record_toolhead_result()
            except Exception:
                pass  # Keep the journal hold without making all status unavailable.


    def _toolhead_adapter(self):
        if self.material.printer.lookup_object('openace', None) is None:
            return None
        adapter = getattr(getattr(self.material, '_extruder_service', None), 'ace', None)
        if adapter is None or not adapter.head_services_available:
            raise ValueError('openACE physical head service is unavailable')
        return adapter


    @staticmethod
    def _request_id(gcmd):
        """ID names the result for the screen; SESSION, SEQUENCE, GENERATION
        and ATTACHED from older screens are accepted and not checked."""
        request_id = gcmd.get("ID", "")
        if not re.fullmatch(r"[A-Za-z0-9_-]{1,96}", request_id or ""):
            request_id = "head-" + uuid.uuid4().hex
        return request_id

    def _cmd_standalone_toolhead_action(self, gcmd):
        request_id = self._request_id(gcmd)
        if self.material._material_operation_active("toolhead_operation"):
            raise gcmd.error("A head change is running. Wait for it to finish.")
        head = gcmd.get_int("HEAD", minval=0, maxval=3)
        action = gcmd.get("ACTION")
        reactor = self.material.printer.get_reactor()
        try:
            attachment = self._toolhead_context(head, action, reactor.monotonic(), fresh=True)
            paused_origin = (getattr(self.material, "_pause_origin", None)
                             if not getattr(self.material, "_toolchange_pause", None)
                             and self.material.printer.lookup_object("print_stats").get_status(reactor.monotonic()).get("state") == "paused" else None)
            self.material._begin_explicit_physical_action("toolhead " + action)
        except (ValueError, KeyError, AttributeError, TypeError) as error:
            self.toolhead_operation = {"id": request_id, "session": self.material.session_id,
                "head": "h%d" % head, "action": action, "state": "refused",
                "message": str(error)}
            raise gcmd.error(str(error))
        previous_head = attachment["head"] if attachment["state"] == "attached" else ""
        switching = action == "take" and previous_head and previous_head != "h%d" % head
        steps = [{"phase": "checking", "label": "Check head attachment"}]
        th = self.material.printer.lookup_object("toolhead").get_status(reactor.monotonic())
        recovery = self.material.printer.lookup_object("wmp_recovery").get_status(reactor.monotonic())
        if not all(axis in th.get("homed_axes", "") for axis in "xy") or (action == "take" and not recovery.get("z_reference_valid")):
            steps.append({"phase": "homing", "label": "Home axes"})
        if switching:
            steps.append({"phase": "docking", "label": "Dock Head %d" % (int(previous_head[1]) + 1)})
        steps.extend([{"phase": "moving", "label": "Mount Head %d" % (head + 1) if action == "take" else "Dock head"},
                      {"phase": "verifying", "label": "Verify attachment sensors"}])
        self.toolhead_operation = {"id": request_id, "session": self.material.session_id,
                                   "head": "h%d" % head, "action": action, "previous_head": previous_head,
                                   "state": "running", "message": ("Mounting Head %d..." if action == "take" else "Docking Head %d...") % (head + 1),
                                   "phase": "checking", "steps": steps}
        if self._openace_local_mode():
            self.toolhead_operation.update(local_openace=True, openace_cancel_supported=True,
                                           openace_recovery_supported=True)
        # Record intent for diagnostics. Live ownership and the session/request
        # generation retire callbacks independently of durable acknowledgement.
        self._record_toolhead_result()
        generation = getattr(self.material, "_command_generation", 0)
        session = self.material.session_id
        operation = self.toolhead_operation
        binding = dict(operation=operation, id=request_id, session=session,
                       head=operation['head'], action=action, generation=generation,
                       owners=tuple((name, self.material.printer.lookup_object(name, None))
                                    for name in ('openace', 'AFC')))
        self._request_binding = binding
        scheduling_failed = False
        def execute(now):
            if scheduling_failed:
                return
            dispatched = False
            previous_scope = getattr(self, '_boundary_scope', None)
            try:
                gcode = self.material.printer.lookup_object("gcode")
                with gcode.get_mutex():
                    if not self._scope_owned(binding):
                        raise ValueError("Stopped by the print cancel before it started.")
                    # Read the sensors again under the lock; act on what is there now.
                    attachment = self._toolhead_context(head, action, reactor.monotonic(), fresh=True)
                    self._boundary_scope = dict(binding, actor=self._current_actor())
                    self.check_operation_boundary('before toolhead dispatch')
                    run = gcode.run_script_from_command
                    # The legacy dock macro reads current_extruder. Reconcile
                    # that bookkeeping from sensors, never from a UI selection.
                    if attachment["state"] == "attached":
                        run("SAVE_VARIABLE VARIABLE=current_extruder VALUE=%d" % int(attachment["head"][1]))
                    dispatched = True
                    first_phase = steps[1]["phase"]
                    self.toolhead_operation["phase"] = first_phase
                    if first_phase == "homing":
                        self.toolhead_operation["message"] = "Homing axes..."
                    elif switching:
                        self.toolhead_operation["message"] = "Docking Head %d..." % (int(previous_head[1]) + 1)
                    run("_CHANGE_TOOL T=%d" % head if action == "take" else "PARK_CURRENT_TOOL")
                    run("M400")
                    if not self._scope_owned(binding):
                        raise ValueError("Stopped by the print cancel.")
                    self.toolhead_operation["phase"] = "verifying"
                    observed = self.material._attachment(reactor.monotonic())
                    wanted = {"state": "attached", "head": "h%d" % head} if action == "take" else {"state": "empty", "head": ""}
                    saved = self.material.printer.lookup_object("save_variables").get_status(reactor.monotonic()).get("variables", {})
                    if observed != wanted or saved.get("fail_flag", 0) != 0:
                        raise ValueError("Head %d %s. Check the head and its dock, then press again."
                                         % (head + 1, "did not mount" if action == "take" else "did not dock"))
                    if paused_origin is not None and action == "take":
                        if generation != getattr(self.material, "_command_generation", 0) or self.material.printer.is_shutdown() or self.material._print_cancel_active():
                            raise ValueError("Stopped before the paused print offset was restored. Press Mount again.")
                        self.material._paused_filament_origin(head, reactor.monotonic())
                        # Stock pickup restores its configured offset, whereas
                        # this paused job may have an additional user offset.
                        # Preserve physical position and the original PAUSE states.
                        run("SET_GCODE_OFFSET X=%.17g Y=%.17g Z=%.17g MOVE=0" % tuple(paused_origin["offset"]))
                    self.check_operation_boundary('after toolhead verification')
                    operation.update(state="complete", message="Head mounted" if action == "take" else "Head docked")
            except Exception as error:
                cancelled = (getattr(error, 'wmp_toolhead_cancel', False) is True
                             and self._scope_owned(binding))
                if cancelled and self._scope_owned(binding):
                    try:
                        with self.material.printer.lookup_object('gcode').get_mutex():
                            if not self._scope_owned(binding):
                                raise ValueError('Stopped by the print cancel.')
                            if dispatched:
                                # Drain only. No park, offset guess, heater change,
                                # driver disable, retry or additional coupling.
                                self.material.printer.lookup_object('gcode').run_script_from_command('M400')
                            if not self._scope_owned(binding):
                                raise ValueError('Stopped by the print cancel.')
                            self._check_printer_fault()
                            if dispatched:
                                try:
                                    from .wmp_stop_points import finish_cancelled_toolchange
                                except ImportError:
                                    from wmp_stop_points import finish_cancelled_toolchange
                                operation['toolchange_cleanup'] = 'unconfirmed'
                                operation['toolchange_cleanup'] = finish_cancelled_toolchange(
                                    self.material.printer, lambda: self._scope_owned(binding))
                            operation.update(cancelled=True, cancel_cleanup='held' if dispatched else 'not_started')
                    except Exception as cleanup_error:
                        cancelled = False
                        error = cleanup_error
                if self.toolhead_operation is operation:
                    operation.update(state="unknown" if dispatched else "refused",
                        message=('Stopped after the current safe move.'
                                 if cancelled and dispatched else str(error)))
            finally:
                self._boundary_scope = previous_scope
                if getattr(self, '_request_binding', None) is binding:
                    self._request_binding = None
                if self.toolhead_operation is operation:
                    self._record_toolhead_result()
        try:
            reactor.register_callback(execute)
        except Exception as error:
            # A scheduler may enqueue before raising. Retire that callback as
            # well as the receipt, so it cannot move after a reported refusal.
            scheduling_failed = True
            self.toolhead_operation.update(state="refused", message=str(error))
            self._record_toolhead_result()
            raise


    def _handle_openace_toolhead_cancel(self, web_request):
        """Record Stop on the reactor; never wait behind the physical G-code call."""
        operation = self.material.toolhead_operation
        if operation.get('state') not in ('pending', 'running'):
            web_request.send({'state': 'noop'})
            return
        operation.update(cancel_requested=True, message='Stopping after the head change settles')
        result = dict(state='accepted')
        if operation.get('service_dispatched') and not operation.get('cancel_dispatched'):
            try:
                adapter = self.material._toolhead_adapter()
                if adapter is not None:
                    result = adapter.stop(operation.get('service_session'), operation.get('id'),
                                          'Operator stopped head change')
                operation['cancel_dispatched'] = result.get('state') in ('accepted', 'noop')
            except Exception:
                operation['cancel_dispatched'] = False
                logging.exception('openACE head stop request failed; the change stops at its next step')
        web_request.send(dict(result, session=self.material.session_id, id=operation.get('id'), head=operation.get('head')))

