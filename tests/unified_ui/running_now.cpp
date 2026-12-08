// SPDX-License-Identifier: GPL-3.0-or-later
// RunningNow registry and its sources; no LVGL.
#include "native/running_now_sources.hpp"
#include "native/ui/procedure_view.hpp"
#include "native/projection.hpp"
#include "native/loopback_http.hpp"
#include "native/status_feed.hpp"
#include <cassert>
#include <iostream>
using namespace wmp_ui;using namespace wmp_ui::native;

static Json ace_data(const Json&result,const std::string&id="op-1"){
 Json op={{"id",id},{"kind","select"},{"head","h3"},{"source","ace1:0"},{"result",result},
  {"phases",Json::array({{{"key","feed"},{"state",result.is_null()?"active":"done"}}})}};
 return {{"fresh",true},{"owner","openace"},{"session","s"},{"job",{{"state","idle"}}},
  {"sources",Json::array({{{"id","ace1:0"},{"slot",0},{"unit",1},{"label","B1"}}})},
  {"heads",Json::array({{{"id","h3"},{"loaded",{{"state","empty"}}}}})},
  {"openace_progress",{{"session","s"},{"operation",op}}}};
}

int main(){
 // Registry: running clears on success; a failure stays until viewed; the
 // icon is the entry's own for one entry and generic for several.
 {
  RunningNow r;
  r.begin();r.running("a","Load - Head 1","filament");r.end();
  assert(r.entries().size()==1&&r.icon()=="filament"&&r.badge().empty()&&r.tap()=="a");
  const auto g=r.generation();
  r.begin();r.running("a","Load - Head 1","filament");r.end();
  assert(r.generation()==g); // Unchanged: nothing to redraw.
  r.begin();r.end();
  assert(r.empty()); // Not reported: finished well.

  r.begin();r.running("a","A","filament");r.running("b","B","head");r.end();
  assert(r.icon()==RunningNow::busy&&r.tap().empty()); // Several: generic icon, tap opens the list.
  r.begin();r.failed("a","A","filament");r.running("b","B","head");r.end();
  assert(r.badge()=="failed");
  r.begin();r.end();
  assert(r.entries().size()==1&&r.find("a")&&r.find("a")->state==RunningState::failed); // Kept until viewed.
  r.begin();r.failed("a","A","filament");r.end();assert(r.badge()=="failed");
  r.viewed("a");assert(r.empty());
  r.begin();r.failed("a","A","filament");r.end();assert(r.empty()); // Still reported: stays viewed.

  // A result never seen running (old status after a screen restart) raises nothing.
  RunningNow fresh;fresh.begin();fresh.failed("old","Old","filament");fresh.end();assert(fresh.empty());
  // A failure on screen in its own view counts as viewed.
  fresh.begin();fresh.running("c","C");fresh.end();
  fresh.begin();fresh.failed("c","C","busy",true);fresh.end();assert(fresh.empty());
  // A new run of the same key is not hidden by an earlier viewed failure.
  fresh.begin();fresh.running("c","C");fresh.end();
  fresh.begin();fresh.failed("c","C");fresh.end();assert(fresh.badge()=="failed");

  RunningNow save;save.begin();save.save("save-calibration","Save calibration","calibration");save.end();
  assert(save.badge()=="save"&&save.tap()=="save-calibration");
  save.begin();save.end();assert(save.empty());
 }
 // openACE: a running Load shows; complete clears; a stopped one seen
 // running keeps a badge until viewed; stale status changes nothing.
 {
  RunningNow r;RunningNowFacts f;
  report_running_now(r,ace_data(nullptr),f);
  assert(r.entries().size()==1&&r.entries()[0].key=="openace:op-1"&&r.entries()[0].label=="Loading B1 into Head 4");
  assert(r.icon()=="filament");
  auto stale=ace_data("stopped");stale["fresh"]=false;
  report_running_now(r,stale,f);assert(r.entries().size()==1&&r.entries()[0].state==RunningState::running);
  report_running_now(r,ace_data("stopped"),f);assert(r.badge()=="failed");
  f.openace_shown="op-1";report_running_now(r,ace_data("stopped"),f);assert(r.empty());
  f.openace_shown.clear();report_running_now(r,ace_data("stopped"),f);assert(r.empty());
  report_running_now(r,ace_data(nullptr,"op-2"),f);report_running_now(r,ace_data("complete","op-2"),f);assert(r.empty());
  // A result from before this process never raises a badge.
  RunningNow restarted;report_running_now(restarted,ace_data("failed","op-3"),f);assert(restarted.empty());
 }
 // WM+ procedures: direct Load/Unload, the coordinated service (which hides
 // the openACE row on its head) and mounting.
 {
  RunningNow r;RunningNowFacts f;
  Json data={{"fresh",true},{"owner","standalone"},{"job",{{"state","idle"}}},
   {"filament_operation",{{"id","f1"},{"head","h0"},{"action","unload"},{"state","running"}}},
   {"toolhead_operation",{{"id","t1"},{"head","h2"},{"action","take"},{"state","running"}}}};
  report_running_now(r,data,f);
  assert(r.entries().size()==2&&r.find("filament:f1")->label=="Unload - Head 1"&&r.find("toolhead:t1")->label=="Mount Head 3");
  assert(r.find("toolhead:t1")->icon=="head"&&r.icon()==RunningNow::busy);
  data["filament_operation"]["state"]="complete";data["toolhead_operation"]["state"]="failed";
  report_running_now(r,data,f);assert(r.entries().size()==1&&r.badge()=="failed");
  f.procedure_shown="t1";report_running_now(r,data,f);assert(r.empty());

  auto ace=ace_data(nullptr);
  ace["filament_service"]={{"id","svc"},{"head","h3"},{"action","load"},{"state","waiting"}};
  RunningNow s;report_running_now(s,ace,RunningNowFacts{});
  assert(s.entries().size()==1&&s.entries()[0].key=="service:svc"&&s.entries()[0].label=="Load - Head 4");
  // The WM+ record of an openACE operation is the same operation: one row.
  auto mirrored=ace_data(nullptr,"same");
  mirrored["filament_operation"]={{"id","same"},{"head","h3"},{"action","load"},{"state","running"}};
  RunningNow m;report_running_now(m,mirrored,RunningNowFacts{});assert(m.entries().size()==1);
 }
 // Calibration: running while its worker is out; a failed result waiting
 // on the vendor page keeps a badge; a good result clears.
 {
  RunningNow r;RunningNowFacts f;Json data={{"fresh",true},{"job",{{"state","idle"}}}};
  f.calibration="running";report_running_now(r,data,f);assert(r.find("calibration")&&r.icon()=="calibration");
  f.calibration="result";report_running_now(r,data,f);assert(r.empty());
  f.calibration="running";report_running_now(r,data,f);
  f.calibration="result";data["calibration_attempt"]={{"state","failed"}};report_running_now(r,data,f);assert(r.badge()=="failed");
  f.calibration_shown=true;report_running_now(r,data,f);assert(r.empty());
 }
 // Nozzle scrub: while it reports, its entry stands for the calibration run
 // (one entry, the calibration icon). A finished scrub clears; a failed one
 // keeps a badge until seen. The calibration run stays known as running, so
 // its own failure after the scrub still shows.
 {
  RunningNow r;RunningNowFacts f;Json data={{"fresh",true},{"job",{{"state","idle"}}}};
  f.calibration="running";report_running_now(r,data,f);assert(r.tap()=="calibration");
  f.scrub="running";report_running_now(r,data,f);
  assert(r.entries().size()==1&&r.tap()=="nozzle-scrub"&&r.icon()=="calibration"&&r.find("nozzle-scrub")->label=="Nozzle scrub"&&r.badge().empty());
  f.scrub.clear();report_running_now(r,data,f);assert(r.entries().size()==1&&r.tap()=="calibration");
  f.calibration="result";data["calibration_attempt"]={{"state","failed"}};report_running_now(r,data,f);assert(r.tap()=="calibration"&&r.badge()=="failed");
  f.calibration_shown=true;report_running_now(r,data,f);assert(r.empty());
 }
 {
  RunningNow r;RunningNowFacts f;Json data={{"fresh",true},{"job",{{"state","idle"}}}};
  f.calibration="running";f.scrub="running";report_running_now(r,data,f);assert(r.tap()=="nozzle-scrub");
  // The scrub stopped while it was not on screen; the worker returned with a failed result.
  f.calibration="result";f.scrub="failed";data["calibration_attempt"]={{"state","failed"}};report_running_now(r,data,f);
  assert(r.entries().size()==1&&r.tap()=="nozzle-scrub"&&r.badge()=="failed");
  // Seen on screen: the badge goes; BACK ends the scrub, and the calibration result is on its page.
  f.scrub_shown=true;report_running_now(r,data,f);assert(r.empty());
  f.scrub.clear();f.scrub_shown=false;f.calibration_shown=true;report_running_now(r,data,f);assert(r.empty());
  // A scrub failure never seen running raises nothing.
  RunningNow fresh;RunningNowFacts g;g.scrub="failed";report_running_now(fresh,data,g);assert(fresh.empty());
 }
 // attention: running and waiting on the person. Badge priority: failed,
 // then attention, then save. Unreported, it clears like running; a later
 // failure of the same operation still shows.
 {
  RunningNow r;r.begin();r.attention("a","A","calibration");r.end();
  assert(r.badge()=="attention"&&r.tap()=="a"&&r.icon()=="calibration"&&r.find("a")->state==RunningState::attention);
  r.begin();r.running("a","A","calibration");r.end();assert(r.badge().empty());
  r.begin();r.attention("a","A");r.save("s","S");r.end();assert(r.badge()=="attention");
  r.begin();r.attention("a","A");r.save("s","S");r.running("b","B");r.end();
  r.begin();r.attention("a","A");r.save("s","S");r.failed("b","B");r.end();assert(r.badge()=="failed");
  r.viewed("b");assert(r.badge()=="attention");
  r.begin();r.end();assert(r.empty());
  r.begin();r.attention("c","C");r.end();r.begin();r.failed("c","C");r.end();assert(r.badge()=="failed");
 }
 // The scrub waiting on the person: its entry carries the attention badge.
 {
  RunningNow r;RunningNowFacts f;Json data={{"fresh",true},{"job",{{"state","idle"}}}};
  f.calibration="running";f.scrub="attention";report_running_now(r,data,f);
  assert(r.entries().size()==1&&r.tap()=="nozzle-scrub"&&r.badge()=="attention");
  f.scrub="running";report_running_now(r,data,f);assert(r.badge().empty()&&r.tap()=="nozzle-scrub");
 }
 // covered(): an operation another entry stands for has no entry of its
 // own but stays known as running, so its later failure still shows.
 {
  RunningNow r;r.begin();r.running("a","A");r.end();
  r.begin();r.covered("a");r.end();assert(r.empty());
  r.begin();r.failed("a","A");r.end();assert(r.badge()=="failed");
  // A failure is not covered: it stays until viewed.
  r.begin();r.covered("a");r.end();assert(r.badge()=="failed");
  r.viewed("a");assert(r.empty());
 }
 // Save calibration: pending calibration sections from configfile, on an
 // idle printer, until discarded; a changed set shows again.
 {
  Json configfile={{"save_config_pending",true},{"save_config_pending_items",{
   {"bed_mesh default",{{"points","0, 0"}}},{"bed_mesh wmp_print",Json::object()},{"probe",Json::object()},
   {"input_shaper",Json::object()},{"extruder1",Json::object()}}}};
  const auto sections=calibration_pending_sections(configfile);
  assert(sections==Json::array({"bed_mesh default","extruder1","input_shaper"}));
  configfile["save_config_pending"]=false;assert(calibration_pending_sections(configfile).empty());
  assert(calibration_pending_sections(Json()).empty());

  RunningNow r;RunningNowFacts f;Json data={{"fresh",true},{"job",{{"state","complete"}}},{"calibration_pending",sections}};
  report_running_now(r,data,f);assert(r.badge()=="save"&&r.tap()=="save-calibration"&&r.icon()=="calibration");
  data["job"]["state"]="printing";report_running_now(r,data,f);assert(r.empty());
  data["job"]["state"]="idle";f.calibration="running";report_running_now(r,data,f);assert(!r.find("save-calibration"));
  f.calibration.clear();f.discarded=sections;report_running_now(r,data,f);assert(r.empty());
  // After Discard drops the mesh, the rest stays quiet; a new result shows again.
  data["calibration_pending"]=Json::array({"input_shaper"});report_running_now(r,data,f);assert(r.empty());
  data["calibration_pending"]=Json::array({"heater_bed","input_shaper"});report_running_now(r,data,f);assert(r.badge()=="save");
 }
 // Status: configfile's pending fields are subscribed, queried and projected.
 {
  assert(MoonrakerStatusFeed::selection(Json::array({"wmp_screen","configfile"})).at("configfile")==
   Json::array({"save_config_pending","save_config_pending_items"}));
  assert(wmp_openace::UnifiedLoopbackHttp::allowed_query("/printer/objects/query?configfile=save_config_pending,save_config_pending_items"));
 }
 // Procedure views register through report_procedure: running while it runs,
 // a failure until seen, nothing once done.
 {
  RunningNow r;RunningNowFacts f;Procedure p;p.title="Loading B1 into Head 4";p.running_key="openace:op";p.running_icon="filament";
  f.views.push_back([&](RunningNow&reg){report_procedure(reg,p,false);});
  Json data={{"fresh",true},{"job",{{"state","idle"}}}};
  report_running_now(r,data,f);assert(r.find("openace:op")&&r.find("openace:op")->label=="Loading B1 into Head 4"&&r.icon()=="filament");
  p.state=ProcedureState::held;report_running_now(r,data,f);assert(r.find("openace:op")->state==RunningState::running);
  p.state=ProcedureState::failed;report_running_now(r,data,f);assert(r.badge()=="failed");
  p.state=ProcedureState::done;report_running_now(r,data,f);assert(r.badge()=="failed"); // Kept until seen.
  r.viewed("openace:op");assert(r.empty());
  Procedure unregistered;f.views={[&](RunningNow&reg){report_procedure(reg,unregistered,false);}};
  report_running_now(r,data,f);assert(r.empty());
 }
 std::cout<<"running_now ok\n";
}
