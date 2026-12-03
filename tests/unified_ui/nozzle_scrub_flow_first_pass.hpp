// Part of nozzle_scrub_flow.cpp (included there, one translation unit).
// First pass: prepare, heating, scrub, cancel, stale status, send failures and refused attempts.
namespace {

void prepare_defaults_to_brush_and_exact_text() {
 NozzleScrubFlow flow;
 Snapshot s;
 flow.open(4, false, kSession);
 auto v = view(flow);
 assert(v.state == ScrubState::Prepare && v.brush && flow.brush());
 assert(v.heading == "How will the nozzles be cleaned?");
 assert(v.confirm_visible && v.cancel_visible && !v.back_visible);
 assert(!v.confirm_enabled);  // No snapshot observed yet.
 assert(!flow.confirm(0));
 flow.observe(s.json(), 0);
 assert(view(flow).confirm_enabled);
 flow.select(false);
 assert(!view(flow).brush);
 flow.select(true);
 assert(view(flow).brush);
 flow.cancel(0);
 assert(view(flow).state == ScrubState::Idle);
 assert(drain(flow).empty());
 for (unsigned heads : {0u, 5u}) {
  flow.open(heads, false, kSession);
  assert(view(flow).state == ScrubState::Idle && !flow.confirm(0));
 }
}

void blob_choice_never_holds() {
 NozzleScrubFlow flow;
 Snapshot s;
 flow.open(4, true, kSession);
 flow.observe(s.json(), 0);
 flow.select(false);
 assert(flow.confirm(0));
 assert(!flow.brush());
 assert(view(flow).state == ScrubState::Idle);
 flow.offset_stage_reached(1);
 assert(!flow.hold() && drain(flow).empty());
 assert(flow.outcome() == ScrubOutcome::None);
 assert(view(flow).state == ScrubState::Idle);
}

void offsets_only_run_skips_return_prompt() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false);
 auto v = view(flow);
 assert(v.state == ScrubState::Mounting && v.head == 0);
 assert(v.heading == "Mounting head 1...");
 assert(v.cancel_visible && v.confirm_visible && !v.confirm_enabled);
 s.progress_phase = "homing";
 flow.observe(s.json(), 1);
 assert(view(flow).heading == "Homing printer...");
 assert(nozzle_scrub_current_step(view(flow)) == 0);
 assert(nozzle_scrub_panel_view(view(flow))["steps"][0]["state"] == "running");
 assert(nozzle_scrub_panel_view(view(flow))["steps"][1]["state"] == "pending");
 s.scrub_head = 0; s.scrub_phase = "mounting";
 flow.observe(s.json(), 2);
 assert(view(flow).heading == "Mounting head 1...");
 s.scrub_phase = "positioning";
 flow.observe(s.json(), 3);
 assert(view(flow).heading == "Positioning head 1...");
 assert(nozzle_scrub_current_step(view(flow)) == 1);
 assert(flow.hold());
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_HEAD T=0"}));
}

void combined_run_shows_return_prompt() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, true);
 auto v = view(flow);
 assert(v.state == ScrubState::ReturnPrompt && v.head == 0);
 assert(v.heading == "Ready to clean the nozzles." && v.body == "Press Confirm to start.");
 assert(v.cancel_visible && v.confirm_visible && v.confirm_enabled);
 assert(flow.hold());
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=1"}));
 assert(!flow.confirm(1));
 assert(view(flow).state == ScrubState::Mounting);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_SCRUB_HEAD T=0"}));
}

void head_sequence_commands() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false);
 std::vector<std::string> sent = drain(flow), expected = {"_WMP_SCRUB_HEAD T=0"};
 double now = 10;
 for (unsigned h = 0; h < 4; ++h) {
  s.scrub_head = int(h);
  s.scrub_phase = "mounting";
  flow.observe(s.json(), now);
  assert(view(flow).state == ScrubState::Mounting && view(flow).head == h);
  heat(flow, s, h, 100, now);
  assert(view(flow).state == ScrubState::Heating);
  if (h + 1 < 4) expected.push_back("_WMP_SCRUB_HEAT T=" + std::to_string(h + 1));
  heat(flow, s, h, 160, now);
  assert(view(flow).state == ScrubState::Scrub);
  expected.push_back("_WMP_SCRUB_ATTENTION VALUE=1");
  assert(!flow.confirm(now + 5));
  expected.push_back("_WMP_SCRUB_ATTENTION VALUE=0");
  expected.push_back("_WMP_SCRUB_COOL T=" + std::to_string(h));
  if (h + 1 < 4) {
   expected.push_back("_WMP_SCRUB_HEAD T=" + std::to_string(h + 1));
   assert(view(flow).state == ScrubState::Mounting && view(flow).head == h + 1);
   assert(flow.hold());
  }
  s.target[h] = 0;
  auto more = drain(flow);
  sent.insert(sent.end(), more.begin(), more.end());
  now += 20;
 }
 assert(sent == expected);
 assert(sent.back() == "_WMP_SCRUB_COOL T=3");
 assert(flow.outcome() == ScrubOutcome::Proceed);
 assert(view(flow).state == ScrubState::Calibrate);
 assert(!flow.hold());
 auto v = view(flow);
 assert(!v.confirm_visible && !v.cancel_visible && !v.back_visible);
}

void heating_shows_temperature() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false);
 drain(flow);
 heat(flow, s, 0, 127, 1);
 auto v = view(flow);
 assert(v.state == ScrubState::Heating);
 assert(v.heading == "Heating head 1...");
 assert(v.actual == 127 && v.target == 160);
 assert(v.cancel_visible && v.confirm_visible && !v.confirm_enabled);
 assert(!flow.confirm(2) && view(flow).state == ScrubState::Heating);
}

void scrub_at_157_5() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false);
 drain(flow);
 heat(flow, s, 0, 157, 1);
 assert(view(flow).state == ScrubState::Heating);
 Json raw = s.json();
 raw["heads"][0]["actual"] = 157.4;
 flow.observe(raw, 2);
 assert(view(flow).state == ScrubState::Heating);
 raw["heads"][0]["actual"] = 157.5;
 flow.observe(raw, 3);
 auto v = view(flow);
 assert(v.state == ScrubState::Scrub);
 assert(v.heading == "Scrub the nozzle on head 1");
 assert(v.body == "Brush the nozzle tip until it is clean, then press Confirm.");
 assert(v.note == "The nozzle is hot.");
 assert(v.cancel_visible && v.confirm_visible && v.confirm_enabled);
}

