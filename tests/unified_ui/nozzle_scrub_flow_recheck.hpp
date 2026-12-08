// Part of nozzle_scrub_flow.cpp (included there, one translation unit).
// Recheck after offsets: flagged heads, clean again, remeasure, cancel and restore.
namespace {

// Scrubs every head of a brush run and reaches Calibrate; the scrub status
// keeps the last head in phase heating with its target cleared, as the backend
// leaves it after the last cool.
void first_pass(NozzleScrubFlow& flow, Snapshot& s, unsigned heads = 4) {
 start(flow, s, heads, false);
 for (unsigned h = 0; h < heads; ++h) {
  heat(flow, s, h, 160, 1 + h);
  flow.confirm(2 + h);
  s.target[h] = 0;
 }
 drain(flow);
 for (unsigned h = 0; h < heads; ++h) s.measured.push_back(h);
 flow.observe(s.json(), 10);
 assert(view(flow).state == ScrubState::Calibrate && !flow.hold() && flow.outcome() == ScrubOutcome::Proceed);
}

// The worker reaches its park send with the given heads flagged.
void at_park(NozzleScrubFlow& flow, Snapshot& s, const std::vector<unsigned>& flagged, double now = 11) {
 s.flagged = flagged;
 flow.observe(s.json(), now);
 flow.park_reached(now);
}

// A RAPID_MODE T=head starts and completes.
void measure(NozzleScrubFlow& flow, Snapshot& s, unsigned head, double now) {
 for (auto it = s.measured.begin(); it != s.measured.end();) it = *it == head ? s.measured.erase(it) : it + 1;
 s.measuring = true;
 flow.observe(s.json(), now);
 s.measured.push_back(head);
 std::sort(s.measured.begin(), s.measured.end());
 s.measuring = false;
 flow.observe(s.json(), now + 1);
}

// Scrubs the heads of a repeat pass from the Recheck screen; returns the
// commands. The status no longer flags heads: the backend discards a head's
// flag when it is measured again.
std::vector<std::string> clean_again(NozzleScrubFlow& flow, Snapshot& s, const std::vector<unsigned>& heads, double now) {
 flow.select_recheck(ScrubChoice::Clean);
 assert(!flow.confirm(now));
 s.flagged.clear();
 std::vector<std::string> sent = drain(flow);
 for (unsigned h : heads) {
  assert(view(flow).state == ScrubState::Mounting && view(flow).head == h);
  heat(flow, s, h, 160, now);
  assert(view(flow).state == ScrubState::Scrub && view(flow).head == h);
  assert(!flow.confirm(now + 1));
  s.target[h] = 0;
  auto more = drain(flow);
  sent.insert(sent.end(), more.begin(), more.end());
  now += 2;
 }
 return sent;
}

void recheck_entered_only_with_flags_fresh_status_and_brush_run() {
 const auto not_held = [](NozzleScrubFlow& flow) {
  assert(view(flow).state == ScrubState::Calibrate && !flow.hold() && drain(flow).empty());
  assert(flow.outcome() == ScrubOutcome::Proceed);
 };
 {  // No flags.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  at_park(flow, s, {});
  not_held(flow);
 }
 {  // Stale status.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  s.flagged = {1};
  flow.observe(s.json(), 11);
  s.fresh = false;
  flow.observe(s.json(), 12);
  flow.park_reached(12);
  not_held(flow);
 }
 {  // Flags of another request.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  s.touch_request = kOldRequest;
  at_park(flow, s, {1});
  not_held(flow);
 }
 {  // No nozzle touch status.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  s.touch = false;
  at_park(flow, s, {1});
  not_held(flow);
  Json empty = s.json();
  empty["nozzle_touch"] = Json::object();
  flow.observe(empty, 12);
  flow.park_reached(12);
  not_held(flow);
 }
 {  // The attempt failed before the park.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  s.failed = "Command failed: RAPID_MODE T=3";
  at_park(flow, s, {1});
  assert(view(flow).state == ScrubState::Calibrate && !flow.hold() && drain(flow).empty());
  assert(flow.outcome() == ScrubOutcome::Skip);
 }
 {  // A flag for a head this run does not have.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s, 3);
  at_park(flow, s, {3});
  not_held(flow);
 }
 {  // Printed blob run.
  NozzleScrubFlow flow;
  Snapshot s;
  flow.open(4, false, kSession);
  flow.observe(s.json(), 0);
  flow.select(false);
  assert(flow.confirm(0));
  s.flagged = {1};
  flow.observe(s.json(), 1);
  flow.park_reached(1);
  assert(view(flow).state == ScrubState::Idle && !flow.hold() && drain(flow).empty());
 }
 // Flags, fresh status, this request, brush run.
 NozzleScrubFlow flow;
 Snapshot s;
 first_pass(flow, s);
 at_park(flow, s, {1});
 assert(view(flow).state == ScrubState::Recheck && flow.hold());
 assert(flow.facts().flagged == std::vector<unsigned>({1}) && flow.facts().choice == ScrubChoice::Clean);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=1"}));
 assert(flow.hold());
 // Recheck has no unattended limit.
 flow.observe(s.json(), 5000);
 assert(view(flow).state == ScrubState::Recheck && flow.hold() && drain(flow).empty());
 // A second park call changes nothing.
 flow.park_reached(5001);
 assert(view(flow).state == ScrubState::Recheck && drain(flow).empty());
}

void recheck_save_releases_with_proceed() {
 NozzleScrubFlow flow;
 Snapshot s;
 first_pass(flow, s);
 at_park(flow, s, {1, 3});
 drain(flow);
 flow.select_recheck(ScrubChoice::Save);
 assert(flow.facts().choice == ScrubChoice::Save && !view(flow).first_selected);
 assert(!flow.confirm(12));
 assert(view(flow).state == ScrubState::Calibrate && flow.outcome() == ScrubOutcome::Proceed);
 assert(flow.facts().saved_anyway && !flow.facts().restored_requested);
 assert(flow.facts().flagged == std::vector<unsigned>({1, 3}));
 assert(flow.hold());
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=0"}));
 assert(!flow.hold());
 flow.park_reached(13);
 assert(view(flow).state == ScrubState::Calibrate && !flow.hold());
 // select_recheck outside Recheck changes nothing.
 flow.select_recheck(ScrubChoice::Clean);
 assert(flow.facts().choice == ScrubChoice::Save);
}

void recheck_cancel_restores_then_ends_and_skips() {
 NozzleScrubFlow flow;
 Snapshot s;
 first_pass(flow, s);
 at_park(flow, s, {2});
 drain(flow);
 flow.cancel(12);
 assert(view(flow).state == ScrubState::Cancelling && flow.outcome() == ScrubOutcome::Skip && flow.hold());
 assert(flow.facts().restored_requested && !flow.facts().saved_anyway);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_OFFSETS_RESTORE", "_WMP_SCRUB_END"}));
 flow.cancel(13);
 assert(drain(flow).empty());
 s.restore = "done";
 s.scrub_phase = "ended";
 s.scrub_head = -1;
 flow.observe(s.json(), 14);
 assert(view(flow).state == ScrubState::Finished && !flow.hold() && flow.outcome() == ScrubOutcome::Skip);
}

void recheck_clean_visits_only_flagged_heads() {
 NozzleScrubFlow flow;
 Snapshot s;
 first_pass(flow, s);
 at_park(flow, s, {1, 3});
 drain(flow);
 const auto sent = clean_again(flow, s, {1, 3}, 20);
 assert(sent == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_SCRUB_HEAD T=1", "_WMP_SCRUB_HEAT T=3",
                                          "_WMP_SCRUB_ATTENTION VALUE=1", "_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_SCRUB_COOL T=1",
                                          "_WMP_SCRUB_HEAD T=3", "_WMP_SCRUB_ATTENTION VALUE=1", "_WMP_SCRUB_ATTENTION VALUE=0",
                                          "_WMP_SCRUB_COOL T=3", "RAPID_MODE T=1"}));
 assert(flow.facts().revisit == std::vector<unsigned>({1, 3}));
 assert(view(flow).state == ScrubState::Remeasure && flow.hold());
}

