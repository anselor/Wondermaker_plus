"""Write completed resume coordinates and conservative clearance separately."""
import json
from types import SimpleNamespace

import pytest

from wmp_persistence import atomic_write
from wmp_plr_records import PowerLossCheckpointWriter
from wmp_plr_review import RecoveryReview


@pytest.fixture
def snapshot():
    return dict(
        state="completed", completed_print_time=11., scheduled_print_time=10.,
        file=dict(path="part.gcode", size=1024, modified=42., sha256="discarded"),
        file_position=128, head="h2", gcode_position=[1., 2., 3., 4.],
        parser_position=[1., 2., 3., 4.], machine_position=[1., 2., 3.1, 4.],
        homing_origin=[0., 0., 0., 0.], absolute_coordinates=True, absolute_extrude=False,
        speed=300., speed_factor=1., extrude_factor=1., heater_targets={"extruder2": 215.},
        fans={"fan": .3}, total_duration=22., print_duration=20., filament_used=100.,
        mesh_offsets=[0., 0., 0.], mapping=[2, 1, 0, 3], job_fingerprint="discarded",
    )


def test_writer_keeps_single_record_and_never_moves_cursor_when_reserving_height(tmp_path, snapshot):
    target = tmp_path / "checkpoint.json"

    def persist(value):
        atomic_write(target, json.dumps(value, allow_nan=False).encode(), ".checkpoint-")

    writer = PowerLossCheckpointWriter(persist)
    mesh = {"points": [[0., .1], [.2, .3]]}
    assert not writer.reserve_height(3.)
    assert writer.publish(snapshot, mesh, 0, 3., 1.)
    saved = json.loads(target.read_bytes())
    assert "job_fingerprint" not in saved and "sha256" not in saved["file"]
    assert saved["mesh"] == mesh
    assert not writer.publish(dict(snapshot, file_position=144), mesh, 0, 3., 1.1)
    assert writer.reserve_height(5.)
    assert not writer.reserve_height(5.)
    raised = json.loads(target.read_bytes())
    assert raised == dict(saved, clearance_z=5.)
    assert writer.publish(dict(snapshot, file_position=144), mesh, 0, 4., 2.)
    updated = json.loads(target.read_bytes())
    assert updated["file_position"] == 144 and updated["clearance_z"] == 5.
    assert list(tmp_path.iterdir()) == [target]


def test_failed_clearance_write_does_not_commit_unwritten_height(snapshot):
    writes = []

    def persist(record):
        if len(writes) == 1:
            writes.append(None)
            raise OSError("write failed")
        writes.append(record)

    writer = PowerLossCheckpointWriter(persist)
    writer.publish(snapshot, {}, 0, 3., 1.)
    with pytest.raises(OSError):
        writer.reserve_height(6.)
    assert writes[0]["clearance_z"] == 3.
    assert writer.reserve_height(6.)
    assert writes[-1]["clearance_z"] == 6.
    assert writes[-1]["file_position"] == snapshot["file_position"]


def test_restarted_writer_reserves_clearance_before_new_snapshot(snapshot):
    saved = []
    writer = PowerLossCheckpointWriter(saved.append)
    assert writer.publish(snapshot, {}, 0, 3., 1.)
    restarted = PowerLossCheckpointWriter(saved.append)
    restarted.adopt(saved[-1])
    assert restarted.reserve_height(4.)
    assert saved[-1] == dict(saved[0], clearance_z=4.)