void timeout_after_600_seconds_cools_and_offers_reheat() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false);
 drain(flow);
 heat(flow, s, 0, 160, 5);
 drain(flow);
 // Head 2 reaches the scrub position at t=100.
 assert(!flow.confirm(50));
 drain(flow);
 heat(flow, s, 1, 160, 100);
 assert(view(flow).state == ScrubState::Scrub);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_HEAT T=2", "_WMP_SCRUB_ATTENTION VALUE=1"}));
 flow.observe(s.json(), 699.9);
 assert(view(flow).state == ScrubState::Scrub);
 // The clock alone ends the wait; stale status cannot keep heaters on.
 s.fresh = false;
 flow.observe(s.json(), 700);
 auto v = view(flow);
 assert(v.state == ScrubState::Cooled && v.head == 1);
 assert(v.heading == "Head 2 has cooled." && v.body == "Press Confirm to reheat.");
 assert(v.cancel_visible && v.confirm_visible && !v.confirm_enabled);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_COOL"}));
 s.fresh = true;
 s.target[1] = s.target[2] = 0;
 flow.observe(s.json(), 701);
 assert(view(flow).confirm_enabled && flow.hold());
 assert(!flow.confirm(702));
 assert(view(flow).state == ScrubState::Heating);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_SCRUB_HEAT T=1"}));
 // Status taken before the reheat applied still shows a cleared target.
 flow.observe(s.json(), 703);
 assert(view(flow).state == ScrubState::Heating);
 s.target[1] = 160;
 s.actual[1] = 140;
 flow.observe(s.json(), 710);
 assert(view(flow).state == ScrubState::Heating);
 s.actual[1] = 158;
 flow.observe(s.json(), 720);
 assert(view(flow).state == ScrubState::Scrub);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=1"}));
 // The timeout restarts with the new Scrub state.
 flow.observe(s.json(), 1319);
 assert(view(flow).state == ScrubState::Scrub);
 flow.observe(s.json(), 1320);
 assert(view(flow).state == ScrubState::Cooled);
}

void external_target_clear_during_heating_becomes_cooled() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false);
 drain(flow);
 heat(flow, s, 0, 90, 1);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_HEAT T=1"}));
 s.target[0] = 0;  // idle_timeout zeroes extruder targets.
 flow.observe(s.json(), 2);
 auto v = view(flow);
 assert(v.state == ScrubState::Cooled && v.heading == "Head 1 has cooled.");
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_COOL", "_WMP_SCRUB_ATTENTION VALUE=1"}));
 // Cleared before the head reached the scrub position: no preheat of the next head.
 NozzleScrubFlow early;
 Snapshot e;
 start(early, e, 4, false);
 drain(early);
 e.scrub_head = 0;
 e.scrub_phase = "heating";
 early.observe(e.json(), 1);
 assert(view(early).state == ScrubState::Cooled);
 assert(drain(early) == std::vector<std::string>({"_WMP_SCRUB_COOL", "_WMP_SCRUB_ATTENTION VALUE=1"}));
 // A cleared target in Scrub also cools.
 NozzleScrubFlow scrub;
 Snapshot c;
 start(scrub, c, 4, false);
 drain(scrub);
 heat(scrub, c, 0, 160, 1);
 drain(scrub);
 c.target[0] = 0;
 c.fresh = false;
 scrub.observe(c.json(), 2);
 assert(view(scrub).state == ScrubState::Scrub);  // Stale status is not evidence.
 c.fresh = true;
 scrub.observe(c.json(), 3);
 assert(view(scrub).state == ScrubState::Cooled);
 assert(drain(scrub) == std::vector<std::string>({"_WMP_SCRUB_COOL"}));
}

void double_confirm_queues_one_command() {
 NozzleScrubFlow flow;
 Snapshot s;
 s.heads = 4;
 flow.open(4, true, kSession);
 flow.observe(s.json(), 0);
 assert(flow.confirm(0));
 assert(!flow.confirm(0));
 flow.bind(kRequest);
 flow.offset_stage_reached(1);
 drain(flow);
 assert(!flow.confirm(2));
 assert(!flow.confirm(2));
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_SCRUB_HEAD T=0"}));
 heat(flow, s, 0, 160, 3);
 drain(flow);
 flow.confirm(4);
 flow.confirm(4);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_SCRUB_COOL T=0", "_WMP_SCRUB_HEAD T=1"}));
 heat(flow, s, 1, 160, 5);
 drain(flow);
 flow.observe(s.json(), 700);
 drain(flow);
 s.target[1] = 0;
 flow.observe(s.json(), 701);
 flow.confirm(702);
 flow.confirm(702);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_SCRUB_HEAT T=1"}));
 flow.cancel(703);
 flow.cancel(703);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_END"}));
}

void three_heads() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 3, false);
 std::vector<std::string> sent = drain(flow);
 for (unsigned h = 0; h < 3; ++h) {
  assert(view(flow).heads == 3);
  heat(flow, s, h, 160, 1 + h);
  flow.confirm(2 + h);
  auto more = drain(flow);
  sent.insert(sent.end(), more.begin(), more.end());
 }
 for (const auto& c : sent) assert(c.find("T=3") == std::string::npos);
 assert(sent.back() == "_WMP_SCRUB_COOL T=2");
 assert(view(flow).state == ScrubState::Calibrate && flow.outcome() == ScrubOutcome::Proceed);
 s.progress_head = 0;
 s.progress_phase = "mounting";
 flow.observe(s.json(), 10);
 auto v = view(flow);
 assert(v.heading == "Head 1 of 3" && v.body == "Mounting head 1...");
 s.progress_phase = "idle";
 s.progress_head = -1;
 flow.observe(s.json(), 11);
 assert(view(flow).heading == "Measuring head 1 of 3...");
}

void stale_status_disables_confirm() {
 NozzleScrubFlow flow;
 Snapshot s;
 s.fresh = false;
 flow.open(4, false, kSession);
 flow.observe(s.json(), 0);
 assert(!view(flow).confirm_enabled);
 assert(!flow.confirm(0));
 assert(view(flow).state == ScrubState::Prepare);
 s.fresh = true;
 flow.observe(s.json(), 1);
 assert(view(flow).confirm_enabled);
 s.fresh = false;
 flow.observe(s.json(), 2);
 assert(!view(flow).confirm_enabled && !flow.confirm(2));
 // Held states disable CONFIRM on stale status too.
 NozzleScrubFlow held;
 Snapshot h;
 start(held, h, 4, true);
 drain(held);
 h.fresh = false;
 held.observe(h.json(), 1);
 assert(!view(held).confirm_enabled);
 assert(!held.confirm(1) && view(held).state == ScrubState::ReturnPrompt);
 assert(drain(held).empty());
}