void recheck_head_one_flagged_remeasures_every_head() {
 NozzleScrubFlow flow;
 Snapshot s;
 first_pass(flow, s);
 at_park(flow, s, {0, 2});
 drain(flow);
 auto sent = clean_again(flow, s, {0, 2}, 20);
 assert(sent.back() == "RAPID_MODE T=0");
 sent.clear();
 for (unsigned h = 0; h < 4; ++h) {
  assert(view(flow).state == ScrubState::Remeasure && flow.hold());
  measure(flow, s, h, 40 + 2 * h);
  auto more = drain(flow);
  sent.insert(sent.end(), more.begin(), more.end());
 }
 assert(sent == std::vector<std::string>({"RAPID_MODE T=1", "RAPID_MODE T=2", "RAPID_MODE T=3"}));
 assert(view(flow).state == ScrubState::Calibrate && !flow.hold() && flow.outcome() == ScrubOutcome::Proceed);
 assert(!flow.facts().restored_requested && !flow.facts().saved_anyway);
}

void recheck_other_head_flagged_remeasures_only_it() {
 NozzleScrubFlow flow;
 Snapshot s;
 first_pass(flow, s);
 at_park(flow, s, {3});
 drain(flow);
 // The scrub status still shows head 4 heating with no target from the
 // first pass; it is not the repeat's heat.
 flow.select_recheck(ScrubChoice::Clean);
 flow.confirm(20);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_SCRUB_HEAD T=3"}));
 flow.observe(s.json(), 21);
 assert(view(flow).state == ScrubState::Mounting && view(flow).head == 3);
 s.scrub_phase = "mounting";
 flow.observe(s.json(), 22);
 heat(flow, s, 3, 160, 23);
 assert(view(flow).state == ScrubState::Scrub && view(flow).head == 3);
 flow.confirm(24);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=1", "_WMP_SCRUB_ATTENTION VALUE=0",
                                                 "_WMP_SCRUB_COOL T=3", "RAPID_MODE T=3"}));
 s.target[3] = 0;
 s.flagged.clear();
 measure(flow, s, 3, 30);
 assert(view(flow).state == ScrubState::Calibrate && !flow.hold() && drain(flow).empty());
 assert(flow.outcome() == ScrubOutcome::Proceed);
}