def test_single_checkpoint_review_uses_live_travel_and_head_offsets(snapshot):
    records = []
    PowerLossCheckpointWriter(records.append).publish(snapshot, {}, 2, 80., 1.)
    record, = records
    toolhead = {"axis_minimum": [0., 0., 0.], "axis_maximum": [100., 100., 100.]}
    objects = {
        "toolhead": SimpleNamespace(get_status=lambda _: toolhead),
        "save_variables": SimpleNamespace(get_status=lambda _: {
            "variables": {"t%d_offset" % head: [0., 0., float(head)] for head in range(4)}}),
    }
    printer = SimpleNamespace(lookup_object=objects.__getitem__,
                              get_reactor=lambda: SimpleNamespace(monotonic=lambda: 1.))
    filament = {"h2": {"state": "loaded"}}
    material = SimpleNamespace(
        printer=printer, session_id="current", recovery_clearance_mm=10.,
        _recovery_storage=lambda: SimpleNamespace(_read_power_loss_checkpoint=lambda: record),
        _recovery_offsets=lambda offsets: offsets,
        _sensor_filament_status=lambda now, include_identity: filament,
        _recovery_bottom_reference=lambda status: status["axis_maximum"][2])
    review = RecoveryReview(material)
    review._recovery_machine_state = lambda session, owner, single_checkpoint: (session, owner, single_checkpoint)
    review._recovery_heater_state = lambda now, targets: None
    result = review._read_single_checkpoint_review()
    assert result["machine"] == ("current", "standalone", True)
    assert result["clearance"]["available_gap"] == 17.
    assert result["execution"]["mapping"] == [2, 1, 0, 3]
    filament["h2"]["state"] = "empty"
    with pytest.raises(ValueError, match="Load filament in the saved print head"):
        review._read_single_checkpoint_review()
    record["route"] = {"owner": "openace", "tool": 2, "map": {"source": "default", "pairs": []}}
    managed = review._read_single_checkpoint_review()
    assert managed["execution"]["openace_tool"] == 2
    assert "mapping" not in managed["execution"]
    toolhead["axis_maximum"][2] = 90.
    with pytest.raises(ValueError, match="insufficient bottom-Z clearance"):
        review._read_single_checkpoint_review()
    toolhead["axis_maximum"][0] = .5
    with pytest.raises(ValueError, match="endpoint exceeds"):
        review._read_single_checkpoint_review()


def test_checkpoint_idle_ignores_a_failed_attempt_but_not_live_work():
    stats = {"state": "error"}
    attempt = SimpleNamespace(busy=False, record={"state": "unknown"})
    objects = {
        "virtual_sdcard": SimpleNamespace(is_active=lambda: False, is_cmd_from_sd=lambda: False),
        "print_stats": SimpleNamespace(get_status=lambda _: stats),
        "pause_resume": SimpleNamespace(get_status=lambda _: {"is_paused": False}),
    }
    material = SimpleNamespace(printer=SimpleNamespace(lookup_object=objects.__getitem__),
                               _recovery_attempt=attempt, _print_cancel_active=lambda: False)
    review = RecoveryReview(material)
    review._check_checkpoint_idle(1.)
    attempt.busy = True
    with pytest.raises(ValueError, match="current printer operation"):
        review._check_checkpoint_idle(1.)
    attempt.busy = False
    stats["state"] = "printing"
    with pytest.raises(ValueError, match="Finish or cancel"):
        review._check_checkpoint_idle(1.)


def test_recovered_deposition_updates_only_saved_clearance(snapshot):
    from wmp_plr_execution import ExecutionEvidence

    persisted = []
    PowerLossCheckpointWriter(persisted.append).publish(snapshot, {}, 2, 4., 1.)
    checkpoint = persisted.pop()
    sd = SimpleNamespace(current_file=object())
    printer = SimpleNamespace(lookup_object=lambda name: sd)
    evidence = ExecutionEvidence(SimpleNamespace(session_id="current", printer=printer))
    evidence._execution_owner = lambda: "standalone"
    evidence._install_deposition_observer = lambda: True
    evidence._checkpoint_writer = PowerLossCheckpointWriter(persisted.append)
    observer = evidence._restore_checkpoint_clearance(checkpoint)
    observer.observe(SimpleNamespace(start_pos=[0., 0., 4., 0.],
                                     end_pos=[1., 1., 6.1, 1.], is_kinematic_move=True))
    assert persisted == [dict(checkpoint, clearance_z=7.)]
    assert observer.record["max_z"] == 7.