void session_change_while_held_releases_with_skip() {
 for (int stage = 0; stage < 5; ++stage) {
  NozzleScrubFlow flow;
  Snapshot s;
  start(flow, s, 4, stage == 0);
  drain(flow);
  if (stage >= 2) heat(flow, s, 0, 100, 1);
  if (stage >= 3) heat(flow, s, 0, 160, 2);
  if (stage == 4) flow.cancel(3);
  assert(flow.hold());
  Snapshot restarted = s;
  restarted.session = std::string(32, 'b');
  restarted.fresh = false;
  flow.observe(restarted.json(), 4);
  assert(flow.hold());  // Stale status is not evidence of a restart.
  restarted.fresh = true;
  restarted.scrub_phase = "idle";
  restarted.scrub_head = -1;
  flow.observe(restarted.json(), 5);
  auto v = view(flow);
  assert(v.state == ScrubState::Failed);
  assert(v.body == "Printer restarted. Calibration stopped.");
  assert(v.back_visible && !v.confirm_visible && !v.cancel_visible);
  assert(!flow.hold() && flow.outcome() == ScrubOutcome::Skip);
  assert(drain(flow).empty());
  flow.close();
  assert(view(flow).state == ScrubState::Idle && flow.outcome() == ScrubOutcome::None);
 }
 // A restart during the other checks also stops the scrub before it starts.
 NozzleScrubFlow flow;
 Snapshot s;
 flow.open(4, true, kSession);
 flow.observe(s.json(), 0);
 assert(flow.confirm(0));
 s.session = std::string(32, 'c');
 flow.observe(s.json(), 1);
 assert(view(flow).state == ScrubState::Failed && flow.outcome() == ScrubOutcome::Skip);
 flow.offset_stage_reached(2);
 assert(!flow.hold() && drain(flow).empty());
 // The session is bound when the run starts, not when Prepare opens.
 NozzleScrubFlow late;
 Snapshot l;
 l.session = std::string(32, 'd');
 late.open(4, false, kSession);
 late.observe(l.json(), 0);
 assert(late.confirm(0));
 late.bind(kRequest);
 late.offset_stage_reached(1);
 late.observe(l.json(), 2);
 assert(view(late).state == ScrubState::Mounting);
}

void cancel_mid_scrub_queues_end_and_skips() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false);
 drain(flow);
 heat(flow, s, 0, 160, 1);
 flow.confirm(2);
 drain(flow);
 heat(flow, s, 1, 160, 3);
 drain(flow);
 flow.cancel(4);
 auto v = view(flow);
 assert(v.state == ScrubState::Cancelling);
 assert(v.heading == "Cancelling...");
 assert(v.body == "Cooling and returning head 2 to its dock. Offsets are unchanged.");
 assert(!v.confirm_visible && !v.cancel_visible && !v.back_visible);
 assert(flow.outcome() == ScrubOutcome::Skip);
 assert(flow.hold());
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_SCRUB_END"}));
 flow.observe(s.json(), 5);
 assert(flow.hold());
 s.scrub_phase = "ended";
 s.scrub_head = -1;
 s.fresh = false;
 flow.observe(s.json(), 6);
 assert(flow.hold());
 s.fresh = true;
 flow.observe(s.json(), 7);
 assert(!flow.hold() && flow.outcome() == ScrubOutcome::Skip);
 assert(view(flow).state == ScrubState::Finished);
 assert(view(flow).heading == "Cancelling...");
 // Cancel during Mounting and on the return prompt also ends the scrub.
 for (bool combined : {false, true}) {
  NozzleScrubFlow other;
  Snapshot o;
  start(other, o, 4, combined);
  drain(other);
  other.cancel(1);
  assert(view(other).state == ScrubState::Cancelling && view(other).head == 0);
  auto sent = drain(other);
  assert(sent.back() == "_WMP_SCRUB_END");
  assert(sent.size() == (combined ? 2u : 1u));
  o.scrub_phase = "failed";
  o.scrub_error = "Park failed.";
  other.observe(o.json(), 2);
  assert(!other.hold() && other.outcome() == ScrubOutcome::Skip);
  assert(view(other).state == ScrubState::Failed && view(other).body == "Park failed.");
 }
 // Cancel is not offered in Calibrate.
 NozzleScrubFlow done;
 Snapshot d;
 start(done, d, 1, false);
 drain(done);
 heat(done, d, 0, 160, 1);
 done.confirm(2);
 drain(done);
 done.cancel(3);
 assert(view(done).state == ScrubState::Calibrate && done.outcome() == ScrubOutcome::Proceed && drain(done).empty());
}

const char* const kStopped = "Calibration stopped. Check the printer before trying again.";
const char* const kStatusLost = "Printer status was lost. Calibration stopped.";

void backend_failure_shows_one_sentence_and_back() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false);
 drain(flow);
 heat(flow, s, 0, 160, 1);
 flow.confirm(2);
 assert(flow.hold());
 s.scrub_head = 1;
 s.scrub_phase = "failed";
 s.scrub_error = "Head 2 did not mount.";
 s.failed = "Command failed: _WMP_SCRUB_HEAD";
 flow.observe(s.json(), 3);
 auto v = view(flow);
 assert(v.state == ScrubState::Failed && v.body == "Head 2 did not mount.");
 assert(v.back_visible && !v.confirm_visible && !v.cancel_visible);
 assert(flow.outcome() == ScrubOutcome::Skip && !flow.hold());
 assert(drain(flow).empty());  // Nothing more is sent to a failed attempt.
 // The raw calibration failure text is never shown: it names commands.
 NozzleScrubFlow other;
 Snapshot o;
 start(other, o, 4, true);
 drain(other);
 o.failed = "Command failed: _WMP_SCRUB_ATTENTION VALUE=1";
 other.observe(o.json(), 1);
 assert(view(other).state == ScrubState::Failed && view(other).body == kStopped);
 assert(other.outcome() == ScrubOutcome::Skip && !other.hold());
 // The same holds when the scrub reports a failure without a sentence.
 NozzleScrubFlow bare;
 Snapshot b;
 start(bare, b, 4, false);
 drain(bare);
 b.scrub_phase = "failed";
 b.failed = "Calibration stage was missing, repeated, or out of order: SEQUENCE=4; expected 3";
 bare.observe(b.json(), 1);
 assert(view(bare).state == ScrubState::Failed && view(bare).body == kStopped);
 // A scrub sentence is shown whatever phase the scrub reports with it.
 NozzleScrubFlow parked;
 Snapshot k;
 start(parked, k, 4, false);
 drain(parked);
 parked.cancel(1);
 drain(parked);
 k.scrub_error = "The head could not be returned to its dock.";
 k.failed = "PARK_CURRENT_TOOL failed";
 parked.observe(k.json(), 2);
 assert(view(parked).state == ScrubState::Failed && view(parked).body == "The head could not be returned to its dock.");
}