void remeasure_sends_next_only_after_measured_and_idle() {
 NozzleScrubFlow flow;
 Snapshot s;
 first_pass(flow, s);
 at_park(flow, s, {0});
 drain(flow);
 clean_again(flow, s, {0}, 20);
 assert(view(flow).state == ScrubState::Remeasure);
 // Status from before the command was admitted shows head 1 measured by the
 // first pass.
 flow.observe(s.json(), 30);
 assert(drain(flow).empty() && flow.hold());
 s.measuring = true;
 s.measured = {0, 1, 2, 3};
 flow.observe(s.json(), 31);
 assert(drain(flow).empty());
 s.measured = {1, 2, 3};
 flow.observe(s.json(), 32);
 assert(drain(flow).empty());
 s.measured = {0, 1, 2, 3};
 flow.observe(s.json(), 33);  // measured, still running
 assert(drain(flow).empty());
 s.measuring = false;
 Json stale = s.json();
 stale["fresh"] = false;
 flow.observe(stale, 34);
 assert(drain(flow).empty());
 Json other = s.json();
 other["calibration_progress"]["request"] = kOldRequest;
 flow.observe(other, 35);
 assert(drain(flow).empty());
 flow.observe(s.json(), 36);
 assert(drain(flow) == std::vector<std::string>({"RAPID_MODE T=1"}));
 // The progress text follows the measurement.
 s.progress_head = 1;
 s.progress_phase = "position";
 flow.observe(s.json(), 37);
 auto v = view(flow);
 assert(v.state == ScrubState::Remeasure && v.heading == "Head 2 of 4" && v.body == "Measuring nozzle position...");
 assert(v.note == "Keep the door closed." && !v.confirm_visible && !v.cancel_visible && !v.back_visible);
 // A failure of the attempt during the re-measurement ends it as in the first pass.
 s.failed = "Command failed: RAPID_MODE T=1";
 flow.observe(s.json(), 38);
 assert(view(flow).state == ScrubState::Calibrate && flow.outcome() == ScrubOutcome::Skip);
 assert(!flow.hold() && drain(flow).empty() && !flow.facts().restored_requested);
 flow.park_reached(39);
 assert(!flow.hold());
}

