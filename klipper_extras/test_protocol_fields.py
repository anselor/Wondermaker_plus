"""Phase 6 stage 6, Klipper half: request fields the screen no longer needs."""
import sys
from pathlib import Path
from types import SimpleNamespace as NS

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tests'))

from wmp_filament_service import FilamentService


def service(plans):
    material = NS(printer=NS(lookup_object=lambda name, default=None: object() if name == 'openace' else default),
                  _openace_load_plans=lambda head, now: plans,
                  _filament_plan=lambda head, action, now: {'default': True})
    obj = FilamentService.__new__(FilamentService)
    obj.material = material
    return obj


PLANS = [{'token': 'a' * 64, 'source': 'ace0:0'}, {'token': 'b' * 64, 'source': 'ace0:1'}]


def test_source_selects_the_ace_slot_without_a_token():
    assert service(PLANS)._current_plan(2, 'load', 0., source='ace0:1') is PLANS[1]


def test_unknown_selection_falls_back_to_the_head_default():
    assert service(PLANS)._current_plan(2, 'load', 0., source='ace9:0') == {'default': True}


def test_refused_plan_refuses_by_source():
    plans = [{'token': 'c' * 64, 'source': 'ace0:2', 'refusal': 'Head 3 is already loaded from this slot.'}]
    with pytest.raises(ValueError, match='already loaded'):
        service(plans)._current_plan(2, 'load', 0., source='ace0:2')


def test_sequenced_material_admission_is_gone():
    import wm_material
    import wmp_command_routing
    assert not hasattr(wmp_command_routing.CommandRouting, '_admit_material_sequence')
    assert not hasattr(wm_material.WMMaterial, '_admit_material_sequence')


from test_wm_material import material  # noqa: E402,F401


def test_status_no_longer_advertises_request_sequences(material):
    material.ini_path = '/unused/test.ini'
    material.print_submission = {}
    material._material_status()._attachment = lambda now: {'state': 'unknown', 'head': ''}
    material._filament_state()._filament_status = lambda now: {}
    status = material.get_status(1.)
    assert 'filament_materials' in status
    for key in ('material_request_sequence_protocol', 'filament_request_sequence', 'toolhead_request_sequence'):
        assert key not in status


# Part 2: replies no longer echo request identity; calibration tickets are gone.

IDENTITY = {'session': 'old-screen', 'id': 'req-1', 'request': 'b' * 32, 'ticket': '1', 'sequence': 3,
            'token': 'c' * 64, 'head': 'h2'}
ECHO_KEYS = {'session', 'id', 'request', 'ticket', 'sequence', 'token', 'head'}


class Request:
    def __init__(self, fields=IDENTITY):
        self.fields, self.replies = dict(fields), []
    def get_str(self, key, default=None):
        return str(self.fields.get(key, default)) if key in self.fields else default
    def get_int(self, key, default=None):
        return int(self.fields.get(key, default)) if key in self.fields else default
    def get(self, key, default=None, types=None):
        return self.fields.get(key, default)
    def send(self, value):
        self.replies.append(value)
    def error(self, message):
        return ValueError(message)


def no_echo(reply):
    assert not ECHO_KEYS & set(reply), reply
    return reply


def test_recovery_stop_reply_has_no_echo():
    from wmp_plr_review import RecoveryReview
    review = RecoveryReview.__new__(RecoveryReview)
    review.material = NS(session_id='printer')
    request = Request()
    review._handle_recovery_stop(request)
    assert no_echo(request.replies[0])['state'] == 'idle'


def test_probe_editor_stop_reply_has_no_echo():
    from wmp_probe_editor import ProbeEditorCommands
    editor = ProbeEditorCommands.__new__(ProbeEditorCommands)
    editor._preparation_scope, editor.state = None, 'idle'
    request = Request()
    editor.handle_stop(request)
    assert no_echo(request.replies[0]) == {'state': 'noop'}


def test_identification_cancel_reply_has_no_echo():
    from wmp_identification import IdentificationCommands
    commands = IdentificationCommands.__new__(IdentificationCommands)
    commands._request_scope = None
    request = Request()
    commands.handle_cancel(request)
    assert no_echo(request.replies[0])['state'] == 'noop'


def test_calibration_cancel_reply_has_no_echo():
    from wmp_calibration import CalibrationCommands
    calibration = CalibrationCommands.__new__(CalibrationCommands)
    calibration.printer = NS(lookup_object=lambda name, default=None: default)
    calibration._saving, calibration.executing, calibration._current_attempt = False, None, None
    calibration._attempts, calibration._pending_cancel = {'b' * 32: {}}, None
    request = Request()
    calibration.handle_cancel(request)
    assert no_echo(request.replies[0])['state'] == 'noop'


def test_bed_clearance_stop_reply_has_no_echo():
    from test_bottom_z import harness
    extra = harness()[0]
    request = Request()
    extra.handle_clearance_stop(request)
    assert no_echo(request.replies[0]) == {'state': 'idle'}


def test_extruder_cancel_reply_has_no_echo():
    from wmp_extruder_service import ExtruderService
    service = ExtruderService.__new__(ExtruderService)
    service.records = {}
    request = Request()
    service._handle_cancel(request)
    assert no_echo(request.replies[0]) == {'state': 'noop'}


def test_calibration_status_has_no_tickets():
    from test_bottom_z import harness
    status = harness()[0].get_status(0)
    assert 'calibration_ticket_protocol' not in status and 'calibration_next_ticket' not in status


def test_filament_sequence_token_no_longer_selects():
    import inspect
    from wmp_filament_service import FilamentService
    assert 'token' not in inspect.signature(FilamentService._current_plan).parameters


# Final part 2: the screen no longer reads the filament plan token or the
# dock rehome request ids (screen-p6, r5/p6-protocol).

def test_filament_plans_carry_no_token(material):
    import wmp_filament_planning
    assert not hasattr(wmp_filament_planning, 'plan_token')
    import inspect
    import wmp_material_owners
    assert "plan[\"token\"]" not in inspect.getsource(wmp_material_owners)
    assert "plan[\"token\"]" not in inspect.getsource(wmp_filament_planning)


def test_dock_rehome_status_has_no_request_ids():
    import inspect
    import wmp_toolchange_repair
    source = inspect.getsource(wmp_toolchange_repair)
    assert 'dock_rehome_request' not in source
    assert '"request": request' not in source


def test_screen_feed_no_longer_lists_calibration_ticket_fields():
    import wmp_screen_features
    assert 'calibration_ticket_protocol' not in wmp_screen_features.MAINTENANCE
    assert 'calibration_next_ticket' not in wmp_screen_features.MAINTENANCE