// A failure latched after the scrub completed ends the offset stage: the
// remaining probing sends and the park are withheld, the screen is unchanged.
void failure_during_probing_skips_the_rest() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 2, true);
 drain(flow);
 flow.confirm(1);
 for (unsigned h = 0; h < 2; ++h) {
  heat(flow, s, h, 160, 2 + h);
  flow.confirm(3 + h);
 }
 drain(flow);
 assert(view(flow).state == ScrubState::Calibrate && flow.outcome() == ScrubOutcome::Proceed);
 s.progress_head = 0;
 s.progress_phase = "position";
 flow.observe(s.json(), 10);
 assert(flow.outcome() == ScrubOutcome::Proceed);
 // The backend resets progress when it latches the failure.
 s.progress_head = -1;
 s.progress_phase = "idle";
 s.failed = "Calibration head changed or tool change failed: fail_flag=-2";
 Json stale = s.json();
 stale["fresh"] = false;
 flow.observe(stale, 11);
 assert(flow.outcome() == ScrubOutcome::Proceed);  // stale status decides nothing
 flow.observe(s.json(), 12);
 assert(flow.outcome() == ScrubOutcome::Skip && view(flow).state == ScrubState::Calibrate);
 assert(!flow.hold() && drain(flow).empty());
 // Without a failure the outcome never changes.
 NozzleScrubFlow clean;
 Snapshot c;
 start(clean, c, 1, false);
 drain(clean);
 heat(clean, c, 0, 160, 1);
 clean.confirm(2);
 drain(clean);
 for (const char* phase : {"mounting", "position", "height", "docking", "idle"}) {
  c.progress_head = 0;
  c.progress_phase = phase;
  clean.observe(c.json(), 3);
  assert(clean.outcome() == ScrubOutcome::Proceed);
 }
}

void calibrate_progress_text() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false);
 drain(flow);
 for (unsigned h = 0; h < 4; ++h) {
  heat(flow, s, h, 160, 1 + h);
  flow.confirm(2 + h);
 }
 drain(flow);
 auto v = view(flow);
 assert(v.state == ScrubState::Calibrate);
 assert(v.heading == "Measuring nozzle offsets..." && v.body.empty());
 assert(v.note == "Keep the door closed.");
 struct Case { int head; const char *phase, *heading, *body; };
 for (const auto& c : {Case{-1, "homing", "Homing...", ""},
                       Case{1, "mounting", "Head 2 of 4", "Mounting head 2..."},
                       Case{1, "position", "Head 2 of 4", "Measuring nozzle position..."},
                       Case{2, "height", "Head 3 of 4", "Measuring nozzle height..."},
                       Case{3, "docking", "Returning head 4 to its dock...", ""},
                       Case{-1, "idle", "Measuring head 4 of 4...", ""}}) {
  s.progress_head = c.head;
  s.progress_phase = c.phase;
  flow.observe(s.json(), 20);
  v = view(flow);
  assert(v.heading == c.heading && v.body == c.body);
  assert(v.note == "Keep the door closed.");
  assert(!v.confirm_visible && !v.cancel_visible && !v.back_visible);
 }
 Json raw = s.json();
 raw["calibration_progress"] = {{"phase", "unavailable"}};
 flow.observe(raw, 21);
 assert(view(flow).heading == "Measuring head 4 of 4...");
 assert(!flow.hold());
}

void assert_failed_with(const NozzleScrubFlow& flow, const std::string& body) {
 const auto v = view(flow);
 assert(v.state == ScrubState::Failed && v.body == body && v.back_visible);
 assert(!v.confirm_visible && !v.cancel_visible);
 assert(!flow.hold() && flow.outcome() == ScrubOutcome::Skip);
}

void cancelling_times_out_after_60_seconds_stale() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false, 10);
 drain(flow);
 flow.cancel(20);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_END"}));
 s.fresh = false;
 flow.observe(s.json(), 79.9);
 assert(view(flow).state == ScrubState::Cancelling && flow.hold());
 flow.observe(s.json(), 80);
 assert_failed_with(flow, kStatusLost);
 assert(drain(flow).empty());
}

// The backend refused END cleanly: status stays fresh and never reports ended.
void cancelling_times_out_after_refused_end() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, true, 0);
 drain(flow);
 flow.cancel(5);  // from the return prompt
 drain(flow);
 for (double now = 6; now < 65; now += 1) {
  flow.observe(s.json(), now);
  assert(view(flow).state == ScrubState::Cancelling && flow.hold());
 }
 flow.observe(s.json(), 65);
 assert_failed_with(flow, kStopped);
 // An END that is reported in time still finishes the cancel.
 NozzleScrubFlow ended;
 Snapshot e;
 start(ended, e, 4, false, 0);
 ended.cancel(5);
 drain(ended);
 e.scrub_phase = "ended";
 ended.observe(e.json(), 64);
 assert(view(ended).state == ScrubState::Finished && !ended.hold());
 ended.observe(e.json(), 500);
 assert(view(ended).state == ScrubState::Finished);
}

void stale_status_for_120_seconds_cancels_then_fails() {
 for (const bool heating : {false, true}) {
  NozzleScrubFlow flow;
  Snapshot s;
  start(flow, s, 4, false, 0);
  if (heating) {
   heat(flow, s, 0, 100, 1);
   assert(view(flow).state == ScrubState::Heating);
  } else {
   flow.observe(s.json(), 1);
   assert(view(flow).state == ScrubState::Mounting);
  }
  drain(flow);
  s.fresh = false;
  flow.observe(s.json(), 10);  // stale from here
  flow.observe(s.json(), 129.9);
  assert(view(flow).state == (heating ? ScrubState::Heating : ScrubState::Mounting) && flow.hold());
  assert(drain(flow).empty());
  flow.observe(s.json(), 130);
  assert(view(flow).state == ScrubState::Cancelling && flow.hold() && flow.outcome() == ScrubOutcome::Skip);
  assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_END"}));
  flow.observe(s.json(), 189.9);
  assert(view(flow).state == ScrubState::Cancelling);
  flow.observe(s.json(), 190);
  assert_failed_with(flow, kStatusLost);
 }
 // The same bound applies to the return prompt, Scrub and Cooled.
 NozzleScrubFlow prompt;
 Snapshot p;
 start(prompt, p, 4, true, 0);
 drain(prompt);
 p.fresh = false;
 prompt.observe(p.json(), 0);
 prompt.observe(p.json(), 120);
 const auto sent = drain(prompt);
 assert(view(prompt).state == ScrubState::Cancelling && sent.back() == "_WMP_SCRUB_END");
}

void fresh_status_resets_stale_timer() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false, 0);
 drain(flow);
 s.fresh = false;
 flow.observe(s.json(), 0);
 flow.observe(s.json(), 119);
 s.fresh = true;
 flow.observe(s.json(), 119.5);
 s.fresh = false;
 flow.observe(s.json(), 120);  // a new stale period starts here
 flow.observe(s.json(), 239.9);
 assert(view(flow).state == ScrubState::Mounting && drain(flow).empty());
 flow.observe(s.json(), 240);
 assert(view(flow).state == ScrubState::Cancelling);
}