void recheck_repeats_when_a_head_is_flagged_again() {
 NozzleScrubFlow flow;
 Snapshot s;
 first_pass(flow, s);
 at_park(flow, s, {1, 3});
 drain(flow);
 clean_again(flow, s, {1, 3}, 20);
 measure(flow, s, 1, 30);
 assert(drain(flow) == std::vector<std::string>({"RAPID_MODE T=3"}));
 s.flagged = {3};
 measure(flow, s, 3, 32);
 assert(view(flow).state == ScrubState::Recheck && flow.hold());
 assert(flow.facts().flagged == std::vector<unsigned>({3}) && flow.facts().choice == ScrubChoice::Clean);
 assert(view(flow).heading == "Head 4 may not be clean");
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=1"}));
 const auto sent = clean_again(flow, s, {3}, 40);
 assert(sent.front() == "_WMP_SCRUB_ATTENTION VALUE=0" && sent.back() == "RAPID_MODE T=3");
 assert(std::count(sent.begin(), sent.end(), std::string("_WMP_SCRUB_HEAD T=3")) == 1 && sent.size() == 6);
 s.flagged = {};
 measure(flow, s, 3, 50);
 assert(view(flow).state == ScrubState::Calibrate && !flow.hold() && flow.outcome() == ScrubOutcome::Proceed);
}

void cancel_during_remeasure_waits_for_the_running_command_then_restores() {
 {
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  at_park(flow, s, {0});
  drain(flow);
  clean_again(flow, s, {0}, 20);  // RAPID_MODE T=0 handed out
  s.measured = {1, 2, 3};
  s.measuring = true;
  flow.observe(s.json(), 30);
  flow.cancel(31);
  assert(view(flow).state == ScrubState::Remeasure && flow.hold() && drain(flow).empty());
  flow.cancel(32);
  flow.observe(s.json(), 33);
  assert(drain(flow).empty());
  s.measured = {0, 1, 2, 3};
  s.measuring = false;
  flow.observe(s.json(), 34);
  assert(drain(flow) == std::vector<std::string>({"_WMP_OFFSETS_RESTORE", "_WMP_SCRUB_END"}));
  assert(view(flow).state == ScrubState::Cancelling && flow.outcome() == ScrubOutcome::Skip);
  assert(flow.facts().restored_requested);
 }
 // A RAPID_MODE not yet handed out is dropped.
 NozzleScrubFlow flow;
 Snapshot s;
 first_pass(flow, s);
 at_park(flow, s, {2});
 drain(flow);
 flow.select_recheck(ScrubChoice::Clean);
 flow.confirm(20);
 drain(flow);
 heat(flow, s, 2, 160, 21);
 flow.confirm(22);
 flow.cancel(23);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=1", "_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_SCRUB_COOL T=2",
                                                 "_WMP_OFFSETS_RESTORE", "_WMP_SCRUB_END"}));
 assert(view(flow).state == ScrubState::Cancelling);
}

void cancel_during_repeat_heating_drops_next_heat_and_restores() {
 NozzleScrubFlow flow;
 Snapshot s;
 first_pass(flow, s);
 at_park(flow, s, {1, 2});
 drain(flow);
 flow.select_recheck(ScrubChoice::Clean);
 flow.confirm(20);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_SCRUB_HEAD T=1"}));
 // The current head is really heating, with the next head's preheat queued
 // but not yet handed to the sender. Stop must discard that future work.
 heat(flow, s, 1, 100, 21);
 assert(view(flow).state == ScrubState::Heating);
 flow.cancel(22);
 flow.cancel(23);
 // Attention was already released when Clean again was selected.
 assert(drain(flow) == std::vector<std::string>({"_WMP_OFFSETS_RESTORE", "_WMP_SCRUB_END"}));
 assert(flow.facts().restored_requested && flow.outcome() == ScrubOutcome::Skip);
 assert(view(flow).state == ScrubState::Cancelling && flow.hold());
 s.restore = "done";
 s.scrub_phase = "ended";
 flow.observe(s.json(), 24);
 assert(view(flow).state == ScrubState::Finished && !flow.hold());
 assert(drain(flow).empty());
}

