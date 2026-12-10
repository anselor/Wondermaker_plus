# SPDX-License-Identifier: GPL-3.0-or-later
"""Existing external material-manager adapters; no integration policy changes."""
import copy
import json
import math
import re
import threading
import urllib.request
import urllib.error
import urllib.parse

try:
    from .wmp_openace_print_cancel import OpenACEPrintCancellation
    from .wmp_openace_adapter import openace_status, openace_local_owner
    from .wmp_orca_mapping import OrcaMapping
    from .wmp_filament_types import MATERIALS
    from . import wmp_filament_profiles
except ImportError:
    from wmp_openace_print_cancel import OpenACEPrintCancellation
    from wmp_openace_adapter import openace_status, openace_local_owner
    from wmp_orca_mapping import OrcaMapping
    from wmp_filament_types import MATERIALS
    import wmp_filament_profiles

def openace_busy_now(printer, now, ace=None):
    """openACE's live busy field at this moment.

    The local owner's operation is read directly. Without it, the compact
    openace_ui busy field is read fresh; failing that, the status this request
    just read. A finished job record or a missing field does not count as busy.
    """
    owner = openace_local_owner(printer)
    if owner is not None:
        return owner.operation is not None
    ui = printer.lookup_object("openace_ui", None)
    if ui is not None:
        status = ui.get_status(now)
        return isinstance(status, dict) and status.get("busy") is not None
    return isinstance(ace, dict) and ace.get("operation") is not None


