// Part of nozzle_scrub_flow.cpp (included there, one translation unit).
// Per-head readings, attention signal and the panel view for every state.
namespace {

// The view StockProgressPanel::update() consumes, for every flow state.
Json step(const char* label, const char* state) { return Json{{"label", label}, {"state", state}}; }

// One projected nozzle_touch head entry.
Json reading(unsigned head, int centres, double span, bool flagged = false) {
 return {{"head", head}, {"centres", centres}, {"centre_span", span}, {"flagged", flagged}};
}

using Row = std::pair<ScrubMark, std::string>;
const Row kBlank{ScrubMark::None, ""};

// The Calibrate rows: "Head N" for every head of the run, then mark and centre span.
void assert_rows(const NozzleScrubFlow& flow, const std::vector<Row>& expected) {
 const auto v = view(flow);
 assert(v.rows.size() == expected.size());
 for (std::size_t i = 0; i < expected.size(); ++i)
  assert(v.rows[i].name == "Head " + std::to_string(i + 1) && v.rows[i].mark == expected[i].first && v.rows[i].span == expected[i].second);
}

// Scrubs every head of a four-head run and stops in Calibrate before any
// measurement status.
void to_calibrate(NozzleScrubFlow& flow, Snapshot& s, unsigned heads = 4) {
 start(flow, s, heads, false);
 for (unsigned h = 0; h < heads; ++h) {
  heat(flow, s, h, 160, 1 + h);
  flow.confirm(2 + h);
  s.target[h] = 0;
 }
 drain(flow);
 assert(view(flow).state == ScrubState::Calibrate);
}

void calibrate_shows_each_heads_readings() {
 NozzleScrubFlow flow;
 Snapshot s;
 // Before Calibrate there are no rows.
 start(flow, s, 4, false);
 assert(view(flow).rows.empty());
 heat(flow, s, 0, 160, 1);
 assert(view(flow).state == ScrubState::Scrub && view(flow).rows.empty());
 flow.close();
 to_calibrate(flow, s);
 // No readings: one blank row per head.
 assert_rows(flow, {kBlank, kBlank, kBlank, kBlank});
 // Head 1 is being measured; before its first centre the row stays blank.
 s.progress_head = 0;
 s.progress_phase = "position";
 s.measuring = true;
 s.touch_heads = Json::array({reading(0, 0, 0)});
 flow.observe(s.json(), 20);
 assert_rows(flow, {kBlank, kBlank, kBlank, kBlank});
 s.touch_heads = Json::array({reading(0, 1, 0.0062)});
 flow.observe(s.json(), 21);
 assert_rows(flow, {{ScrubMark::Measuring, "0.006 mm"}, kBlank, kBlank, kBlank});
 // A flag shows at once, while the head is still being measured.
 s.touch_heads = Json::array({reading(0, 2, 0.0131, true)});
 flow.observe(s.json(), 22);
 assert_rows(flow, {{ScrubMark::Flagged, "0.013 mm"}, kBlank, kBlank, kBlank});
 // Head 1 measured without a flag, head 2 being measured.
 s.touch_heads = Json::array({reading(0, 4, 0.0062), reading(1, 1, 0.003)});
 s.measured = {0};
 s.progress_head = 1;
 flow.observe(s.json(), 23);
 assert_rows(flow, {{ScrubMark::Passed, "0.006 mm"}, {ScrubMark::Measuring, "0.003 mm"}, kBlank, kBlank});
 // Stale status changes nothing.
 Json stale = s.json();
 stale["fresh"] = false;
 stale["nozzle_touch"]["heads"] = Json::array();
 flow.observe(stale, 24);
 assert_rows(flow, {{ScrubMark::Passed, "0.006 mm"}, {ScrubMark::Measuring, "0.003 mm"}, kBlank, kBlank});
 // Every head measured, head 3 flagged; no measurement runs.
 s.touch_heads = Json::array({reading(0, 4, 0.0062), reading(1, 4, 0.003), reading(2, 4, 0.0217, true), reading(3, 4, 0)});
 s.measured = {0, 1, 2, 3};
 s.measuring = false;
 s.progress_head = 3;
 s.progress_phase = "docking";
 flow.observe(s.json(), 25);
 assert_rows(flow, {{ScrubMark::Passed, "0.006 mm"}, {ScrubMark::Passed, "0.003 mm"}, {ScrubMark::Flagged, "0.022 mm"}, {ScrubMark::Passed, "0.000 mm"}});
 // Touch status of another request is not shown.
 s.touch_request = kOldRequest;
 flow.observe(s.json(), 26);
 assert_rows(flow, {kBlank, kBlank, kBlank, kBlank});
 // Touch status of this request with progress of another: the marks need
 // this request's progress; a flag needs none.
 s.touch_request = kRequest;
 Json other = s.json();
 other["calibration_progress"]["request"] = kOldRequest;
 flow.observe(other, 27);
 assert_rows(flow, {{ScrubMark::None, "0.006 mm"}, {ScrubMark::None, "0.003 mm"}, {ScrubMark::Flagged, "0.022 mm"}, {ScrubMark::None, "0.000 mm"}});
 // Without nozzle touch status every row is blank.
 s.touch = false;
 flow.observe(s.json(), 28);
 assert_rows(flow, {kBlank, kBlank, kBlank, kBlank});
}

void readings_ignore_heads_outside_the_run() {
 NozzleScrubFlow flow;
 Snapshot s;
 to_calibrate(flow, s, 2);
 s.progress_head = 1;
 s.progress_phase = "height";
 s.measured = {0};
 s.measuring = true;
 s.touch_heads = Json::array({reading(0, 4, 0.001), reading(1, 2, 0.002), reading(3, 4, 0.05, true)});
 flow.observe(s.json(), 20);
 assert_rows(flow, {{ScrubMark::Passed, "0.001 mm"}, {ScrubMark::Measuring, "0.002 mm"}});
}

void remeasure_resets_a_heads_row() {
 NozzleScrubFlow flow;
 Snapshot s;
 s.touch_heads = Json::array({reading(0, 4, 0.002), reading(1, 4, 0.02, true), reading(2, 4, 0.003), reading(3, 4, 0.004)});
 first_pass(flow, s);
 assert_rows(flow, {{ScrubMark::Passed, "0.002 mm"}, {ScrubMark::Flagged, "0.020 mm"}, {ScrubMark::Passed, "0.003 mm"}, {ScrubMark::Passed, "0.004 mm"}});
 at_park(flow, s, {1});
 assert(view(flow).state == ScrubState::Recheck);
 drain(flow);
 clean_again(flow, s, {1}, 20);
 assert(view(flow).state == ScrubState::Remeasure);
 // Until head 2 is mounted again its row shows the earlier measurement.
 assert_rows(flow, {{ScrubMark::Passed, "0.002 mm"}, {ScrubMark::Flagged, "0.020 mm"}, {ScrubMark::Passed, "0.003 mm"}, {ScrubMark::Passed, "0.004 mm"}});
 // RAPID_MODE T=1 starts: the backend drops head 2's groups and its flag.
 s.measured = {0, 2, 3};
 s.measuring = true;
 s.progress_head = 1;
 s.progress_phase = "mounting";
 s.touch_heads[1] = reading(1, 0, 0);
 flow.observe(s.json(), 30);
 assert_rows(flow, {{ScrubMark::Passed, "0.002 mm"}, kBlank, {ScrubMark::Passed, "0.003 mm"}, {ScrubMark::Passed, "0.004 mm"}});
 s.progress_phase = "position";
 s.touch_heads[1] = reading(1, 2, 0.0041);
 flow.observe(s.json(), 31);
 assert_rows(flow, {{ScrubMark::Passed, "0.002 mm"}, {ScrubMark::Measuring, "0.004 mm"}, {ScrubMark::Passed, "0.003 mm"}, {ScrubMark::Passed, "0.004 mm"}});
 s.measured = {0, 1, 2, 3};
 s.measuring = false;
 s.touch_heads[1] = reading(1, 4, 0.0041);
 flow.observe(s.json(), 32);
 assert(view(flow).state == ScrubState::Calibrate);
 assert_rows(flow, {{ScrubMark::Passed, "0.002 mm"}, {ScrubMark::Passed, "0.004 mm"}, {ScrubMark::Passed, "0.003 mm"}, {ScrubMark::Passed, "0.004 mm"}});
}

const std::vector<std::string> kAttentionOn{"_WMP_SCRUB_ATTENTION VALUE=1"}, kAttentionOff{"_WMP_SCRUB_ATTENTION VALUE=0"};

// Head 1 of a two-head run reaches Scrub at t=10 with the signal on.
void scrub_with_attention(NozzleScrubFlow& flow, Snapshot& s) {
 start(flow, s, 2, false);
 drain(flow);
 heat(flow, s, 0, 160, 10);
 assert(view(flow).state == ScrubState::Scrub);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_HEAT T=1", "_WMP_SCRUB_ATTENTION VALUE=1"}));
}

void touch_stops_attention_once() {
 NozzleScrubFlow flow;
 Snapshot s;
 scrub_with_attention(flow, s);
 // A touch from before the signal started does not stop it.
 flow.touched(9.5);
 assert(drain(flow).empty());
 flow.touched(12);
 assert(drain(flow) == kAttentionOff);
 // The state is unchanged and the signal is not requested again in it.
 flow.touched(13);
 flow.observe(s.json(), 14);
 assert(view(flow).state == ScrubState::Scrub && drain(flow).empty() && flow.hold());
 // CONFIRM still works and sends no second release.
 assert(!flow.confirm(15));
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_COOL T=0", "_WMP_SCRUB_HEAD T=1"}));
 // The next Scrub entry requests it again.
 heat(flow, s, 1, 160, 20);
 assert(view(flow).state == ScrubState::Scrub && drain(flow) == kAttentionOn);
 flow.touched(21);
 assert(drain(flow) == kAttentionOff);
 // So does Cooled after a touch in Scrub.
 flow.observe(s.json(), 20 + 600);
 assert(view(flow).state == ScrubState::Cooled);
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_COOL", "_WMP_SCRUB_ATTENTION VALUE=1"}));
 // A touch in Cooled stops it; CONFIRM then sends no second release.
 flow.touched(621);
 assert(drain(flow) == kAttentionOff);
 assert(!flow.confirm(622));
 assert(drain(flow) == std::vector<std::string>({"_WMP_SCRUB_HEAT T=1"}));
 // Without the signal on a touch sends nothing.
 flow.touched(623);
 assert(drain(flow).empty());
}

void door_opening_stops_attention() {
 NozzleScrubFlow flow;
 Snapshot s;
 scrub_with_attention(flow, s);
 flow.observe(s.json(), 11);
 assert(drain(flow).empty());
 // Door 2 opens.
 s.doors = 2;
 flow.observe(s.json(), 12);
 assert(drain(flow) == kAttentionOff && view(flow).state == ScrubState::Scrub);
 // Further door changes send nothing more.
 s.doors = 3;
 flow.observe(s.json(), 13);
 s.doors = 0;
 flow.observe(s.json(), 14);
 assert(drain(flow).empty());
 // Stale status is not evidence of a door: the opening counts once fresh.
 NozzleScrubFlow stale;
 Snapshot t;
 scrub_with_attention(stale, t);
 t.doors = 1;
 t.fresh = false;
 stale.observe(t.json(), 11);
 assert(drain(stale).empty());
 t.fresh = true;
 stale.observe(t.json(), 12);
 assert(drain(stale) == kAttentionOff);
 // An unknown door state in between keeps the last known state.
 NozzleScrubFlow unknown;
 Snapshot u;
 scrub_with_attention(unknown, u);
 u.doors = -1;
 unknown.observe(u.json(), 11);
 assert(drain(unknown).empty());
 u.doors = 1;
 unknown.observe(u.json(), 12);
 assert(drain(unknown) == kAttentionOff);
}

void door_open_before_the_signal_keeps_it_on() {
 NozzleScrubFlow flow;
 Snapshot s;
 s.doors = 1;
 scrub_with_attention(flow, s);
 flow.observe(s.json(), 11);
 assert(drain(flow).empty());
 // Closing the door changes nothing; opening it again stops the signal.
 s.doors = 0;
 flow.observe(s.json(), 12);
 assert(drain(flow).empty());
 s.doors = 1;
 flow.observe(s.json(), 13);
 assert(drain(flow) == kAttentionOff);
 // The other door opening while the first stays open counts as well.
 NozzleScrubFlow other;
 Snapshot t;
 t.doors = 1;
 scrub_with_attention(other, t);
 t.doors = 3;
 other.observe(t.json(), 11);
 assert(drain(other) == kAttentionOff);
 // The door that opens in the status that also starts the signal is not an
 // opening after it.
 NozzleScrubFlow same;
 Snapshot u;
 start(same, u, 2, false);
 drain(same);
 u.doors = 1;
 heat(same, u, 0, 160, 10);
 assert(view(same).state == ScrubState::Scrub);
 assert(drain(same) == std::vector<std::string>({"_WMP_SCRUB_HEAT T=1", "_WMP_SCRUB_ATTENTION VALUE=1"}));
 same.observe(u.json(), 11);
 assert(drain(same).empty());
}

void return_prompt_and_recheck_signal_stops_and_returns() {
 NozzleScrubFlow prompt;
 Snapshot s;
 start(prompt, s, 2, true, 5);
 assert(view(prompt).state == ScrubState::ReturnPrompt && drain(prompt) == kAttentionOn);
 prompt.touched(6);
 assert(drain(prompt) == kAttentionOff && view(prompt).state == ScrubState::ReturnPrompt);
 assert(!prompt.confirm(7));
 assert(drain(prompt) == std::vector<std::string>({"_WMP_SCRUB_HEAD T=0"}));
 // Re-check: stopped by a door, requested again on the next Re-check entry.
 NozzleScrubFlow flow;
 Snapshot r;
 first_pass(flow, r);
 at_park(flow, r, {1});
 assert(view(flow).state == ScrubState::Recheck && drain(flow) == kAttentionOn);
 r.doors = 1;
 flow.observe(r.json(), 12);
 assert(drain(flow) == kAttentionOff && view(flow).state == ScrubState::Recheck);
 const auto sent = clean_again(flow, r, {1}, 20);
 assert(std::count(sent.begin(), sent.end(), kAttentionOff[0]) == 1 && std::count(sent.begin(), sent.end(), kAttentionOn[0]) == 1);
 r.flagged = {1};
 measure(flow, r, 1, 30);
 assert(view(flow).state == ScrubState::Recheck && drain(flow) == kAttentionOn);
 flow.touched(32);
 assert(drain(flow) == kAttentionOff);
}

void recheck_shows_each_heads_readings() {
 NozzleScrubFlow flow;
 Snapshot s;
 s.touch_heads = Json::array({reading(0, 6, 0.0083), reading(1, 6, 0.0412, true), reading(2, 6, 0.0141), reading(3, 6, 0.0172)});
 first_pass(flow, s);
 at_park(flow, s, {1});
 assert(view(flow).state == ScrubState::Recheck);
 assert_rows(flow, {{ScrubMark::Passed, "0.008 mm"}, {ScrubMark::Flagged, "0.041 mm"}, {ScrubMark::Passed, "0.014 mm"}, {ScrubMark::Passed, "0.017 mm"}});
 // The texts and options are unchanged.
 const auto v = view(flow);
 assert(v.heading == "Head 2 may not be clean" && v.option_title[0] == "Clean again" && v.option_title[1] == "Save anyway");
 // Two heads: one line of two rows above the options.
 NozzleScrubFlow two;
 Snapshot t;
 t.touch_heads = Json::array({reading(0, 6, 0.05, true), reading(1, 6, 0.01)});
 first_pass(two, t, 2);
 at_park(two, t, {0});
 assert_rows(two, {{ScrubMark::Flagged, "0.050 mm"}, {ScrubMark::Passed, "0.010 mm"}});
 assert(native::nozzle_scrub_panel_view(view(two))["choices_height"] == 36 + 216);
 // Three heads: two lines.
 NozzleScrubFlow three;
 Snapshot u;
 u.touch_heads = Json::array({reading(0, 6, 0.01), reading(1, 6, 0.01), reading(2, 6, 0.05, true)});
 first_pass(three, u, 3);
 at_park(three, u, {2});
 assert(view(three).rows.size() == 3 && native::nozzle_scrub_panel_view(view(three))["choices_height"] == 72 + 216);
 // Prepare has no rows.
 NozzleScrubFlow prepare;
 prepare.open(4, false, kSession);
 assert(view(prepare).rows.empty() && native::nozzle_scrub_panel_view(view(prepare))["choices_height"] == 216);
}

void panel_view_for_every_state() {
 const char* const title = "Nozzle offset calibration";
 const Json all_pending = Json::array({step("Prepare", "running"), step("Head 1", "pending"), step("Head 2", "pending"), step("Calibrate", "pending")});
 const Json on_head_2 = Json::array({step("Prepare", "complete"), step("Head 1", "complete"), step("Head 2", "running"), step("Calibrate", "pending")});
 // heading, value, instruction and note are separate panel fields.
 const auto shows = [&](const Json& steps, const char* heading, const std::string& instruction, const char* note, const char* value = nullptr) {
  Json expected = {{"title", title}, {"title_width", 540}, {"steps", steps}, {"steps_width", 200}, {"decisions", false},
                   {"heading", heading}, {"instruction", instruction}, {"note", note}};
  if (value) expected["value"] = value;
  return expected;
 };
 // Prepare: the only state with decisions.
 NozzleScrubFlow flow;
 Snapshot s;
 s.heads = 2;
 flow.open(2, true, kSession);
 flow.observe(s.json(), 0);
 Json panel = native::nozzle_scrub_panel_view(view(flow));
 Json prepare = shows(all_pending, "How will the nozzles be cleaned?", "", "");
 prepare["decisions"] = true;
 prepare["choices_height"] = 216;
 assert(panel == prepare);
 // StockChecks: no text; still on the first step.
 assert(flow.confirm(0));
 flow.bind(kRequest);
 panel = native::nozzle_scrub_panel_view(view(flow));
 assert(view(flow).state == ScrubState::StockChecks);
 assert(panel == shows(all_pending, "", "", ""));
 // ReturnPrompt: heading and instruction.
 flow.offset_stage_reached(0);
 const Json on_head_1 = Json::array({step("Prepare", "complete"), step("Head 1", "running"), step("Head 2", "pending"), step("Calibrate", "pending")});
 panel = native::nozzle_scrub_panel_view(view(flow));
 assert(panel == shows(on_head_1, "Ready to clean the nozzles.", "Press Confirm to start.", ""));
 // Mounting: heading alone.
 flow.confirm(1);
 panel = native::nozzle_scrub_panel_view(view(flow));
 assert(panel == shows(on_head_1, "Mounting head 1...", "", ""));
 // Heating: the temperature is the panel value, in whole degrees.
 drain(flow);
 Json raw;
 s.scrub_head = 0;
 s.scrub_phase = "heating";
 s.target[0] = 160;
 raw = s.json();
 raw["heads"][0]["actual"] = 126.6;
 flow.observe(raw, 2);
 assert(view(flow).state == ScrubState::Heating);
 panel = native::nozzle_scrub_panel_view(view(flow));
 assert(panel == shows(on_head_1, "Heating head 1...", "", "", "127 / 160 \xc2\xb0""C"));
 // Unknown temperatures read "--".
 ScrubView unknown = view(flow);
 unknown.actual = std::nan("");
 unknown.target = std::nan("");
 assert(native::nozzle_scrub_panel_view(unknown)["value"] == "-- / -- \xc2\xb0""C");
 // Scrub: heading, body and note.
 heat(flow, s, 0, 160, 3);
 panel = native::nozzle_scrub_panel_view(view(flow));
 assert(panel == shows(on_head_1, "Scrub the nozzle on head 1", "Brush the nozzle tip until it is clean, then press Confirm.", "The nozzle is hot."));
 // Cooled, on the second head.
 flow.confirm(4);
 heat(flow, s, 1, 160, 5);
 flow.observe(s.json(), 5 + 600);
 assert(view(flow).state == ScrubState::Cooled && view(flow).head == 1);
 panel = native::nozzle_scrub_panel_view(view(flow));
 assert(panel == shows(on_head_2, "Head 2 has cooled.", "Press Confirm to reheat.", ""));
 // Cancelling and Finished share their text.
 flow.cancel(606);
 assert(view(flow).state == ScrubState::Cancelling);
 panel = native::nozzle_scrub_panel_view(view(flow));
 assert(panel == shows(on_head_2, "Cancelling...", "Cooling and returning head 2 to its dock. Offsets are unchanged.", ""));
 s.scrub_phase = "ended";
 flow.observe(s.json(), 607);
 assert(view(flow).state == ScrubState::Finished);
 assert(native::nozzle_scrub_panel_view(view(flow)) == panel);
 // Failed: the current step is marked failed; instruction and note, no heading.
 NozzleScrubFlow failed;
 Snapshot f;
 start(failed, f, 2, false);
 drain(failed);
 heat(failed, f, 0, 160, 1);
 failed.confirm(2);
 f.scrub_head = 1;
 f.scrub_phase = "failed";
 f.scrub_error = "Head 2 did not mount.";
 failed.observe(f.json(), 3);
 assert(view(failed).state == ScrubState::Failed);
 panel = native::nozzle_scrub_panel_view(view(failed));
 const Json failed_steps = Json::array({step("Prepare", "complete"), step("Head 1", "complete"), step("Head 2", "failed"), step("Calibrate", "pending")});
 assert(panel == shows(failed_steps, "", "Head 2 did not mount.", "The nozzle may still be hot."));
 // Calibrate: every earlier step complete, for one to four heads.
 for (unsigned heads = 1; heads <= 4; ++heads) {
  NozzleScrubFlow done;
  Snapshot d;
  start(done, d, heads, false);
  for (unsigned h = 0; h < heads; ++h) {
   heat(done, d, h, 160, 1);
   done.confirm(2);
  }
  assert(view(done).state == ScrubState::Calibrate);
  d.progress_head = 0;
  d.progress_phase = "height";
  done.observe(d.json(), 3);
  panel = native::nozzle_scrub_panel_view(view(done));
  Json steps = Json::array({step("Prepare", "complete")});
  for (unsigned h = 0; h < heads; ++h) steps.push_back({{"label", "Head " + std::to_string(h + 1)}, {"state", "complete"}});
  steps.push_back(step("Calibrate", "running"));
  // The per-head readings take the decisions container, one 36 px row per head.
  Json expected = shows(steps, ("Head 1 of " + std::to_string(heads)).c_str(), "Measuring nozzle height...", "Keep the door closed.");
  expected["decisions"] = true;
  expected["choices_height"] = 36 * heads;
  assert(panel == expected);
 }
 // Idle (closed flow): nothing to say and no decisions.
 NozzleScrubFlow idle;
 panel = native::nozzle_scrub_panel_view(view(idle));
 assert(panel["title"] == title && panel["heading"] == "" && panel["instruction"] == "" && panel["note"] == "" && panel["decisions"] == false && !panel.contains("value"));
}
}  // namespace