void cancel_during_repeat_scrub_cools_docks_and_restores() {
 {
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  at_park(flow, s, {1, 2});
  drain(flow);
  flow.select_recheck(ScrubChoice::Clean);
  flow.confirm(20);
  drain(flow);
  heat(flow, s, 1, 160, 21);
  assert(view(flow).state == ScrubState::Scrub);
  drain(flow);
  flow.cancel(22);
  auto v = view(flow);
  assert(v.state == ScrubState::Cancelling && v.body == "Cooling and returning head 2 to its dock. Offsets are unchanged.");
  assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_OFFSETS_RESTORE", "_WMP_SCRUB_END"}));
  assert(flow.outcome() == ScrubOutcome::Skip && flow.facts().restored_requested);
  s.scrub_phase = "ended";
  flow.observe(s.json(), 23);
  assert(view(flow).state == ScrubState::Finished && !flow.hold());
 }
 // Cancel in the repeat's Mounting drops the queued mount.
 NozzleScrubFlow flow;
 Snapshot s;
 first_pass(flow, s);
 at_park(flow, s, {1});
 drain(flow);
 flow.select_recheck(ScrubChoice::Clean);
 flow.confirm(20);
 flow.cancel(21);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_OFFSETS_RESTORE", "_WMP_SCRUB_END"}));
}

void stale_status_in_recheck_releases_after_the_limit_without_restore() {
 NozzleScrubFlow flow;
 Snapshot s;
 first_pass(flow, s);
 at_park(flow, s, {1});
 drain(flow);
 s.fresh = false;
 flow.observe(s.json(), 20);
 assert(!view(flow).confirm_enabled);
 flow.observe(s.json(), 139.9);
 assert(view(flow).state == ScrubState::Recheck && flow.hold() && drain(flow).empty());
 flow.observe(s.json(), 140);
 assert(view(flow).state == ScrubState::Cancelling && flow.outcome() == ScrubOutcome::Skip);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=0", "_WMP_SCRUB_END"}));
 assert(!flow.facts().restored_requested);
 flow.observe(s.json(), 200);
 assert_failed_with(flow, kStatusLost);
 // The same limit applies during the re-measurement, without waiting for it.
 NozzleScrubFlow measuring;
 Snapshot m;
 first_pass(measuring, m);
 at_park(measuring, m, {1});
 drain(measuring);
 clean_again(measuring, m, {1}, 20);
 m.fresh = false;
 measuring.observe(m.json(), 30);
 measuring.observe(m.json(), 150);
 assert(view(measuring).state == ScrubState::Cancelling);
 assert(drain(measuring) == std::vector<std::string>({"_WMP_SCRUB_END"}));
 assert(!measuring.facts().restored_requested);
}

// A cancel waiting for a running RAPID_MODE is overtaken by the stale limit:
// END alone, no restore, and no wait for the command.
void stale_limit_overtakes_cancel_waiting_for_remeasure() {
 NozzleScrubFlow flow;
 Snapshot s;
 first_pass(flow, s);
 at_park(flow, s, {1});
 drain(flow);
 const auto sent = clean_again(flow, s, {1}, 20);  // RAPID_MODE T=1 handed out
 assert(sent.back() == "RAPID_MODE T=1");
 s.measured = {0, 2, 3};
 s.measuring = true;
 flow.observe(s.json(), 30);
 flow.cancel(31);
 assert(view(flow).state == ScrubState::Remeasure && flow.hold() && drain(flow).empty());
 s.fresh = false;
 flow.observe(s.json(), 40);
 flow.observe(s.json(), 159.9);
 assert(view(flow).state == ScrubState::Remeasure && drain(flow).empty());
 flow.observe(s.json(), 160);
 assert(view(flow).state == ScrubState::Cancelling && flow.outcome() == ScrubOutcome::Skip);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_END"}));
 assert(!flow.facts().restored_requested);
 // The RAPID_MODE completing afterwards sends nothing more.
 s.fresh = true;
 s.measured = {0, 1, 2, 3};
 s.measuring = false;
 flow.observe(s.json(), 161);
 assert(drain(flow).empty() && !flow.facts().restored_requested);
}