// The backend clears the previous attempt's status only when it admits the new
// attempt's first command. Until then the snapshot is not about this run.
void stale_failed_status_from_previous_attempt_is_ignored() {
 for (const bool combined : {false, true}) {
  NozzleScrubFlow flow;
  Snapshot s;
  s.request = s.attempt_request = kOldRequest;
  s.scrub_head = 2;
  s.scrub_phase = "failed";
  s.scrub_error = "Head 3 did not mount.";
  s.failed = "Command failed: _WMP_SCRUB_HEAD T=2";
  start(flow, s, 4, combined, 0);
  if (combined) {
   drain(flow);
   flow.observe(s.json(), 0.5);
   assert(view(flow).state == ScrubState::ReturnPrompt && view(flow).confirm_enabled);
   assert(!flow.confirm(0.6));
  }
  std::string command;
  while (flow.next_command(command) && command != "_WMP_SCRUB_HEAD T=0") {}
  assert(command == "_WMP_SCRUB_HEAD T=0");
  for (double now = 1; now < 5; now += 0.5) {
   flow.observe(s.json(), now);
   assert(view(flow).state == ScrubState::Mounting && view(flow).heading == "Mounting head 1...");
   assert(flow.hold() && flow.outcome() == ScrubOutcome::None && drain(flow).empty());
  }
  // The previous attempt's heating report and heater target do not advance the flow.
  Snapshot heating = s;
  heating.failed.clear();
  heating.scrub_head = 0;
  heating.scrub_phase = "heating";
  heating.target[0] = 160;
  heating.actual[0] = 160;
  flow.observe(heating.json(), 5);
  assert(view(flow).state == ScrubState::Mounting && drain(flow).empty());
  // The backend admits this run: its status takes over and the flow proceeds.
  Snapshot own;
  own.heads = 4;
  flow.observe(own.json(), 6);
  assert(view(flow).state == ScrubState::Mounting && flow.hold());
  heat(flow, own, 0, 100, 7);
  assert(view(flow).state == ScrubState::Heating);
  heat(flow, own, 0, 160, 8);
  assert(view(flow).state == ScrubState::Scrub && flow.outcome() == ScrubOutcome::None);
 }
 // The latch string alone, without this run's attempt, is not a failure.
 NozzleScrubFlow latch;
 Snapshot l;
 start(latch, l, 4, false, 0);
 drain(latch);
 Json raw = l.json();
 raw["calibration_failed"] = "Command failed: G28";
 latch.observe(raw, 1);
 assert(view(latch).state == ScrubState::Mounting && latch.hold());
 // Nor is another request's failed attempt, during the scrub or during probing.
 l.failed = "Command failed: G28";
 l.attempt_request = kOldRequest;
 latch.observe(l.json(), 2);
 assert(view(latch).state == ScrubState::Mounting && latch.hold());
 NozzleScrubFlow probing;
 Snapshot p;
 start(probing, p, 1, false, 0);
 drain(probing);
 heat(probing, p, 0, 160, 1);
 probing.confirm(2);
 drain(probing);
 assert(view(probing).state == ScrubState::Calibrate);
 p.failed = "Command failed: RAPID_MODE T=0";
 p.attempt_request = kOldRequest;
 probing.observe(p.json(), 3);
 assert(probing.outcome() == ScrubOutcome::Proceed);
 // Progress published for another request is not shown.
 p.failed.clear();
 p.request = kOldRequest;
 p.progress_head = 0;
 p.progress_phase = "height";
 probing.observe(p.json(), 4);
 assert(view(probing).heading == "Measuring nozzle offsets...");
 p.request = kRequest;
 probing.observe(p.json(), 5);
 assert(view(probing).heading == "Head 1 of 1" && view(probing).body == "Measuring nozzle height...");
}

// A cancel right at the offset stage must not take the previous attempt's
// "ended" for its own.
void stale_ended_status_from_previous_attempt_is_ignored() {
 NozzleScrubFlow flow;
 Snapshot s;
 s.request = s.attempt_request = kOldRequest;
 s.scrub_phase = "ended";
 start(flow, s, 4, false, 0);
 drain(flow);
 flow.cancel(1);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_END"}));
 for (double now = 2; now < 10; now += 1) {
  flow.observe(s.json(), now);
  assert(view(flow).state == ScrubState::Cancelling && flow.hold());
 }
 s.request = kRequest;
 s.scrub_phase = "idle";
 flow.observe(s.json(), 10);
 assert(view(flow).state == ScrubState::Cancelling && flow.hold());
 s.scrub_phase = "ended";
 flow.observe(s.json(), 11);
 assert(view(flow).state == ScrubState::Finished && !flow.hold() && flow.outcome() == ScrubOutcome::Skip);
}

void status_for_bound_request_fails_normally() {
 // Scrub failure of this run, reported with its sentence.
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false, 0);
 drain(flow);
 s.scrub_head = 0;
 s.scrub_phase = "failed";
 s.scrub_error = "Head 1 did not mount.";
 s.failed = "Command failed: _WMP_SCRUB_HEAD T=0";
 flow.observe(s.json(), 1);
 assert(view(flow).state == ScrubState::Failed && view(flow).body == "Head 1 did not mount.");
 assert(!flow.hold() && flow.outcome() == ScrubOutcome::Skip);
 // The scrub phase alone, before the attempt reports the failure.
 NozzleScrubFlow phase;
 Snapshot p;
 start(phase, p, 4, false, 0);
 drain(phase);
 p.scrub_phase = "failed";
 p.scrub_error = "Head 1 could not be heated.";
 phase.observe(p.json(), 1);
 assert(view(phase).state == ScrubState::Failed && view(phase).body == "Head 1 could not be heated.");
 // This run's attempt failed on a command that is not a scrub command (the
 // homing): the scrub status still belongs to the previous attempt, whose
 // sentence is not shown.
 NozzleScrubFlow homing;
 Snapshot h;
 h.request = kOldRequest;
 h.scrub_phase = "failed";
 h.scrub_error = "Head 3 did not mount.";
 start(homing, h, 4, false, 0);
 drain(homing);
 h.failed = "Command failed: G28";
 homing.observe(h.json(), 1);
 assert(view(homing).state == ScrubState::Failed);
 assert(view(homing).body == "Calibration stopped. Check the printer before trying again.");
 // An unbound flow trusts no status.
 NozzleScrubFlow unbound;
 Snapshot u;
 u.request = u.attempt_request = "";
 u.heads = 4;
 unbound.open(4, false, kSession);
 unbound.observe(u.json(), 0);
 assert(unbound.confirm(0));
 unbound.offset_stage_reached(0);
 drain(unbound);
 u.scrub_phase = "failed";
 u.failed = "Command failed";
 unbound.observe(u.json(), 1);
 assert(view(unbound).state == ScrubState::Mounting);
}