@pytest.mark.parametrize("selected", ["test; part.gcode", "other.gcode", None])
def test_continue_command_continues_the_saved_checkpoint(selected):
    # The file an older screen names is ignored: Continue acts on the saved print.
    dispatched = []
    review = {"checkpoint": {}, "execution": {"file": {"path": "test; part.gcode"}}}
    gcode = SimpleNamespace(get_mutex=lambda: SimpleNamespace(test=lambda: True))
    material = SimpleNamespace(
        session_id="current", printer=SimpleNamespace(lookup_object=lambda _: gcode),
        _begin_explicit_physical_action=lambda action: dispatched.append(action),
        _recovery_initial_stages=lambda admitted, cancelled, continue_print: (admitted, continue_print),
        _run_recovery_stages=lambda request, admitted, stages, cancelled:
            dispatched.append((request, admitted, stages)) or {"state": "complete"},
    )
    service = RecoveryReview(material)
    service._read_single_checkpoint_review = lambda: review
    class Command(dict):
        error = ValueError
        def get(self, key, default=None):
            return dict.get(self, key, default)
        def respond_info(self, _text):
            pass

    params = {"ID": "screen_continue"}
    if selected is not None:
        params["FILE_HEX"] = selected.encode().hex()
    assert service.cmd_RECOVERY_CONTINUE(Command(params)) == {"state": "complete"}
    assert dispatched == [
        "recovery continue",
        ({"id": "screen_continue", "session": "current", "file": "test; part.gcode"},
         review, (review, True)),
    ]
    assert not service._recovery_command_active


@pytest.mark.parametrize("payload,filename", [
    (b'{"file":{"path":"part.gcode"}}', "part.gcode"),
    (b'corrupt data', ""),
])
def test_checkpoint_discard_removes_the_saved_record(tmp_path, payload, filename):
    from wmp_plr_storage import RecoveryStorage

    target = tmp_path / "wmp_recovery_checkpoint.json"
    target.write_bytes(payload)
    legacy = tmp_path / "plr_dataA.ini"
    legacy.write_bytes(b"legacy")
    material = SimpleNamespace(profile_path=str(tmp_path / "filament.ini"), session_id="current")
    storage = RecoveryStorage(material)
    cleared = []
    material._recovery_storage = lambda: storage
    material._configuration_save = lambda: SimpleNamespace(clear_print_mesh=lambda: cleared.append(True))
    material._recovery_runtime_path = storage._recovery_runtime_path
    material._recovery_read_bytes = storage._recovery_read_bytes
    service = RecoveryReview(material)
    refusal = ["Finish or cancel the current print before discarding the saved print."]
    service._discard_refusal = lambda: refusal[0]
    assert service._checkpoint_discard_offer() == filename
    request = {"version": 2, "id": "discard_test", "session": "current", "file": "another.gcode"}
    with pytest.raises(ValueError, match="Finish or cancel"):
        service._discard_single_checkpoint(request)
    assert target.read_bytes() == payload
    refusal[0] = None
    result = service._discard_single_checkpoint(request)
    assert result == {"kind": "checkpoint", "id": "discard_test", "session": "current", "state": "complete"}
    assert not target.exists() and cleared == [True]
    assert legacy.read_bytes() == b"legacy"
    assert service._discard_single_checkpoint({})["state"] == "complete"


@pytest.mark.parametrize("valid", [True, False])
def test_saved_print_offer_is_cached_and_clears_on_discard(tmp_path, valid):
    from wmp_plr_storage import RecoveryStorage

    storage = RecoveryStorage(SimpleNamespace(profile_path=str(tmp_path / "filament.ini")))
    target = tmp_path / "wmp_recovery_checkpoint.json"
    target.write_text('{"version":1,"file":{"path":"part.gcode"}}' if valid else "malformed")
    expected = {"file": "part.gcode", "continue": True} if valid else {"continue": False}
    assert storage.saved_print_offer() == expected
    storage._recovery_read_bytes = lambda *args: pytest.fail("periodic status reread the checkpoint")
    assert storage.saved_print_offer() == expected
    assert storage._retire_power_loss_checkpoint()
    assert storage.saved_print_offer() == {}


@pytest.mark.parametrize("end_or_cancel", [False, True])
def test_context_clear_retires_saved_print_only_at_end_or_cancel(tmp_path, end_or_cancel):
    from wmp_plr_execution import ExecutionEvidence
    from wmp_plr_jobs import RecoveryJobs
    from wmp_plr_storage import RecoveryStorage

    saved = tmp_path / "wmp_recovery_checkpoint.json"
    saved.write_text('{"version":1,"file":{"path":"part.gcode"}}')
    material = SimpleNamespace(profile_path=str(tmp_path / "filament.ini"), session_id="current")
    storage = RecoveryStorage(material)
    evidence = ExecutionEvidence(material)
    material._recovery_storage = lambda: storage
    material._execution_evidence = lambda: evidence
    cleared = []
    material._configuration_save = lambda: SimpleNamespace(clear_print_mesh=lambda: cleared.append(True))
    assert storage.saved_print_offer()["file"] == "part.gcode"
    command = {"RETIRE_CHECKPOINT": "1"} if end_or_cancel else {}
    assert RecoveryJobs(material).cmd_RECOVERY_JOB_CLEAR(command)
    assert saved.exists() is not end_or_cancel
    assert cleared == ([True] if end_or_cancel else [])  # the recovery mesh goes with it
    assert bool(storage.saved_print_offer()) is not end_or_cancel
    assert not list(tmp_path.glob("wmp_recovery_job.json"))