void restart_during_repeat_stops_without_restore() {
 NozzleScrubFlow flow;
 Snapshot s;
 first_pass(flow, s);
 at_park(flow, s, {1});
 drain(flow);
 flow.select_recheck(ScrubChoice::Clean);
 flow.confirm(20);
 drain(flow);
 heat(flow, s, 1, 100, 21);
 assert(view(flow).state == ScrubState::Heating);
 s.session = std::string(32, 'b');
 flow.observe(s.json(), 22);
 assert_failed_with(flow, "Printer restarted. Calibration stopped.");
 assert(drain(flow).empty() && !flow.facts().restored_requested);
}

void recheck_view_texts_for_one_two_and_four_heads() {
 struct Case { std::vector<unsigned> flagged; const char *heading, *body, *steps; };
 const char* const one = "Its measurement did not repeat, which usually means residue on the nozzle.";
 const char* const many = "Their measurements did not repeat, which usually means residue on the nozzle.";
 for (const auto& c : {Case{{1}, "Head 2 may not be clean", one, "ccfccr"},
                       Case{{1, 3}, "Heads 2 and 4 may not be clean", many, "ccfcfr"},
                       Case{{0, 1, 3}, "Heads 1, 2 and 4 may not be clean", many, "cffcfr"},
                       Case{{0, 1, 2, 3}, "Heads 1, 2, 3 and 4 may not be clean", many, "cffffr"}}) {
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  at_park(flow, s, c.flagged);
  auto v = view(flow);
  assert(v.state == ScrubState::Recheck && v.heading == c.heading && v.body == c.body && v.note.empty());
  assert(v.option_title[0] == "Clean again" && v.option_detail[0] == "Scrub the flagged heads, then measure again.");
  assert(v.option_title[1] == "Save anyway" && v.option_detail[1] == "Keep the offsets as measured.");
  assert(v.first_selected && v.confirm_visible && v.confirm_enabled && v.cancel_visible && !v.back_visible);
  const Json panel = native::nozzle_scrub_panel_view(v);
  // The readings of the four heads in two columns (72 px); the choices are
  // header actions, explained after the body text; the title leaves them room.
  assert(panel["decisions"] == true && panel["choices_height"] == 72 && v.rows.size() == 4);
  assert(panel["heading"] == c.heading && panel["note"] == "" && !panel.contains("value"));
  assert(panel["instruction"] == std::string(c.body) + "\nClean again: Scrub the flagged heads, then measure again.\nSave anyway: Keep the offsets as measured.");
  assert(panel["title_width"] == native::nozzle_scrub_recheck_title_width);
  std::string steps;
  for (const auto& step : panel["steps"]) steps += step["state"].get<std::string>()[0];
  assert(steps == c.steps);
  flow.select_recheck(ScrubChoice::Save);
  assert(!view(flow).first_selected);
 }
 // Prepare carries its option texts in the same fields.
 NozzleScrubFlow prepare;
 Snapshot p;
 prepare.open(4, false, kSession);
 prepare.observe(p.json(), 0);
 auto v = view(prepare);
 assert(v.option_title[0] == "Wire brush" && v.option_detail[0] == "Scrub each heated nozzle by hand. Have a wire brush ready.");
 assert(v.option_title[1] == "Printed blob" && v.option_detail[1] == "Every head must be loaded with filament.");
 assert(v.first_selected);
 prepare.select(false);
 assert(!view(prepare).first_selected);
 // Remeasure: the Calibrate texts and steps.
 NozzleScrubFlow flow;
 Snapshot s;
 first_pass(flow, s);
 at_park(flow, s, {2});
 clean_again(flow, s, {2}, 20);
 v = view(flow);
 assert(v.state == ScrubState::Remeasure && v.heading == "Measuring nozzle offsets..." && v.note == "Keep the door closed.");
 const Json panel = native::nozzle_scrub_panel_view(v);
 // The decisions container holds the per-head readings, one row per head.
 assert(panel["decisions"] == true && panel["choices_height"] == 144 && v.rows.size() == 4);
 std::string steps;
 for (const auto& step : panel["steps"]) steps += step["state"].get<std::string>()[0];
 assert(steps == "cccccr");
}