// The backend never admits the run: status is fresh but never about it.
void never_admitted_run_cancels_after_120_seconds() {
 for (const bool combined : {false, true}) {
  NozzleScrubFlow flow;
  Snapshot s;
  s.request = s.attempt_request = combined ? std::string() : kOldRequest;
  start(flow, s, 4, combined, 10);
  drain(flow);
  for (double now = 11; now < 130; now += 1) {
   flow.observe(s.json(), now);
   assert(view(flow).state == (combined ? ScrubState::ReturnPrompt : ScrubState::Mounting) && flow.hold());
  }
  flow.observe(s.json(), 129.9);
  assert(flow.hold() && flow.outcome() == ScrubOutcome::None && drain(flow).empty());
  flow.observe(s.json(), 130);
  assert(view(flow).state == ScrubState::Cancelling && flow.hold() && flow.outcome() == ScrubOutcome::Skip);
  assert(drain(flow).back() == "_WMP_SCRUB_END");
  // END is refused as well; the idle bound of Cancelling releases the worker.
  flow.observe(s.json(), 189.9);
  assert(view(flow).state == ScrubState::Cancelling);
  flow.observe(s.json(), 190);
  assert_failed_with(flow, kStopped);
 }
 // One snapshot for the bound request is enough: the bound no longer applies.
 NozzleScrubFlow seen;
 Snapshot n;
 n.request = kOldRequest;
 start(seen, n, 4, false, 0);
 drain(seen);
 seen.observe(n.json(), 60);
 n.request = kRequest;
 seen.observe(n.json(), 119);
 n.request = kOldRequest;
 seen.observe(n.json(), 500);
 assert(view(seen).state == ScrubState::Mounting && seen.hold());
 // Seen during the earlier stages of a combined run.
 NozzleScrubFlow early;
 Snapshot e;
 e.heads = 4;
 early.open(4, true, kSession);
 early.observe(e.json(), 0);
 assert(early.confirm(0));
 early.bind(kRequest);
 early.observe(e.json(), 1);
 e.request = kOldRequest;
 early.offset_stage_reached(900);
 early.observe(e.json(), 1100);
 assert(view(early).state == ScrubState::ReturnPrompt && early.hold());
}

// END waits in Klipper behind the homing and the mount already handed out.
void cancelling_bound_pauses_while_backend_is_executing() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false, 0);
 drain(flow);
 flow.cancel(10);
 drain(flow);
 s.active = true;
 for (double now = 11; now <= 200; now += 1) {
  flow.observe(s.json(), now);
  assert(view(flow).state == ScrubState::Cancelling && flow.hold());
 }
 // Idle from 200: the bound counts from here, and does not start over.
 s.active = false;
 flow.observe(s.json(), 230);  // 30 s idle
 s.active = true;
 flow.observe(s.json(), 240);  // executing again: paused, not reset
 flow.observe(s.json(), 250);
 s.active = false;
 flow.observe(s.json(), 279);  // 59 s idle
 assert(view(flow).state == ScrubState::Cancelling && flow.hold());
 flow.observe(s.json(), 280);  // 60 s idle
 assert_failed_with(flow, kStopped);
 // Stale status counts whatever it last said about the backend.
 NozzleScrubFlow stale;
 Snapshot t;
 start(stale, t, 4, false, 0);
 drain(stale);
 stale.cancel(10);
 drain(stale);
 t.active = true;
 stale.observe(t.json(), 20);
 t.fresh = false;
 stale.observe(t.json(), 79);
 assert(view(stale).state == ScrubState::Cancelling);
 stale.observe(t.json(), 80);
 assert_failed_with(stale, kStatusLost);
 // The end reported while the backend was executing finishes the cancel.
 NozzleScrubFlow ended;
 Snapshot e;
 start(ended, e, 4, false, 0);
 drain(ended);
 ended.cancel(10);
 drain(ended);
 e.active = true;
 ended.observe(e.json(), 150);
 e.active = false;
 e.scrub_phase = "ended";
 ended.observe(e.json(), 151);
 assert(view(ended).state == ScrubState::Finished && !ended.hold());
}

void cancelling_absolute_cap_after_300_seconds() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false, 0);
 drain(flow);
 flow.cancel(10);
 drain(flow);
 s.active = true;
 for (double now = 11; now < 310; now += 1) {
  flow.observe(s.json(), now);
  assert(view(flow).state == ScrubState::Cancelling && flow.hold());
 }
 flow.observe(s.json(), 309.9);
 assert(view(flow).state == ScrubState::Cancelling && flow.hold());
 flow.observe(s.json(), 310);
 assert_failed_with(flow, kStopped);
 assert(view(flow).note == "The nozzle may still be hot.");
 // A send failure restarts both bounds.
 NozzleScrubFlow resent;
 Snapshot r;
 start(resent, r, 4, false, 0);
 drain(resent);
 heat(resent, r, 0, 160, 1);
 drain(resent);
 resent.cancel(10);
 std::string command;
 assert(resent.next_command(command) && command == "_WMP_SCRUB_ATTENTION VALUE=0");
 r.active = true;
 resent.observe(r.json(), 100);
 resent.send_failed(command, 100);
 resent.observe(r.json(), 399.9);
 assert(view(resent).state == ScrubState::Cancelling);
 resent.observe(r.json(), 400);
 assert(view(resent).state == ScrubState::Failed);
}

const char* const kHot = "The nozzle may still be hot.";
const std::vector<std::string> kOnlyEnd = {"_WMP_SCRUB_END"};

// Path A: after the last CONFIRM nothing holds the worker, but ATTENTION and
// COOL are still queued. A failed send must end the scrub, not start probing.
void send_failure_after_last_confirm_sends_end_and_skips() {
 for (const char* failing : {"_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_SCRUB_COOL T=0"}) {
  NozzleScrubFlow flow;
  Snapshot s;
  start(flow, s, 1, false, 0);
  drain(flow);
  heat(flow, s, 0, 160, 1);
  drain(flow);
  assert(!flow.confirm(2) && view(flow).state == ScrubState::Calibrate && flow.outcome() == ScrubOutcome::Proceed);
  std::string command;
  do assert(flow.next_command(command)); while (command != failing);
  flow.send_failed(command, 3);
  assert(view(flow).state == ScrubState::Cancelling && flow.outcome() == ScrubOutcome::Skip && flow.hold());
  assert(drain(flow) == kOnlyEnd);
  assert(flow.hold());  // until the backend reports the end, or the bound
  flow.observe(s.json(), 62.9);
  assert(view(flow).state == ScrubState::Cancelling);
  s.scrub_phase = "ended";
  flow.observe(s.json(), 62.95);
  assert(view(flow).state == ScrubState::Finished && !flow.hold() && flow.outcome() == ScrubOutcome::Skip);
 }
 // Without the end being reported the 60 s bound runs from the failure.
 NozzleScrubFlow late;
 Snapshot l;
 start(late, l, 1, false, 0);
 drain(late);
 heat(late, l, 0, 160, 1);
 drain(late);
 late.confirm(2);
 std::string command;
 assert(late.next_command(command));
 late.send_failed(command, 100);
 drain(late);
 late.observe(l.json(), 159.9);
 assert(view(late).state == ScrubState::Cancelling);
 late.observe(l.json(), 160);
 assert(view(late).state == ScrubState::Failed && view(late).note == kHot && !late.hold());
}

