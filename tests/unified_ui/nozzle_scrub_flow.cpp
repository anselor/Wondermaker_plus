#include "native/nozzle_scrub_flow.hpp"
#include "native/nozzle_scrub_view.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <vector>
using namespace wmp_ui;
using native::NozzleScrubFlow;
using native::ScrubChoice;
using native::ScrubMark;
using native::ScrubOutcome;
using native::ScrubState;
using native::ScrubView;

namespace {
const std::string kSession(32, 'a');
const std::string kRequest(32, 'c'), kOldRequest(32, 'd');

// Projected snapshot with per-head temperatures and the two scrub status keys.
// request is the attempt the scrub and progress status belong to. A non-empty
// failed is the backend's failure latch and marks attempt_request as failed.
// A non-empty refused marks attempt_request as refused with that error.
struct Snapshot {
 bool fresh = true, active = false;
 std::string refused;
 std::string session = kSession, failed, request = kRequest, attempt_request = kRequest;
 int scrub_head = -1;
 std::string scrub_phase = "idle", scrub_error;
 int progress_head = -1;
 std::string progress_phase = "idle";
 double actual[4] = {25, 25, 25, 25}, target[4] = {0, 0, 0, 0};
 unsigned heads = 4;
 // calibration_progress measured and measuring; nozzle_touch for touch_request
 // (absent when touch is false) with the per-head readings touch_heads.
 std::vector<unsigned> measured, flagged;
 bool measuring = false, touch = true;
 std::string touch_request = kRequest, restore = "none";
 Json touch_heads = Json::array();
 int doors = 0;                                    // open doors, bit n for door n+1; -1 unknown
 Json json() const {
  Json out = {{"fresh", fresh}, {"calibration_session", session}, {"calibration_failed", failed}, {"calibration_active", active},
              {"heads", Json::array()}, {"doors", doors},
              {"calibration_attempt", {{"protocol", 1}, {"session", session}, {"request", attempt_request},
                                       {"state", !refused.empty() ? "refused" : failed.empty() ? "pending" : "failed"},
                                       {"error", !refused.empty() ? refused : failed}}},
              {"nozzle_scrub", {{"protocol", 1}, {"head", scrub_head}, {"phase", scrub_phase}, {"target", 160.0}, {"error", scrub_error}, {"request", request}}},
              {"calibration_progress", {{"protocol", 1}, {"head", progress_head}, {"phase", progress_phase}, {"request", request},
                                        {"measured", measured}, {"measuring", measuring}}}};
  if (touch) out["nozzle_touch"] = {{"protocol", 2}, {"request", touch_request}, {"heads", touch_heads}, {"flagged", flagged}, {"restore", restore}};
  for (unsigned i = 0; i < heads; ++i)
   out["heads"].push_back({{"id", "h" + std::to_string(i)}, {"actual", int(actual[i])}, {"target", int(target[i])}});
  return out;
 }
};

// Screen content for the flow's current state.
ScrubView view(const NozzleScrubFlow& flow) { return native::nozzle_scrub_view(flow.facts()); }

std::vector<std::string> drain(NozzleScrubFlow& flow) {
 std::vector<std::string> out;
 std::string command;
 while (flow.next_command(command)) out.push_back(command);
 return out;
}

// Opens a brush run, confirms Prepare, binds it to kRequest and reaches the
// offset stage.
void start(NozzleScrubFlow& flow, Snapshot& s, unsigned heads, bool combined, double now = 0) {
 s.heads = heads;
 flow.open(heads, combined, kSession);
 flow.observe(s.json(), now);
 assert(flow.confirm(now));
 flow.bind(kRequest);
 assert(view(flow).state == ScrubState::StockChecks);
 assert(!flow.hold());
 flow.offset_stage_reached(now);
}

// Backend reports head h mounted at the scrub position and heated to target.
void heat(NozzleScrubFlow& flow, Snapshot& s, unsigned h, double actual, double now) {
 s.scrub_head = int(h);
 s.scrub_phase = "heating";
 s.target[h] = 160;
 s.actual[h] = actual;
 flow.observe(s.json(), now);
}
}  // namespace

#include "nozzle_scrub_flow_first_pass.hpp"
#include "nozzle_scrub_flow_recheck.hpp"
#include "nozzle_scrub_flow_view.hpp"