void recheck_requests_attention_and_releases_it_on_each_choice() {
 for (int choice = 0; choice < 3; ++choice) {
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  at_park(flow, s, {1});
  assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=1"}));
  if (choice == 2) flow.cancel(12);
  else {
   flow.select_recheck(choice == 0 ? ScrubChoice::Clean : ScrubChoice::Save);
   flow.confirm(12);
  }
  const auto sent = drain(flow);
  assert(!sent.empty() && sent.front() == "_WMP_SCRUB_ATTENTION VALUE=0");
  assert(std::count(sent.begin(), sent.end(), std::string("_WMP_SCRUB_ATTENTION VALUE=1")) == 0);
 }
}

void recheck_decides_only_on_final_flags() {
 {  // The last head's measurement is still running at the park send.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  s.measured = {0, 1, 2};
  s.measuring = true;
  at_park(flow, s, {});
  assert(view(flow).state == ScrubState::Calibrate && flow.hold() && drain(flow).empty());
  s.measured = {0, 1, 2, 3};
  s.measuring = false;
  s.flagged = {3};
  flow.observe(s.json(), 12);
  assert(view(flow).state == ScrubState::Recheck && flow.hold());
  assert(flow.facts().flagged == std::vector<unsigned>({3}));
  assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_ATTENTION VALUE=1"}));
 }
 {  // Final without flags: released.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  s.measuring = true;
  at_park(flow, s, {});
  assert(flow.hold());
  s.measuring = false;
  flow.observe(s.json(), 12);
  assert(view(flow).state == ScrubState::Calibrate && !flow.hold() && drain(flow).empty());
  assert(flow.outcome() == ScrubOutcome::Proceed);
 }
 {  // Never final: released after the stale limit, as today.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  s.measured = {0, 1, 2};
  at_park(flow, s, {}, 11);
  flow.observe(s.json(), 130.9);
  assert(flow.hold());
  flow.observe(s.json(), 131);
  assert(view(flow).state == ScrubState::Calibrate && !flow.hold() && drain(flow).empty());
  assert(flow.outcome() == ScrubOutcome::Proceed);
 }
 {  // Status stale while waiting: released after the stale limit.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  s.measuring = true;
  at_park(flow, s, {}, 11);
  s.fresh = false;
  flow.observe(s.json(), 20);
  flow.observe(s.json(), 120);
  assert(flow.hold());
  flow.observe(s.json(), 140);
  assert(view(flow).state == ScrubState::Calibrate && !flow.hold() && drain(flow).empty());
 }
 {  // The attempt fails while waiting: released with Skip.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  s.measuring = true;
  at_park(flow, s, {});
  s.failed = "Command failed: RAPID_MODE T=3";
  flow.observe(s.json(), 12);
  assert(!flow.hold() && flow.outcome() == ScrubOutcome::Skip && drain(flow).empty());
 }
 {  // Klipper restarts while waiting: released.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  s.measuring = true;
  at_park(flow, s, {});
  s.session = std::string(32, 'b');
  flow.observe(s.json(), 12);
  assert(!flow.hold() && drain(flow).empty());
 }
}

void remeasure_starts_without_first_pass_progress() {
 NozzleScrubFlow flow;
 Snapshot s;
 first_pass(flow, s);
 s.progress_head = 3;
 s.progress_phase = "docking";
 at_park(flow, s, {2});
 assert(view(flow).state == ScrubState::Recheck);
 drain(flow);
 clean_again(flow, s, {2}, 20);
 const auto v = view(flow);
 assert(v.state == ScrubState::Remeasure && v.heading == "Measuring nozzle offsets..." && v.body.empty());
 assert(flow.facts().progress_head == -1 && flow.facts().known_progress_head == -1 && flow.facts().progress_phase == "unavailable");
}