// Path B: attention is on (Scrub). The failure queues END alone, with no
// ATTENTION command ahead of it, also when a cancel was already under way.
void send_failure_with_attention_on_sends_only_end() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false, 0);
 drain(flow);
 heat(flow, s, 0, 160, 1);
 assert(view(flow).state == ScrubState::Scrub);
 std::string command;
 assert(flow.next_command(command) && command == "_WMP_SCRUB_HEAT T=1");
 flow.send_failed(command, 2);
 assert(view(flow).state == ScrubState::Cancelling && flow.outcome() == ScrubOutcome::Skip);
 assert(drain(flow) == kOnlyEnd);
 // The user cancels in Scrub; the ATTENTION send that precedes END fails.
 NozzleScrubFlow cancelled;
 Snapshot c;
 start(cancelled, c, 4, false, 0);
 drain(cancelled);
 heat(cancelled, c, 0, 160, 1);
 drain(cancelled);
 cancelled.cancel(2);
 assert(cancelled.next_command(command) && command == "_WMP_SCRUB_ATTENTION VALUE=0");
 cancelled.send_failed(command, 30);
 assert(view(cancelled).state == ScrubState::Cancelling && drain(cancelled) == kOnlyEnd);
 // The bound restarts at the failure.
 cancelled.observe(c.json(), 89.9);
 assert(view(cancelled).state == ScrubState::Cancelling);
 cancelled.observe(c.json(), 90);
 assert(view(cancelled).state == ScrubState::Failed);
 // From the return prompt as well.
 NozzleScrubFlow prompt;
 Snapshot p;
 start(prompt, p, 4, true, 0);
 assert(prompt.next_command(command) && command == "_WMP_SCRUB_ATTENTION VALUE=1");
 prompt.send_failed(command, 1);
 assert(view(prompt).state == ScrubState::Cancelling && drain(prompt) == kOnlyEnd);
}

void second_send_failure_on_end_fails_with_hot_note() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false, 0);
 heat(flow, s, 0, 100, 1);
 std::string command;
 assert(flow.next_command(command) && command == "_WMP_SCRUB_HEAD T=0");
 flow.send_failed(command, 2);
 assert(flow.next_command(command) && command == "_WMP_SCRUB_END");
 flow.send_failed(command, 3);
 const auto v = view(flow);
 assert(v.state == ScrubState::Failed && v.body == kStopped && v.note == kHot && v.back_visible);
 assert(!flow.hold() && flow.outcome() == ScrubOutcome::Skip && drain(flow).empty());
 // Later failures change nothing.
 flow.send_failed("_WMP_SCRUB_COOL", 4);
 assert(view(flow).state == ScrubState::Failed && drain(flow).empty());
 // Other failures after the scrub started carry the note too.
 NozzleScrubFlow restarted;
 Snapshot r;
 start(restarted, r, 4, false, 0);
 drain(restarted);
 r.session = std::string(32, 'b');
 restarted.observe(r.json(), 1);
 assert(view(restarted).state == ScrubState::Failed && view(restarted).note == kHot);
}

// CONFIRM on head 1 of 2 queues ATTENTION, COOL and the mount of head 2.
void send_failure_never_mounts_next_head() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 2, false, 0);
 drain(flow);
 heat(flow, s, 0, 160, 1);
 drain(flow);
 flow.confirm(2);
 std::string command;
 assert(flow.next_command(command) && command == "_WMP_SCRUB_ATTENTION VALUE=0");
 flow.send_failed(command, 3);
 assert(view(flow).state == ScrubState::Cancelling && drain(flow) == kOnlyEnd);
}

void user_cancel_drops_queued_head_and_heat() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false, 0);
 drain(flow);
 heat(flow, s, 0, 160, 1);  // queues the preheat of head 2 and the attention signal
 flow.cancel(2);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=1", "_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_SCRUB_END"}));
 // CONFIRM then CANCEL before the worker sent anything: cool, but no mount.
 NozzleScrubFlow next;
 Snapshot n;
 start(next, n, 4, false, 0);
 drain(next);
 heat(next, n, 0, 160, 1);
 drain(next);
 next.confirm(2);
 next.cancel(3);
 assert(drain(next) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_SCRUB_COOL T=0", "_WMP_SCRUB_END"}));
 // Cancel right at the offset stage: the first mount is not sent.
 NozzleScrubFlow first;
 Snapshot f;
 start(first, f, 4, false, 0);
 first.cancel(1);
 assert(drain(first) == kOnlyEnd);
}

void failed_note_absent_before_scrub_started() {
 // Session change during the stock checks: no scrub command was handed out.
 NozzleScrubFlow flow;
 Snapshot s;
 s.heads = 4;
 flow.open(4, true, kSession);
 flow.observe(s.json(), 0);
 assert(flow.confirm(0));
 s.session = std::string(32, 'b');
 flow.observe(s.json(), 1);
 assert(view(flow).state == ScrubState::Failed && view(flow).note.empty());
 // Backend failure reported before the queued mount left the flow.
 NozzleScrubFlow early;
 Snapshot e;
 start(early, e, 4, false, 0);
 e.failed = "Homing failed.";
 early.observe(e.json(), 1);
 assert(view(early).state == ScrubState::Failed && view(early).note.empty());
 // A cancel the backend confirmed is not a failure and shows no note.
 NozzleScrubFlow ended;
 Snapshot d;
 start(ended, d, 4, false, 0);
 drain(ended);
 ended.cancel(1);
 drain(ended);
 d.scrub_phase = "ended";
 ended.observe(d.json(), 2);
 assert(view(ended).state == ScrubState::Finished && view(ended).note.empty());
}

const char* const kNotStarted = "Calibration did not start.";