int main() {
 {
  ScrubView prepare{};
  prepare.state=ScrubState::Prepare;
  const Json current={{"fresh",true},{"xy_probe_height",11.2}};
  native::nozzle_scrub_probe_height(prepare,current);
  assert(native::nozzle_scrub_panel_view(prepare)["note"]=="X/Y side-probing base height 11.200 mm");
  prepare.note.clear();
  native::nozzle_scrub_probe_height(prepare,{{"fresh",false},{"xy_probe_height",11.2}});
  assert(prepare.note.empty());
  prepare.state=ScrubState::Scrub;
  native::nozzle_scrub_probe_height(prepare,current);
  assert(prepare.note.empty());
 }
 // Out-of-band cancellation waits for its own cleanup receipt; it queues no END.
 {
  NozzleScrubFlow flow;Snapshot snapshot;
  flow.open(2,false,kSession);flow.observe(snapshot.json(),0);assert(flow.confirm(0));flow.bind(kRequest);
  assert(flow.cancel_out_of_band(1));assert(flow.facts().state==ScrubState::Cancelling);
  std::string command;assert(!flow.next_command(command));
  flow.send_failed("_WMP_SCRUB_HEAD T=0",1);assert(!flow.next_command(command));
  auto data=snapshot.json();data["calibration_attempt"]["state"]="failed";data["calibration_attempt"]["cancel_requested"]=true;
  flow.observe(data,2);assert(flow.facts().state==ScrubState::Cancelling);
  data["calibration_attempt"]["cancel_cleanup"]={{"state","complete"},{"offsets","restored"},{"park","parked"},{"error",""}};
  data["calibration_attempt"]["request"]=kOldRequest;flow.observe(data,3);assert(flow.facts().state==ScrubState::Cancelling);
  data["calibration_attempt"]["request"]=kRequest;flow.observe(data,4);
  assert(flow.facts().state==ScrubState::Finished&&flow.outcome()==ScrubOutcome::Skip);
  assert(flow.facts().offsets_unchanged&&!flow.next_command(command));
 }
 prepare_defaults_to_brush_and_exact_text();
 blob_choice_never_holds();
 offsets_only_run_skips_return_prompt();
 combined_run_shows_return_prompt();
 head_sequence_commands();
 heating_shows_temperature();
 scrub_at_157_5();
 timeout_after_600_seconds_cools_and_offers_reheat();
 external_target_clear_during_heating_becomes_cooled();
 double_confirm_queues_one_command();
 three_heads();
 stale_status_disables_confirm();
 session_change_while_held_releases_with_skip();
 cancel_mid_scrub_queues_end_and_skips();
 backend_failure_shows_one_sentence_and_back();
 failure_during_probing_skips_the_rest();
 calibrate_progress_text();
 cancelling_times_out_after_60_seconds_stale();
 cancelling_times_out_after_refused_end();
 stale_status_for_120_seconds_cancels_then_fails();
 fresh_status_resets_stale_timer();
 send_failure_after_last_confirm_sends_end_and_skips();
 send_failure_with_attention_on_sends_only_end();
 second_send_failure_on_end_fails_with_hot_note();
 send_failure_never_mounts_next_head();
 user_cancel_drops_queued_head_and_heat();
 failed_note_absent_before_scrub_started();
 stale_failed_status_from_previous_attempt_is_ignored();
 stale_ended_status_from_previous_attempt_is_ignored();
 status_for_bound_request_fails_normally();
 never_admitted_run_cancels_after_120_seconds();
 cancelling_bound_pauses_while_backend_is_executing();
 cancelling_absolute_cap_after_300_seconds();
 refused_attempt_with_foreign_scrub_status_stops();
 refused_attempt_with_own_scrub_status_stops_with_hot_note();
 refused_attempt_without_own_scrub_status_stops_without_hot_note();
 refused_attempt_during_calibrate_stops();
 panel_view_for_every_state();
 recheck_entered_only_with_flags_fresh_status_and_brush_run();
 recheck_save_releases_with_proceed();
 recheck_cancel_restores_then_ends_and_skips();
 recheck_clean_visits_only_flagged_heads();
 recheck_head_one_flagged_remeasures_every_head();
 recheck_other_head_flagged_remeasures_only_it();
 remeasure_sends_next_only_after_measured_and_idle();
 recheck_repeats_when_a_head_is_flagged_again();
 cancel_during_remeasure_waits_for_the_running_command_then_restores();
 cancel_during_repeat_heating_drops_next_heat_and_restores();
 cancel_during_repeat_scrub_cools_docks_and_restores();
 stale_status_in_recheck_releases_after_the_limit_without_restore();
 stale_limit_overtakes_cancel_waiting_for_remeasure();
 restart_during_repeat_stops_without_restore();
 recheck_view_texts_for_one_two_and_four_heads();
 recheck_requests_attention_and_releases_it_on_each_choice();
 recheck_decides_only_on_final_flags();
 remeasure_starts_without_first_pass_progress();
 cancelling_text_names_a_mounted_head_and_unchanged_offsets_only();
 restore_send_failure_clears_the_restore_request();
 restart_in_recheck_and_remeasure_stops_without_restore();
 calibrate_shows_each_heads_readings();
 readings_ignore_heads_outside_the_run();
 remeasure_resets_a_heads_row();
 touch_stops_attention_once();
 recheck_shows_each_heads_readings();
 door_opening_stops_attention();
 door_open_before_the_signal_keeps_it_on();
 return_prompt_and_recheck_signal_stops_and_returns();
}