void cancelling_text_names_a_mounted_head_and_unchanged_offsets_only() {
 const auto cancelling = [](const NozzleScrubFlow& flow, const char* body) {
  const auto v = view(flow);
  assert(v.state == ScrubState::Cancelling && v.heading == "Cancelling..." && v.body == body);
 };
 {  // Cancel from Recheck: restored, no head mounted.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  at_park(flow, s, {1});
  flow.cancel(12);
  cancelling(flow, "Offsets are unchanged.");
  s.scrub_phase = "ended";
  flow.observe(s.json(), 13);
  assert(view(flow).state == ScrubState::Finished && view(flow).body == "Offsets are unchanged.");
 }
 {  // Stale cancel from Recheck: nothing restored, no head mounted.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  at_park(flow, s, {1});
  s.fresh = false;
  flow.observe(s.json(), 20);
  flow.observe(s.json(), 140);
  cancelling(flow, "");
 }
 {  // Cancel from Remeasure after the running command.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  at_park(flow, s, {1});
  clean_again(flow, s, {1}, 20);
  s.measured = {0, 2, 3};
  s.measuring = true;
  flow.observe(s.json(), 30);
  flow.cancel(31);
  s.measured = {0, 1, 2, 3};
  s.measuring = false;
  flow.observe(s.json(), 32);
  cancelling(flow, "Offsets are unchanged.");
 }
 {  // Stale cancel from Remeasure.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  at_park(flow, s, {1});
  clean_again(flow, s, {1}, 20);
  s.fresh = false;
  flow.observe(s.json(), 30);
  flow.observe(s.json(), 150);
  cancelling(flow, "");
 }
 {  // Stale cancel during a repeat scrub: the head is mounted, offsets were measured.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  at_park(flow, s, {1});
  flow.select_recheck(ScrubChoice::Clean);
  flow.confirm(20);
  heat(flow, s, 1, 160, 21);
  assert(view(flow).state == ScrubState::Scrub);
  s.fresh = false;
  flow.observe(s.json(), 22);
  flow.observe(s.json(), 142);
  cancelling(flow, "Cooling and returning head 2 to its dock.");
  assert(!flow.facts().restored_requested);
 }
}

void restore_send_failure_clears_the_restore_request() {
 {  // The restore itself could not be sent.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  at_park(flow, s, {1});
  drain(flow);
  flow.cancel(12);
  std::string command;
  assert(flow.next_command(command) && command == "_WMP_SCRUB_ATTENTION VALUE=0");
  assert(flow.next_command(command) && command == "_WMP_OFFSETS_RESTORE");
  flow.send_failed(command, 13);
  assert(!flow.facts().restored_requested && view(flow).state == ScrubState::Cancelling);
  assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_END"}));
  assert(view(flow).body.empty());
 }
 {  // A send failure before the restore was handed out drops it.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  at_park(flow, s, {1});
  drain(flow);
  flow.cancel(12);
  std::string command;
  assert(flow.next_command(command) && command == "_WMP_SCRUB_ATTENTION VALUE=0");
  flow.send_failed(command, 13);
  assert(!flow.facts().restored_requested);
  assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_END"}));
 }
 {  // A restore that was sent stays requested when a later send fails.
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  at_park(flow, s, {1});
  drain(flow);
  flow.cancel(12);
  std::string command;
  flow.next_command(command);
  flow.next_command(command);
  assert(flow.next_command(command) && command == "_WMP_SCRUB_END");
  flow.send_failed(command, 13);
  assert(flow.facts().restored_requested && view(flow).state == ScrubState::Failed);
 }
}

void restart_in_recheck_and_remeasure_stops_without_restore() {
 for (const bool measuring : {false, true}) {
  NozzleScrubFlow flow;
  Snapshot s;
  first_pass(flow, s);
  at_park(flow, s, {1});
  drain(flow);
  if (measuring) {
   clean_again(flow, s, {1}, 20);
   assert(view(flow).state == ScrubState::Remeasure);
  } else assert(view(flow).state == ScrubState::Recheck);
  s.session = std::string(32, 'b');
  flow.observe(s.json(), 30);
  assert_failed_with(flow, "Printer restarted. Calibration stopped.");
  assert(drain(flow).empty() && !flow.facts().restored_requested);
 }
}
}  // namespace