// The backend refused the run's first command before admitting the attempt:
// scrub status still belongs to an earlier attempt, or to none.
void refused_attempt_with_foreign_scrub_status_stops() {
 for (const bool combined : {false, true}) {
  for (const std::string& foreign : {kOldRequest, std::string()}) {
   NozzleScrubFlow flow;
   Snapshot s;
   s.request = foreign;
   start(flow, s, 4, combined, 10);
   std::string command;
   assert(flow.next_command(command));  // a scrub command was handed out
   const auto held = combined ? ScrubState::ReturnPrompt : ScrubState::Mounting;
   flow.observe(s.json(), 11);
   assert(view(flow).state == held && flow.hold() && flow.outcome() == ScrubOutcome::None);
   if (combined) {
    assert(!flow.confirm(11));  // queues the mount, which is never sent
    assert(flow.hold());
   }
   // A refusal of another attempt is not about this run.
   s.attempt_request = kOldRequest;
   s.refused = "Printer must be idle before calibration";
   flow.observe(s.json(), 12);
   assert(flow.hold() && flow.outcome() == ScrubOutcome::None);
   // Stale status decides nothing.
   s.attempt_request = kRequest;
   Json stale = s.json();
   stale["fresh"] = false;
   flow.observe(stale, 13);
   assert(flow.hold() && flow.outcome() == ScrubOutcome::None);
   flow.observe(s.json(), 14);
   const auto v = view(flow);
   assert(v.state == ScrubState::Failed && v.heading.empty() && v.body == kNotStarted);
   assert(v.note.empty());  // nothing was heated
   assert(v.back_visible && !v.confirm_visible && !v.cancel_visible);
   assert(flow.outcome() == ScrubOutcome::Skip && !flow.hold());
   assert(drain(flow).empty());  // the queue was cleared
  }
 }
}

// The admission-time cool-down failed: scrub status is for this run and idle,
// and the attempt is refused. A heater the previous scrub turned on could not
// be switched off, so the caution is shown.
void refused_attempt_with_own_scrub_status_stops_with_hot_note() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 4, false, 0);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_HEAD T=0"}));
 flow.observe(s.json(), 1);
 assert(view(flow).state == ScrubState::Mounting && flow.hold());
 s.refused = "Heater extruder could not be cooled";
 // Status is fresh and for this run, so no time bound would end the hold.
 flow.observe(s.json(), 2);
 const auto v = view(flow);
 assert(v.state == ScrubState::Failed && v.heading.empty() && v.body == kNotStarted && v.note == kHot);
 assert(v.back_visible && !v.confirm_visible && !v.cancel_visible);
 assert(flow.outcome() == ScrubOutcome::Skip && !flow.hold() && drain(flow).empty());
 // A refusal seen after the scrub ran for this request shows the note too.
 NozzleScrubFlow ran;
 Snapshot r;
 start(ran, r, 4, false, 0);
 drain(ran);
 heat(ran, r, 0, 100, 1);
 assert(view(ran).state == ScrubState::Heating);
 r.refused = "Calibration attempt is already stopped";
 ran.observe(r.json(), 2);
 assert(view(ran).state == ScrubState::Failed && view(ran).body == kNotStarted && view(ran).note == kHot);
 assert(ran.outcome() == ScrubOutcome::Skip && !ran.hold() && drain(ran).empty());
 // ... also when the scrub status has returned to idle by then.
 NozzleScrubFlow earlier;
 Snapshot e;
 start(earlier, e, 4, false, 0);
 drain(earlier);
 heat(earlier, e, 0, 100, 1);
 e.scrub_head = -1;
 e.scrub_phase = "idle";
 e.refused = "Calibration attempt is already stopped";
 earlier.observe(e.json(), 2);
 assert(view(earlier).state == ScrubState::Failed && view(earlier).note == kHot);
 // A failed attempt with idle scrub status keeps the note as before.
 NozzleScrubFlow failed;
 Snapshot f;
 start(failed, f, 4, false, 0);
 drain(failed);
 f.failed = "Homing failed.";
 failed.observe(f.json(), 1);
 assert(view(failed).state == ScrubState::Failed && view(failed).body == kStopped && view(failed).note == kHot);
 // The note does not depend on a command having been handed out: status for
 // this request, in any phase, is enough.
 for (const char* phase : {"idle", "mounting"}) {
  NozzleScrubFlow unsent;
  Snapshot u;
  start(unsent, u, 4, false, 0);
  u.scrub_phase = phase;
  u.refused = "Calibration attempt is already stopped";
  unsent.observe(u.json(), 1);
  assert(view(unsent).state == ScrubState::Failed && view(unsent).note == kHot && drain(unsent).empty());
 }
 // Own status seen in an earlier snapshot counts when the refusal arrives
 // with status that is no longer for this request.
 NozzleScrubFlow before;
 Snapshot b;
 start(before, b, 4, false, 0);
 before.observe(b.json(), 1);
 b.request = kOldRequest;
 b.refused = "Calibration attempt is already stopped";
 before.observe(b.json(), 2);
 assert(view(before).state == ScrubState::Failed && view(before).body == kNotStarted && view(before).note == kHot);
 // A scrub sentence is shown in place of the fixed one.
 NozzleScrubFlow sentence;
 Snapshot t;
 start(sentence, t, 4, false, 0);
 drain(sentence);
 t.scrub_phase = "failed";
 t.scrub_error = "Head 1 did not mount.";
 t.refused = "Calibration attempt is already stopped";
 sentence.observe(t.json(), 1);
 assert(view(sentence).state == ScrubState::Failed && view(sentence).body == "Head 1 did not mount." && view(sentence).note == kHot);
}

// Refused before anything ran for this request: no scrub status for it was
// ever seen, so no heater of this run or of its admission can be on.
void refused_attempt_without_own_scrub_status_stops_without_hot_note() {
 for (const std::string& foreign : {kOldRequest, std::string()}) {
  NozzleScrubFlow flow;
  Snapshot s;
  s.request = foreign;
  start(flow, s, 4, false, 0);
  assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_HEAD T=0"}));  // handed out, never run
  flow.observe(s.json(), 1);
  s.refused = "Printer must be idle before calibration";
  flow.observe(s.json(), 2);
  const auto v = view(flow);
  assert(v.state == ScrubState::Failed && v.body == kNotStarted && v.note.empty() && v.back_visible);
  assert(flow.outcome() == ScrubOutcome::Skip && !flow.hold() && drain(flow).empty());
 }
}

// A refusal of this attempt once the scrub is complete ends the offset stage
// exactly as a failure does: the outcome becomes Skip and this screen does
// not change (failure_during_probing_skips_the_rest).
void refused_attempt_during_calibrate_stops() {
 NozzleScrubFlow flow;
 Snapshot s;
 start(flow, s, 1, false);
 drain(flow);
 heat(flow, s, 0, 160, 1);
 flow.confirm(2);
 drain(flow);
 assert(view(flow).state == ScrubState::Calibrate && flow.outcome() == ScrubOutcome::Proceed && !flow.hold());
 // A refusal of another attempt changes nothing.
 s.attempt_request = kOldRequest;
 s.refused = "Calibration attempt is already stopped";
 flow.observe(s.json(), 3);
 assert(flow.outcome() == ScrubOutcome::Proceed);
 s.attempt_request = kRequest;
 Json stale = s.json();
 stale["fresh"] = false;
 flow.observe(stale, 4);
 assert(flow.outcome() == ScrubOutcome::Proceed);  // stale status decides nothing
 flow.observe(s.json(), 5);
 assert(flow.outcome() == ScrubOutcome::Skip && view(flow).state == ScrubState::Calibrate);
 assert(!flow.hold() && drain(flow).empty());
}
}  // namespace