def test_recovered_print_can_save_again_without_legacy_job_files(snapshot):
    from wmp_plr_execution import ExecutionEvidence

    sd = SimpleNamespace(current_file=object(), is_active=lambda: True,
                         get_status=lambda _: {"file_position": snapshot["file_position"]})
    objects = {
        "virtual_sdcard": sd,
        "webhooks": SimpleNamespace(get_status=lambda _: {"state": "ready"}),
        "print_stats": SimpleNamespace(get_status=lambda _: {"state": "printing"}),
        "pause_resume": SimpleNamespace(get_status=lambda _: {"is_paused": False}),
        "toolhead": SimpleNamespace(check_busy=lambda _: (12., 12., True)),
    }
    printer = SimpleNamespace(lookup_object=objects.__getitem__, is_shutdown=lambda: False,
                              get_reactor=lambda: SimpleNamespace(monotonic=lambda: 1.))
    material = SimpleNamespace(printer=printer, session_id="current",
                               _material_operation_active=lambda name: False,
                               _recovery_active_file=lambda selected, expected: None)
    evidence = ExecutionEvidence(material)
    evidence._execution_owner = lambda: "standalone"
    evidence._install_deposition_observer = lambda: True
    persisted = []
    evidence._checkpoint_writer = PowerLossCheckpointWriter(persisted.append)
    evidence._restore_checkpoint_clearance({
        "route": {"owner": "standalone"}, "clearance_z": 7.,
        "file": snapshot["file"], "probe_head": 2})
    evidence._checkpoint_writer.reset()  # First dispatched line retired the prior offer.
    evidence._pending_execution_snapshot = dict(snapshot, session="current", observed_print_time=10.,
                                                mesh={}, probe_head=2)
    assert evidence._publish_recovery_execution()
    assert len(persisted) == 1
    assert persisted[0]["file_position"] == snapshot["file_position"]
    assert persisted[0]["clearance_z"] == 7.


def test_resolve_clears_a_finished_attempt_and_ignores_old_fields():
    runner = SimpleNamespace(busy=False, record={"state": "unknown"})
    service = RecoveryReview(SimpleNamespace(_recovery_attempt=runner))
    replies = []
    class Command(dict):
        error = ValueError
        def get(self, key, default=None):
            return dict.get(self, key, default)
        def respond_info(self, text):
            replies.append(text)

    service.cmd_RECOVERY_RESOLVE(Command(REQUEST="zz"))
    assert runner.record is None and service._recovery_resolution["state"] == "complete"
    runner.busy = True
    with pytest.raises(ValueError, match="Stop it first"):
        service.cmd_RECOVERY_RESOLVE(Command())


def test_review_without_a_saved_print_says_so(tmp_path):
    from wmp_plr_storage import RecoveryStorage

    material = SimpleNamespace(profile_path=str(tmp_path / "filament.ini"), session_id="current")
    storage = RecoveryStorage(material)
    material._recovery_runtime_path = storage._recovery_runtime_path
    material._recovery_read_bytes = storage._recovery_read_bytes
    service = RecoveryReview(material)
    class Request:
        sent = None
        def get_str(self, key, default=None):
            return default
        def send(self, value):
            Request.sent = value
        def error(self, text):
            return ValueError(text)

    with pytest.raises(ValueError, match="no saved print to continue"):
        service._handle_recovery_review(Request())
    (tmp_path / "wmp_recovery_checkpoint.json").write_bytes(b'{"file":{"path":"part.gcode"}}')
    service._handle_recovery_review(Request())
    assert Request.sent["selected_file"] == "part.gcode"
    assert Request.sent["request"]["file"] == "part.gcode"