class MaterialOwners:
    def __init__(self, material):
        self.material = material
        self.orca_mapping = OrcaMapping(material)

    def _afc_ready(self):
        self.orca_mapping.register()
        self._afc_stopped = False
        self._afc_busy = False
        self._afc_last = None
        self._afc_error = ""
        self._afc_declined = []
        gcode = self.material.printer.lookup_object("gcode")
        owner = self.material.printer.lookup_object("openace", None) or self.material.printer.lookup_object("AFC", None)
        commands = gcode.get_status(self.material.printer.get_reactor().monotonic()).get("commands", {})
        for name in ("SET_COLOR", "SET_MATERIAL", "AFC_SET_SPOOL_TEMP", "WMP_SET_BRAND"):
            if owner or name in commands:
                self._afc_declined.append(name)
                continue
            gcode.register_command(name, self.cmd_AFC_METADATA, desc="Set standalone WM+ filament metadata; no motion")
        self.material.printer.get_reactor().register_timer(self._afc_tick, self.material.printer.get_reactor().NOW)


    def _afc_stop(self, *args):
        self._afc_stopped = True


    def _lane_data(self, now):
        previous = getattr(self.material, '_status_observation_cache', None)
        self.material._status_observation_cache = {} if previous is None else previous
        try:
            return self._lane_snapshot(now)
        finally:
            self.material._status_observation_cache = previous


    def _lane_snapshot(self, now):
        if self.material.printer.lookup_object("openace", None) or self.material.printer.lookup_object("AFC", None):
            return {}
        profiles, revision = self.material._profiles()
        presence = self.material._loaded_filament_status(now)
        installed = tuple(self.material.printer.lookup_object("extruder" + (str(i) if i else ""), None) is not None for i in range(4))
        key = (revision, installed, tuple(presence["h%d" % i]["state"] == "loaded" for i in range(4)))
        cached = getattr(self, '_lane_cache', None)
        if cached is not None and cached[0] == key:
            return cached[1]
        rows = {}
        for tool in range(4):
            # Inventory lanes describe physical heads, independent of job routing.
            head = tool
            if type(head) is not int or not 0 <= head < 4:
                continue
            if not installed[head]:
                continue
            loaded = presence["h%d" % head]["state"] == "loaded"
            # Orca treats a nonempty material as presence, ignoring `loaded`.
            # Keep saved spool metadata canonical, but expose it only when sensed.
            identity = profiles.get("h%d" % head, {}) if loaded else {}
            rows["wmplus_tool_%d" % tool] = {
                "lane": str(tool), "extruder_index": head,
                "material": identity.get("material", ""),
                "color": wmp_filament_profiles.rgb_part(identity["color"]) if identity.get("color") else "",
                "bed_temp": identity.get("bed_temp", 0),
                "nozzle_temp": identity.get("nozzle_temp", dict(MATERIALS).get(identity.get("material"), 0)),
                "spool_id": None, "weight": None, "unit": None, "unit_name": None, "slot": None,
                "name": " ".join(filter(None, (identity.get("brand"), identity.get("material")))),
                "loaded": loaded,
                "brand": identity.get("brand", ""),
                "nozzle_temp_min": identity.get("nozzle_temp_min", 0),
                "nozzle_temp_max": identity.get("nozzle_temp_max", 0),
            }
        # Internal immutable publication: the publisher and command adapter
        # only read these rows. Sensor/profile changes produce a new snapshot.
        self._lane_cache = (key, rows)
        return rows


    def cmd_AFC_METADATA(self, gcmd):
        if self.material.printer.lookup_object("openace", None) or self.material.printer.lookup_object("AFC", None):
            raise gcmd.error("Another filament manager owns this printer")
        now = self.material.printer.get_reactor().monotonic()
        lane = gcmd.get("LANE").strip()
        # Lane names refer to stable physical inventory, as published below.
        match = re.fullmatch(r"(?:wmplus_tool_|[Tt])?([0-3])", lane)
        if match is None:
            raise gcmd.error("Unknown WM+ lane; use wmplus_tool_N, TN or N (0-3)")
        lane = "wmplus_tool_" + match.group(1)
        rows = self._lane_data(now)
        if lane not in rows:
            raise gcmd.error("Unknown WM+ lane")
        head = rows[lane]["extruder_index"]
        profiles, revision = self.material._profiles()
        identity = dict(profiles.get("h%d" % head, {"brand": "Generic", "material": "Unknown", "color": "#888888"}))
        command = gcmd.get_command()
        if command == "SET_COLOR":
            try:
                identity["color"] = wmp_filament_profiles.metadata_colour(gcmd.get("COLOR"))
            except ValueError as error:
                raise gcmd.error(str(error))
        elif command == "SET_MATERIAL":
            identity["material"] = gcmd.get("MATERIAL")
            # Changing material invalidates the previous spool's temperature recipe.
            for key in ("nozzle_temp", "nozzle_temp_min", "nozzle_temp_max", "bed_temp"):
                identity.pop(key, None)
        elif command == "WMP_SET_BRAND":
            identity["brand"] = gcmd.get("BRAND")
        elif command == "AFC_SET_SPOOL_TEMP":
            for param, key in (("BED_TEMP", "bed_temp"), ("EXTRUDER_TEMP", "nozzle_temp"),
                               ("MIN_TEMP", "nozzle_temp_min"), ("MAX_TEMP", "nozzle_temp_max")):
                value = gcmd.get(param, None)
                if value is not None:
                    identity[key] = float(value)
        else:
            raise gcmd.error("Unsupported metadata command")
        # Reuse the native editor's atomic storage and idle/ownership validation.
        proxy = self.material.printer.lookup_object("gcode").create_gcode_command(
            "WMP_SET_FILAMENT", "", {"HEAD": str(head), "EXPECT": revision,
                                      "PROFILE": json.dumps(identity).encode().hex()})
        self.material.cmd_SET_FILAMENT(proxy)


    def _afc_tick(self, now):
        self.material._drain_async_completions(now)
        reactor = self.material.printer.get_reactor()
        if self._afc_stopped:
            return reactor.NEVER
        if not self._afc_busy:
            try:
                screen = getattr(self.material, '_screen_publication', None)
                observed = screen.get_status(now) if screen is not None else {}
                if observed.get('healthy') is True:
                    key = (observed['session_id'], observed['owner'],
                           observed['metadata_revisions'], observed['filament_loaded'])
                    if (key == getattr(self, '_afc_screen_key', None)
                            and self._afc_last is not None and not self._afc_error):
                        return now + 2.
                    self._afc_screen_key = copy.deepcopy(key)
                rows = self._lane_data(now)
                if rows != self._afc_last:
                    self._afc_busy = True
                    try:
                        threading.Thread(target=self._afc_publish, args=(rows,), daemon=True).start()
                    except Exception:
                        self._afc_busy = False
                        raise
            except Exception as error:
                self._afc_error = str(error)
        return now + 2.


    def _afc_publish(self, rows):
        # Network I/O never runs on Klipper's reactor. Touch only immutable rows
        # here; publish completion back on the reactor. Retire only known WM+ /
        # inactive openACE projection keys; unrelated AFC records are untouched.
        error = ""
        try:
            def call(method, query="", body=None, endpoint="/server/database/item"):
                if self._afc_stopped:
                    raise ValueError("Publisher stopped")
                req = urllib.request.Request("http://127.0.0.1:7125" + endpoint + query,
                    data=json.dumps(body).encode() if body is not None else None,
                    headers={"Content-Type": "application/json"}, method=method)
                with urllib.request.urlopen(req, timeout=2) as response:
                    return json.load(response)
            def owner_now():
                status = call("GET", "?wm_material=session_id,afc_metadata", endpoint="/printer/objects/query")["result"]["status"]["wm_material"]
                if status.get("session_id") != self.material.session_id:
                    raise ValueError("Filament publisher session changed")
                owner = status.get("afc_metadata", {}).get("owner")
                if owner not in ("standalone", "openace", "AFC"):
                    raise ValueError("Filament publisher ownership unavailable")
                return owner
            owner = owner_now()
            if rows and owner != "standalone":
                raise ValueError("Another filament manager owns this printer")
            def mutate(method, query="", body=None):
                if owner_now() != owner:
                    raise ValueError("Filament publisher ownership changed")
                return call(method, query, body)
            try:
                old = call("GET", "?namespace=lane_data").get("result", {}).get("value", {})
            except urllib.error.HTTPError as exc:
                if exc.code != 404:
                    raise
                old = {}
            # Publish replacements before retiring stale cached projections.
            for key, value in rows.items():
                if old.get(key) != value:
                    mutate("POST", body={"namespace": "lane_data", "key": key, "value": value})
            for key in old:
                own_obsolete = re.fullmatch(r"wmplus_tool_[0-9]+", key) and key not in rows
                ace_obsolete = owner == "standalone" and re.fullmatch(r"openace_tool_[0-9]+", key)
                if own_obsolete or ace_obsolete:
                    mutate("DELETE", "?namespace=lane_data&key=" + urllib.parse.quote(key))
        except Exception as exc:
            error = str(exc)
        def finished(now):
            self._afc_busy = False
            self._afc_error = error
            if not error:
                self._afc_last = rows
        self.material._queue_async_completion(finished)


    def _print_paused(self, now):
        printer = self.material.printer
        sd = printer.lookup_object("virtual_sdcard")
        return (printer.lookup_object("print_stats").get_status(now).get("state") == "paused"
                and printer.lookup_object("pause_resume").get_status(now).get("is_paused") is True
                and not sd.is_active() and not sd.is_cmd_from_sd())

    def _openace_idle_status(self, now, ace_status_cache=None, allow_paused=False):
        """openACE status for a Load or Unload, refused while a print is running.

        With allow_paused, a paused print is no reason to refuse (D4):
        openACE itself decides whether it can service a head during a pause.
        """
        stats = self.material.printer.lookup_object("print_stats").get_status(now)
        pause = self.material.printer.lookup_object("pause_resume").get_status(now)
        sd = self.material.printer.lookup_object("virtual_sdcard")
        if allow_paused and self._print_paused(now):
            pass
        elif (stats.get("state") not in ("standby", "complete", "cancelled", "error")
                or pause.get("is_paused") is not False or sd.is_active() or sd.is_cmd_from_sd()
                or (stats.get("state") == "error" and getattr(sd, "current_file", None) is not None)):
            raise ValueError("Not available while a print is running or paused.")
        # One read per status publication; command dispatch passes no cache and
        # therefore always validates against a fresh owner snapshot.
        if ace_status_cache is not None and "status" in ace_status_cache:
            ace = ace_status_cache["status"]
        else:
            ace = openace_status(self.material.printer, now, publication=ace_status_cache is not None, read_only=True)
            if ace_status_cache is not None:
                ace_status_cache["status"] = ace
        if openace_busy_now(self.material.printer, now, ace):
            raise ValueError("Wait for the current openACE operation to finish.")
        return ace

    def _openace_paused_direct_status(self, head, now, cache=None):
        printer = self.material.printer
        owner = openace_local_owner(printer)
        sd = printer.lookup_object("virtual_sdcard")
        if (owner is None or owner.operation is not None
                or printer.lookup_object("print_stats").get_status(now).get("state") != "paused"
                or printer.lookup_object("pause_resume").get_status(now).get("is_paused") is not True
                or sd.is_active() or sd.is_cmd_from_sd()):
            raise ValueError("Wait for the print and openACE to finish pausing")
        if self.material._attachment(now) != {"state": "attached", "head": head}:
            raise ValueError("Use hand-fed service on the mounted head")
        heater = "extruder" if head == "h0" else "extruder" + head[1:]
        if printer.lookup_object("toolhead").get_status(now).get("extruder") != heater:
            raise ValueError("Active extruder does not match the mounted head")
        metadata = cache.get("paused_status") if cache is not None else None
        if metadata is None:
            metadata = openace_status(printer, now, publication=cache is not None, read_only=True)
            if cache is not None:
                cache["paused_status"] = metadata
        if (metadata.get("operation") is not None
                or not any(row.get("id") == head and row.get("feed") == "direct"
                           for row in metadata.get("heads", ()))):
            raise ValueError("Use Resume for an ACE-fed head")
        return metadata

    def _openace_load_plans(self, head, now, ace_status_cache=None):
        self.material._require_no_recovery_attempt()
        paused = self.material.printer.lookup_object("print_stats").get_status(now).get("state") == "paused"
        ace = self._openace_idle_status(now, ace_status_cache, allow_paused=True)
        key = "h%d" % head
        loaded = ace.get("loaded", {}).get(key, {})
        routes = ace.get("default_tool_map", {})
        managed = any(isinstance(r, dict) and r.get("head") == key and r.get("unit") for r in routes.values())
        if not managed:
            if paused:
                metadata = self._openace_paused_direct_status(key, now, ace_status_cache)
                return [self.material._manual_filament_plan(head, "load", now, metadata, paused_direct=True)]
            return [self.material._manual_filament_plan(head, "load", now, ace)]
        head_status = {}
        retry = False
        publication = self.material.printer.lookup_object("openace_ui", None)
        present_sources = None
        if publication is not None:
            ui = publication.get_status(now)
            if openace_busy_now(self.material.printer, now, ace):
                raise ValueError("Wait for the current openACE operation to finish.")
            head_status = next((row for row in ui.get("heads", ()) if row.get("id") == key), {})
            actions = head_status.get("can")
            retry = (head_status.get("feed") == "unit"
                     and head_status.get("state") == "in_transit"
                     and isinstance(actions, list) and "load" in actions)
            present_sources = {
                "%s:%d" % (unit["id"], slot["index"])
                for unit in ui.get("units", ()) if unit.get("connected") is True
                for slot in unit.get("slots", ()) if slot.get("present") is True
            }
        if not isinstance(loaded, dict):
            loaded = {}
        # The head sensor, not openACE's record, says whether the head is empty.
        presence = self.material._sensor_filament_status(now, include_identity=False).get(key, {}).get("state")
        swap_from = None
        if presence == "loaded" and not retry:
            # A head fed from an ACE slot can swap to another slot: openACE
            # unloads and loads. Hand-fed or unknown filament is unloaded first.
            swap_from = self._ace_loaded_source(head_status, loaded)
            if swap_from is None:
                raise ValueError("Head %d already has filament. Unload it first." % (head + 1))
        plans, sources = [], set()
        routes = ace.get("default_tool_map", {})
        for tool in range(32):
            route = routes.get(str(tool), {})
            if not isinstance(route, dict):
                continue
            unit, slot = route.get("unit"), route.get("slot")
            if (route.get("head") != key or not isinstance(unit, str) or not unit
                    or type(slot) is not int or not 0 <= slot <= 3
                    or str(tool) in ace.get("blocked_tools", {})):
                continue
            if ace.get("devices", {}).get("units", {}).get(unit, {}).get("connected") is not True:
                continue
            source = "%s:%d" % (unit, slot)
            if source in sources:
                continue
            identity = ace.get("inventory", {}).get(source)
            if present_sources is not None:
                if source not in present_sources:
                    continue
                identity = identity if isinstance(identity, dict) else {}
            elif (not isinstance(identity, dict) or not isinstance(identity.get("material"), str)
                    or not identity["material"] or not isinstance(identity.get("color"), str)):
                continue
            sources.add(source)
            plan = {"owner": "openace", "head": key, "action": "load", "source": source,
                    "tool": tool, "destination": {"head": key, "unit": unit, "slot": slot},
                    "session": self.material.session_id, "ace_session": ace.get("session_id"),
                    "config_revision": ace.get("config_revision"), "loaded": copy.deepcopy(loaded), "identity": copy.deepcopy(identity)}
            plan["description"] = ("Load %s into Head %d. Keep hands out of the printer while it moves."
                                   % (source, head + 1))
            if swap_from is not None:
                plan["swap_from"] = swap_from
                if source == swap_from:
                    plan["refusal"] = "Head %d is already loaded from this slot." % (head + 1)
                else:
                    plan["description"] = ("Unload %s and load %s into Head %d. Keep hands out of the printer while it moves."
                                           % (swap_from, source, head + 1))
            plans.append(plan)
        if not plans:
            raise ValueError("No connected ACE slot with filament is available for this head")
        return plans


    @staticmethod
    def _ace_loaded_source(head_status, loaded):
        """The ACE slot ("unit:slot") a loaded head is fed from, or None."""
        source = head_status.get("source") if isinstance(head_status, dict) else None
        if head_status and head_status.get("feed") == "unit":
            if isinstance(source, str) and re.fullmatch(r"[^:]+:[0-3]", source) and not source.startswith("external:"):
                return source
            return None
        destination = loaded.get("destination") if isinstance(loaded, dict) else None
        if (not head_status and isinstance(destination, dict) and isinstance(destination.get("unit"), str)
                and destination["unit"] and type(destination.get("slot")) is int and 0 <= destination["slot"] <= 3):
            return "%s:%d" % (destination["unit"], destination["slot"])
        return None

    def _openace_unload_plan(self, head, action, now, ace_status_cache=None):
        if action != "unload":
            raise ValueError("Select an ACE slot in Filaments to load this head")
        ace = self._openace_idle_status(now, ace_status_cache, allow_paused=True)
        key = "h%d" % head
        publication = self.material.printer.lookup_object("openace_ui", None)
        if publication is not None:
            ui = publication.get_status(now)
            if openace_busy_now(self.material.printer, now, ace):
                raise ValueError("Wait for the current openACE operation to finish.")
            loaded = next((row for row in ui.get("heads", ()) if row.get("id") == key), {})
            source = loaded.get("source")
            actions = loaded.get("can")
            if (not isinstance(actions, list) or "unload" not in actions
                    or not isinstance(source, str) or not re.fullmatch(r"[^:]+:[0-3]", source)
                    or source.startswith("external:")):
                raise ValueError("Head %d has no ACE filament to unload." % (head + 1))
        else:
            loaded = ace.get("loaded", {}).get(key, {})
            loaded = loaded if isinstance(loaded, dict) else {}
            destination = loaded.get("destination")
            if (not isinstance(destination, dict)
                    or not isinstance(destination.get("unit"), str) or not destination["unit"]
                    or type(destination.get("slot")) is not int or not 0 <= destination["slot"] <= 3):
                # Fall back to the slot the head is routed to.
                destination = next((dict(route, head=key) for route in ace.get("default_tool_map", {}).values()
                                    if isinstance(route, dict) and route.get("head") == key
                                    and isinstance(route.get("unit"), str) and type(route.get("slot")) is int), None)
            if destination is None:
                raise ValueError("Head %d has no ACE filament to unload." % (head + 1))
            source = "%s:%d" % (destination["unit"], destination["slot"])
        plan = {"owner": "openace", "head": key, "action": "unload", "source": source,
                "session": self.material.session_id, "ace_session": ace.get("session_id"),
                "config_revision": ace.get("config_revision"), "loaded": copy.deepcopy(loaded)}
        plan["description"] = ("Unload %s from Head %d. Keep hands out of the printer while it moves."
                               % (source, head + 1))
        return plan


    def _finish_openace_filament_stop(self, plan, head):
        """After Stop: drain motion and turn the head's heater off."""
        reactor = self.material.printer.get_reactor()
        run = self.material.printer.lookup_object("gcode").run_script_from_command
        self.material.filament_operation.update(phase="draining", steps=[
            {"phase": "draining", "label": "Wait for motion to stop"},
            {"phase": "cooling", "label": "Turn heater off"}])
        errors = []
        try:
            run("M400")
        except Exception as error:
            errors.append(str(error))
        self.material.filament_operation["phase"] = "cooling"
        heater = "extruder" if head == 0 else "extruder%d" % head
        try:
            run("SET_HEATER_TEMPERATURE HEATER=%s TARGET=0" % heater)
            if self.material.printer.lookup_object(heater).get_status(reactor.monotonic()).get("target") != 0:
                errors.append("the heater target is not zero")
        except Exception as error:
            errors.append(str(error))
        if errors:
            self.material.filament_operation.update(state="unknown", cancelled=True, stopped=True,
                message="Stopped. Turn the Head %d heater off: %s" % (head + 1, "; ".join(errors)))
            raise ValueError(self.material.filament_operation["message"])
        self.material.filament_operation.update(state="failed", cancelled=True, stopped=True, recovered=True,
            message="Stopped. Heater is off.")


    def _openace_print_plan(self, gcmd, request, recheck=False):
        sd = self.material._print_admission(gcmd, openace=True)
        # session, ace_session and config_revision from the preview are
        # accepted and not compared; the current openACE map is used.
        if (not isinstance(request, dict) or not {"id", "owner", "pairs", "file", "leveling"} <= set(request)
                or request["owner"] != "openace"):
            raise ValueError("Invalid openACE print request fields")
        ticket = request["id"]
        if not isinstance(ticket, str) or not re.fullmatch(r"[a-zA-Z0-9_-]{1,64}", ticket):
            raise ValueError("Invalid print request ID")
        if type(request["leveling"]) is not bool:
            raise ValueError("Invalid leveling option")
        ace = self.material.printer.lookup_object("openace").get_status(
            self.material.printer.get_reactor().monotonic())
        if ace.get("operation") is not None:
            raise ValueError("Wait for the current openACE operation to finish.")
        pairs = request["pairs"]
        if not isinstance(pairs, list) or not pairs or len(pairs) > 32:
            raise ValueError("Invalid openACE print mapping")
        seen = set()
        routes = ace.get("default_tool_map", {})
        for pair in pairs:
            if (not isinstance(pair, list) or len(pair) != 2
                    or any(type(v) is not int or not 0 <= v <= 31 for v in pair)
                    or pair[0] in seen or str(pair[1]) not in routes):
                raise ValueError("Invalid or unavailable virtual tool mapping")
            seen.add(pair[0])
        # openACE's public start wrapper owns material/preflight validation and
        # freezes these virtual routes. WM+ never updates box_modify here.
        # The structured standalone filename transport does not alter the
        # separately owned openACE command transport's existing restrictions.
        if isinstance(request.get("file"), dict) and isinstance(request["file"].get("path"), str):
            if any(char in request["file"]["path"] for char in "#;"):
                raise ValueError("Unsupported print filename")
        full, identity = self.material._print_file(sd, request["file"], current=True)
        return None, full, identity




    def _filament_service_unresolved(self, except_key=None):
        service = getattr(self.material, '_filament_service', None)
        return service is not None and service.unresolved(except_key=except_key)



    @staticmethod
    def _openace_assigned_identity(ace, source):
        """Read the public assignment, independently of management form state.

        Keep the owner's fields intact: WM recipe policy may consume a subset,
        but review must bind to the complete assignment, including spool and
        structured vendor information. This read never writes a WM profile.
        """
        inventory = ace.get("inventory")
        identity = inventory.get(source) if isinstance(inventory, dict) else None
        if (not isinstance(identity, dict)
                or not isinstance(identity.get("material"), str)
                or not identity["material"].strip()
                or not isinstance(identity.get("color"), str)
                or not re.fullmatch(r"#?[0-9a-fA-F]{6}(?:[0-9a-fA-F]{2})?", identity["color"])):
            raise ValueError("Set the filament for this head first.")
        return copy.deepcopy(identity)



    def _openace_cancel_port(self):
        if not hasattr(self.material, '_openace_print_cancellation'):
            self.material._openace_print_cancellation = OpenACEPrintCancellation(self.material)
        return self.material._openace_print_cancellation



    @classmethod
    def _openace_handfed_assignment(cls, metadata, head, allow_unknown=False, presence=None,
                                    action=None, history=None):
        """Filament identity for a hand-fed head.

        Refuses only when the head is routed to an ACE unit, or still holds
        ACE filament by its sensor. A missing or stale openACE record is not
        a refusal. Unload falls back to the material last used in the nozzle.
        """
        label = "Head %d" % (int(head[1:]) + 1)
        routes = metadata.get("default_tool_map")
        for route in (routes.values() if isinstance(routes, dict) else ()):
            if isinstance(route, dict) and route.get("head") == head and route.get("unit") is not None:
                raise ValueError("%s is fed from the ACE. Use ACE Load or Unload." % label)
        loaded = metadata.get("loaded", {}).get(head) if isinstance(metadata.get("loaded"), dict) else None
        destination = loaded.get("destination") if isinstance(loaded, dict) else None
        if (isinstance(destination, dict) and destination.get("unit") is not None
                and presence == "loaded"):
            raise ValueError("%s holds ACE filament. Use ACE Unload first." % label)
        try:
            return cls._openace_assigned_identity(metadata, head)
        except ValueError:
            if action == "unload":
                residue = (history or {}).get("materials") or []
                if residue and isinstance(residue[-1], dict) and residue[-1].get("material"):
                    last = residue[-1]
                    return {"material": last["material"], "color": last.get("color") or "#888888",
                            **{k: last[k] for k in ("nozzle_temp", "nozzle_temp_min", "nozzle_temp_max") if k in last}}
            raise ValueError("%s has no filament type set. Set the filament for %s, then press %s again."
                             % (label, label, "Unload" if action == "unload" else "Load"))
