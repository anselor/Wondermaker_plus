#include "native/status_store.hpp"
#include "native/case_light_status.hpp"
// SPDX-License-Identifier: GPL-3.0-or-later
#include "native/projection.hpp"
#include "native/wmp_openace_ui.hpp"
#include "native/resume_command.hpp"
#include "native/stock_statusbar_warnings.hpp"
#include "model.hpp"
#include <cassert>
#include <fstream>
using namespace wmp_ui;
static int light_calls, light_preference, light_doors;static long long light_at;
static void light_observation(int preference,int doors,long long at){++light_calls;light_preference=preference;light_doors=doors;light_at=at;}
int main(int argc,char**argv){
 {
  Json retired=Json::array({"openace: selecting T2 failed at unload: tip shaping was interrupted"});
  assert(native::stock_openace_console_warning("openace: selecting T6 failed..."));
  assert(native::stock_openace_console_warning("!! openace: selecting T6 failed..."));
  assert(!native::stock_openace_console_warning("!! ZRU-M005: Toolhead 2 runout/broken"));
  assert(!native::stock_openace_console_warning("B1 could not be loaded into Head 4."));
  // openACE unit-identity lines stay on the status bar as written.
  for(const auto*line:{"openace: ACE A has no recorded identity, so openACE cannot tell whether the ACE attached is it. Remove it and add the attached ACE again.",
                       "openace: a new ACE is attached (it would be ACE C). ACE A is not connected and keeps its slots and tools.",
                       "openace: ACE A and ACE B were saved with the same ACE identity; it stays with ACE A. Remove ACE B and add its ACE again.",
                       "openace: ACE B has no recorded identity, so openACE cannot tell whether the ACE attached is it. Remove it and add the attached ACE again."}){
   assert(native::openace_identity_notice(line)&&!native::stock_openace_console_warning(line));
   assert(!native::statusbar_warning_retired(line,retired));
  }
  assert(!native::openace_identity_notice("openace: selecting T6 failed..."));
  assert(native::statusbar_warning_retired("!! openace: selecting T2 failed at unload: tip...",retired));
  assert(!native::statusbar_warning_retired("openace: selecting T3 failed at unload: tip...",retired));
  assert(native::statusbar_warning_retired("openace: selecting T2 failed...",retired));
  retired.push_back("openace: selecting T2 failed at unload: tip jammed");
  assert(native::statusbar_warning_retired("openace: selecting T2 failed at unload: tip...",retired));
 }
 {
  using namespace native;
  assert(stock_runout_head("ZRU-M005: Toolhead 2 runout/broken. Click...")==1);
  assert(stock_runout_head("!! ZRU-M011: Filamento esgotado")==3);
  assert(stock_runout_head("openace: Filament ran out.")==-1);
  Json data={{"fresh",true},{"owner","openace"},{"session","ace"},
    {"job",{{"state","printing"}}},{"openace_progress",{{"session","ace"},
      {"operation",{{"id","selection"},{"kind","select"},{"result",nullptr}}}}}};
  assert(openace_runout_transition(data)&&stock_runout_notice_obsolete(1,data));
  data["openace_progress"]["session"]="old";
  assert(!openace_runout_transition(data));
  data["openace_progress"]["session"]="ace";
  data["job"]["state"]="paused";
  data["openace_progress"]["operation"]["result"]="stopped";
  data["openace_pause_attention"]={{"code","operation_failed"},{"resume",true}};
  assert(openace_runout_transition(data));
  data["openace_pause_attention"]["code"]="runout";
  assert(!openace_runout_transition(data));
  data["openace_resuming"]="filament";
  assert(openace_runout_transition(data));
  data.erase("openace_resuming");
  data["job"]["state"]="idle";
  assert(stock_runout_notice_obsolete(1,data)&&stock_runout_notice_obsolete(0,data));
  data["openace_attention"]="Filament requires inspection";
  assert(stock_runout_notice_obsolete(1,data)); // The canonical notice is independent.
  data["owner"]="standalone";
  assert(stock_runout_notice_obsolete(1,data));
  data["job"]["state"]="paused";
  assert(!stock_runout_notice_obsolete(1,data)); // Preserve an unrelated genuine runout.
  data["filament_operation"]={{"head","h1"},{"action","unload"},{"state","running"}};
  assert(stock_runout_notice_obsolete(1,data)&&!stock_runout_notice_obsolete(0,data));
  data["owner"]="openace";data["fresh"]=false;
  assert(stock_runout_notice_obsolete(1,data)); // An unchanged paused status is still current.
  data["job"]["state"]="idle";data.erase("filament_operation");
  assert(stock_runout_notice_obsolete(1,data)); // Idle status needs no recent publication.
  data["job"]["state"]="printing";
  assert(!stock_runout_notice_obsolete(1,data)); // A genuine runout during a print stays visible.
 }
 // openACE's live result ends a WM filament operation record that has not
 // caught up yet, so nothing keeps waiting or says "Stopping...".
 {
  Json status={{"wm_material",{{"session_id","helper"},{"filament_operation",{{"id","op-1"},{"head","h2"},{"action","load"},{"state","running"},{"cancel_requested",true}}}}},
   {"openace_progress",{{"session","42"},{"operation",{{"id","op-1"},{"kind","select"},{"head","h2"},{"result",nullptr}}}}}};
  Json ace={{"session_id",42},{"operation",nullptr}};
  auto view=native::project(status,ace,true,"unused");
  assert(view["filament_operation"]["state"]=="running"&&view["filament_operation"]["cancel_requested"]==true);
  status["openace_progress"]["operation"]["result"]="stopped";view=native::project(status,ace,true,"unused");
  assert(view["filament_operation"]["state"]=="failed"&&!view["filament_operation"].contains("cancel_requested"));
  status["openace_progress"]["operation"]["result"]="complete";view=native::project(status,ace,true,"unused");
  assert(view["filament_operation"]["state"]=="complete");
  status["openace_progress"]["operation"]["id"]="other";view=native::project(status,ace,true,"unused");
  assert(view["filament_operation"]["state"]=="running");
 }
 // openACE slot position (contract fixture openace_ui.slot_at_hub.json): only
 // "hub" is shown, only when the feature is advertised; a head's source
 // slot and any other value read as rest.
 if(argc>2){
  std::ifstream file(argv[2]);Json ui;file>>ui;
  auto sources=[](const Json&ui){
   std::map<std::string,bool> hub;
   const auto view=native::project(Json{{"extruder1",Json::object()}},native::openace_ui_projection(ui),true,"session");
   for(const auto&s:view.at("sources"))
    if(s.value("kind","")=="ace")hub[s.value("id","")]=s.value("at_hub",false);
   return hub;
  };
  auto hub=sources(ui);
  assert(hub.size()==4&&hub["ace0:0"]&&!hub["ace0:1"]&&!hub["ace0:2"]&&!hub["ace0:3"]);
  for(const auto*other:{"unknown","sideways"}){
   auto changed=ui;changed["units"][0]["slots"][0]["position"]=other;assert(!sources(changed)["ace0:0"]);
  }
  auto unadvertised=ui;auto&features=unadvertised["features"];
  features.erase(std::remove(features.begin(),features.end(),Json("slot_position")),features.end());
  assert(!sources(unadvertised)["ace0:0"]);
  auto absent=ui;absent["units"][0]["slots"][0].erase("position");assert(!sources(absent)["ace0:0"]);
 }
 // tools[].blocked is a code: it reaches the route as "blocked"; an unknown
 // code is logged, never shown.
 if(argc>2){
  std::ifstream file(argv[2]);Json ui;file>>ui;
  ui["tools"]["1"]["blocked"]="unit_disconnected";ui["tools"]["2"]["blocked"]="new_code";
  const auto ace=native::openace_ui_projection(ui);
  assert(ace.at("blocked_codes")==Json({{"1","unit_disconnected"},{"2","new_code"}}));
  const auto view=native::project(Json{{"extruder1",Json::object()}},ace,true,"session");
  for(const auto&route:view.at("routes")){
   if(route.at("id")=="T1")assert(route.at("blocked")=="unit_disconnected"&&!route.at("eligible").get<bool>());
   if(route.at("id")=="T2")assert(route.at("blocked")=="new_code"&&route.at("reason")=="Tool is blocked.");
  }
 }
 // Features, not versions: slot_at_hub is an openACE without step_message
 // and start_hold. A hold it reports is not projected and Resume retries as
 // before; with the int-2 features the hold and step line are read.
 if(argc>2){
  std::ifstream file(argv[2]);Json older;file>>older;
  older["job"]={{"active",true},{"paused_tool",1},{"resuming",nullptr},
   {"hold",{{"id","fil-1-2"},{"state","holding"},{"macro","START_PRINT"},{"tool",1},{"head","Head 2"},
            {"source","A1"},{"reason","Feed failed."},{"actions",Json::array({"resume","cancel","run"})}}}};
  const Json paused_status={{"extruder1",Json::object()},{"print_stats",{{"state","paused"}}},
   {"openace_progress",{{"session",older.at("session")},{"operation",{{"id","fil-1-2"},{"kind","select"},{"result",nullptr}}}}}};
  auto view=native::project(paused_status,native::openace_ui_projection(older),true,"session");
  assert(!view.contains("openace_hold")&&view["openace_step_message"]==false);
  view["fresh"]=true;view["recovery_tool_retry"]={{"message",""}};
  assert(native::resume_command_for(view)=="WMP_RECOVERY_RETRY_TOOL");
  auto int2=older;
  for(const auto*feature:{"tip_profiles","step_message","start_hold"})int2["features"].push_back(feature);
  int2["config_notice"]={{"code","config_notice"},{"head",nullptr},{"source",nullptr},{"tool",nullptr},
   {"message","openACE ignored 1 setting; see the list."},{"resume",false},{"detail","feed_retries is not used by this version."}};
  view=native::project(paused_status,native::openace_ui_projection(int2),true,"session");
  assert(view["openace_hold"]["id"]=="fil-1-2"&&view["openace_step_message"]==true);
  assert(view["openace_config_notice"]["message"]=="openACE ignored 1 setting; see the list.");
  view["fresh"]=true;view["recovery_tool_retry"]={{"message",""}};
  assert(native::resume_command_for(view)=="_WMP_OPENACE_HOLD_RESUME");
 }
 // A head holding part-way filament keeps its slot label and that slot's
 // filament summary (contract fixture openace_ui.unload_stuck.json).
 if(argc>3){
  std::ifstream file(argv[3]);Json ui;file>>ui;
  const auto view=native::project(Json{{"extruder1",Json::object()}},native::openace_ui_projection(ui),true,"session");
  const auto loaded=view.at("heads").at(0).at("loaded");
  assert(loaded.at("state")=="in_transit"&&loaded.at("source_label")=="A1");
  assert(loaded.at("transit_identity").at("color")=="#008060"&&loaded.at("transit_identity").at("material")=="PLA");
  // openace_ui.attention reaches the screen as published (DONE's OPENACE_RECOVER).
  assert(view.at("openace_ui_attention").at("code")=="unload_stuck"&&view.at("openace_ui_attention").at("head")=="h1");
 }
 // openACE unit-is-its-UID (int-11) fixtures: an editor unit row's
 // `unidentified` reaches the unit, a candidate carries its firmware UID, and
 // a candidate with a registered unit's UID is that unit coming back.
 if(argc>5){
  Json ui,editor;{std::ifstream file(argv[4]);file>>ui;}{std::ifstream file(argv[5]);file>>editor;}
  Json status={{"extruder",Json::object()},{"openace_editor",editor},{"openace_editor_supported",true}};
  auto view=native::project(status,native::openace_ui_projection(ui),true,"session");
  assert(view["units"].size()==2&&view["units"][0]["id"]=="ace0"&&view["units"][1]["id"]=="ace1");
  assert(!view["units"][0].contains("unidentified")&&view["units"][1]["unidentified"]==true);
  // A known UID is never offered; a null UID (not yet confirmed) is shown as identifying.
  assert(view["candidates"].size()==2&&view["candidates"][0]["uid"]=="uid:1a2b3c4d5e6f708192a3b4c5");
  assert(!view["candidates"][0].contains("identifying")&&view["candidates"][1]["identifying"]==true&&
   !view["candidates"][1].contains("uid")&&view["candidates"][1]["usb_serial"]=="5B5F011093");
  assert(view["candidates"][0]["name"]=="ACE C"&&view["candidates"][0]["usb_serial"]=="5B5F011090");
  assert(!view["capabilities"].contains("accept_replacement"));
  // int-10 rows: `replacement`, no `unidentified`, no candidate UID.
  auto int10=editor;
  for(auto&row:int10["units"]){row.erase("unidentified");row["replacement"]=true;}
  for(auto&candidate:int10["candidates"])candidate.erase("uid");
  status["openace_editor"]=int10;view=native::project(status,native::openace_ui_projection(ui),true,"session");
  for(const auto&unit:view["units"])assert(!unit.contains("unidentified"));
  assert(view["candidates"].size()==3&&!view["candidates"][0].contains("uid"));
  for(const auto&candidate:view["candidates"])assert(!candidate.contains("identifying"));
  // openace_ui unit rows with `unidentified` and `error`: openace_ui wins
  // over the editor row, and the error is projected as written.
  if(argc>6){
   Json rows;{std::ifstream file(argv[6]);file>>rows;}
   auto contrary=editor;contrary["units"]["ace0"]["unidentified"]=true;contrary["units"]["ace1"]["unidentified"]=false;
   status["openace_editor"]=contrary;view=native::project(status,native::openace_ui_projection(rows),true,"session");
   assert(view["units"][0]["unidentified"]==false&&view["units"][1]["unidentified"]==true);
   assert(view["units"][0]["error"]=="waiting: another ACE is being identified on its USB connection");
   assert(view["units"][1]["error"]=="ACE B has no recorded identity; remove it and add the attached ACE again");
   rows["units"][0]["error"]=nullptr;
   view=native::project(status,native::openace_ui_projection(rows),true,"session");
   assert(!view["units"][0].contains("error"));
  }
 }
 {
  Json ui={{"session","4"},{"config_revision",2},{"busy",nullptr},{"job",Json::object()},
   {"units",Json::array()},{"heads",Json::array()},{"tools",Json::object()},{"attention",nullptr}};
  bool refused=false;
  try {native::openace_ui_projection(ui);}catch(const std::runtime_error&){refused=true;}
  assert(refused);
  ui["features"]=Json::array({"feed_unit","unit_remove_unmap"});
  assert(native::openace_ui_projection(ui)["unit_remove_unmap"]==true);
  ui["heads"]=Json::array({{{"id","h2"},{"feed","unit"},{"state","empty"},
                            {"source",nullptr},{"sensor",false}}});
  assert(native::openace_ui_projection(ui)["loaded"]["h2"]["state"]=="empty");
  ui["heads"][0]["feed"]="direct";
  assert(native::openace_ui_projection(ui)["loaded"].contains("h2"));
  ui["units"]=Json::array({{{"id","ace0"},{"name","ACE 1"},{"connected",true},
   {"slots",Json::array({{{"index",0},{"head","h2"},{"present",true},
                         {"material","PLA"},{"color","#11aa55"},{"temp",215}}})}}});
  const auto inventory=native::project(Json{{"extruder2",Json::object()}},
                                       native::openace_ui_projection(ui),true,"session");
  assert(inventory["units"][0]["connected"]==true);
  assert(inventory["units"][0]["assignments"]["ace0:0"]=="h2");
  assert(inventory["sources"][1]["identity"]["color"]=="#11aa55");
  assert(inventory["heads"][0]["feed"]=="direct");
  assert(!inventory["sources"][1]["identity"].contains("transparent"));
  {
   // openACE clear filament: "transparent" true is carried with the RGB for
   // slots, loaded heads and editor rows; false and null are not.
   auto clear=ui;clear["units"][0]["slots"][0].update(Json{{"color","#FFFFFF"},{"transparent",true}});
   clear["heads"][0].update(Json{{"state","loaded"},{"source","ace0:0"},{"material","PLA"},{"color","#FFFFFF"},{"transparent",true},{"temp",215},{"sensor",true},{"can",Json::array()}});
   auto view=native::project(Json{{"extruder2",Json::object()}},native::openace_ui_projection(clear),true,"session");
   assert(view["sources"][1]["identity"]["transparent"]==true&&view["sources"][1]["identity"]["color"]=="#FFFFFF");
   assert(view["heads"][0]["loaded"]["identity"]["transparent"]==true);
   for(const auto&value:{Json(false),Json()}){
    clear["units"][0]["slots"][0]["transparent"]=value;
    view=native::project(Json{{"extruder2",Json::object()}},native::openace_ui_projection(clear),true,"session");
    assert(!view["sources"][1]["identity"].contains("transparent"));
   }
   assert(native::identity(Json{{"material","PLA"},{"color","#A0B0C0"},{"transparent",true}})["transparent"]==true);
   assert(!native::identity(Json{{"material","PLA"},{"color","#A0B0C0"},{"transparent","true"}}).contains("transparent"));
  }
  ui["heads"][0].update(Json{{"feed","unit"},{"state","in_transit"},{"source","ace0:0"},
                                  {"sensor",true},{"can",Json::array({"unload"})}});
  const auto interrupted=native::project(Json{{"extruder2",Json::object()}},
                                         native::openace_ui_projection(ui),true,"session");
  assert(interrupted["heads"][0]["loaded"]["unload_review_source"]=="ace0:0");
  assert(interrupted["sources"][1]["id"]=="ace0:0"&&interrupted["sources"][1]["available"]==true);
  {
   // REL-02: openACE's config notice reaches the screen whether or not it is
   // the attention (during a print it never is).
   auto noticed=ui;
   noticed["config_notice"]={{"code","config_notice"},{"head",nullptr},{"source",nullptr},{"tool",nullptr},
    {"message","openACE ignored 1 setting; see the list."},{"resume",false},{"detail","feed_retries is not used by this version."}};
   const auto shown=native::project(Json{{"extruder2",Json::object()}},native::openace_ui_projection(noticed),true,"session");
   assert(shown["openace_config_notice"]["message"]=="openACE ignored 1 setting; see the list.");
   assert(shown["openace_config_notice"]["detail"]=="feed_retries is not used by this version.");
   assert(!native::project(Json{{"extruder2",Json::object()}},native::openace_ui_projection(ui),true,"session").contains("openace_config_notice"));
  }
  {
   // RB-14: a start-up hold is projected while paused, and the retry button
   // sends the marked hold resume then; outside a hold it retries as before.
   auto held=ui;held["features"].push_back("start_hold");
   held["job"]={{"active",true},{"paused_tool",1},{"resuming",nullptr},{"tools",Json::object()},
    {"hold",{{"id","fil-1-2"},{"state","holding"},{"macro","START_PRINT"},{"tool",1},{"head","Head 2"},
             {"source","A1"},{"reason","Feed failed."},{"actions",Json::array({"resume","cancel","run"})}}}};
   auto paused=native::project(Json{{"extruder2",Json::object()},{"print_stats",{{"state","paused"}}}},
                               native::openace_ui_projection(held),true,"session");
   assert(paused["openace_hold"]["state"]=="holding");
   paused["fresh"]=true;paused["recovery_tool_retry"]={{"message",""}};
   assert(native::resume_command_for(paused)=="_WMP_OPENACE_HOLD_RESUME");
   paused.erase("openace_hold");
   assert(native::resume_command_for(paused)=="WMP_RECOVERY_RETRY_TOOL");
   paused.erase("recovery_tool_retry");
   assert(native::resume_command_for(paused)=="RESUME");
   paused["recovery_tool_retry"]={{"message",""}};paused["fresh"]=false;
   assert(native::resume_command_for(paused).empty());
   held["job"]["hold"]=nullptr;
   assert(!native::project(Json{{"extruder2",Json::object()},{"print_stats",{{"state","paused"}}}},
                           native::openace_ui_projection(held),true,"session").contains("openace_hold"));
  }
  Json discovered={{"extruder2",Json::object()},{"openace_editor_supported",true},
                   {"openace_unclaimed_candidates",1}};
  const auto pending=native::project(discovered,native::openace_ui_projection(ui),true,"session");
  assert(pending["openace_adoption_available"]==true&&pending["units"].size()==1);
  assert(pending["candidates"].empty());
  discovered["openace_editor"]={{"write_fence",1},{"units",Json::object()},{"heads",Json::object()},
   {"candidates",Json::array({{{"device","new-device"},{"usb_serial","test-serial"},{"claimed_by",nullptr}}})}};
  const auto adoptable=native::project(discovered,native::openace_ui_projection(ui),true,"session");
  assert(adoptable["capabilities"]["adopt"]==true&&adoptable["units"].size()==1);
  assert(adoptable["candidates"][0]["logical_name"]=="ace1");
  auto second=ui["units"][0];
  second["id"]="ace1";
  second["slots"][0]["color"]="#3388ff";
  ui["units"].push_back(second);
  discovered.erase("openace_editor");
  discovered["openace_unclaimed_candidates"]=0;
  const auto adopted=native::project(discovered,native::openace_ui_projection(ui),true,"session");
  assert(adopted["units"].size()==2&&adopted["sources"].size()==3);
  assert(adopted["sources"][2]["identity"]["color"]=="#3388ff");
  assert(adopted["openace_adoption_available"]==false&&adopted["candidates"].empty());
  ui["units"][0]["label"]="A";
  ui["units"][0]["slots"][0]["label"]="A1";
  ui["heads"][0]["source_label"]="A1";
  discovered["openace_editor"]={{"write_fence",1},{"units",Json::object()},{"heads",Json::object()},
   {"candidates",Json::array({{{"device","new-device"},{"usb_serial","test-serial"},
                              {"claimed_by",nullptr},{"label","C"}}})}};
  const auto labelled=native::project(discovered,native::openace_ui_projection(ui),true,"session");
  assert(labelled["units"][0]["id"]=="ace0"&&labelled["units"][0]["label"]=="A");
  assert(labelled["sources"][1]["id"]=="ace0:0"&&labelled["sources"][1]["name"]=="A1");
  assert(labelled["heads"][0]["loaded"]["source_label"]=="A1");
  assert(labelled["sources"][1]["present"]==true);
  ui["units"][0]["slots"][0]["present"]=false;
  const auto empty_slot=native::project(discovered,native::openace_ui_projection(ui),true,"session");
  assert(empty_slot["sources"][1]["present"]==false&&empty_slot["sources"][1]["name"]=="A1");
  assert(!empty_slot["sources"][0].contains("present"));
  assert(labelled["candidates"][0]["name"]=="ACE C"&&labelled["candidates"][0]["logical_name"]=="ace2");
  ui["heads"][0]["feed"]="ace";
  refused=false;
  try {native::openace_ui_projection(ui);}catch(const std::runtime_error&){refused=true;}
  assert(refused);
 }
 {
  using namespace wmp_ui::native;
  Json filament={{"owner","openace"},{"heads",Json::array({
   {{"id","h0"},{"loaded",{{"state","empty"}}}},
   {{"id","h1"},{"loaded",{{"state","loaded"},{"source","ace0:1"},{"identity",{{"material","PLA"}}}}}},
   {{"id","h2"},{"loaded",{{"state","unknown"}}}}
  })},{"sources",Json::array({{{"id","external:h1"},{"identity",{{"material","PETG"}}}}})}};
  assert(home_control_filament_type(filament,1)=="PLA");
  assert(home_control_filament_type(filament,0)=="Empty");
  assert(home_control_filament_type(filament,2)=="Unknown");
  assert(home_control_filament_type(filament,4)=="Unknown");
  filament["owner"]="standalone";
  filament["heads"][1]["loaded"]={{"state","loaded"},{"source","external:h1"},{"identity",{{"material","ASA"}}}};
  assert(home_control_filament_type(filament,1)=="ASA");
 }

 {
  using namespace wmp_ui::native;
  assert(heater_fields_only({})&&heater_fields_only({"extruder.target","extruder3.can_extrude"}));
  assert(!heater_fields_only({"extruder.temperature","wmp_screen.healthy"}));
  Json head={{"id","h2"}},heater={{"temperature",150.2},{"target",200},{"can_extrude",false}};
  assert(project_head_heat(head,heater));
  heater["temperature"]=150.9;
  assert(!project_head_heat(head,heater));
  heater["target"]=0;
  assert(project_head_heat(head,heater)&&head["actual"]==150&&head["target"]==0&&!head["can_extrude"].get<bool>());
  heater["can_extrude"]=true;
  assert(project_head_heat(head,heater)&&head["can_extrude"].get<bool>());
 }
 {
  // The status store computes freshness once per publication for the GUI.
  wmp_ui::native::StatusStore store;
  struct Cache{
   wmp_ui::native::StatusStore&store;wmp_ui::native::StatusViewer viewer;
   const Json&observe(const Json&source,std::int64_t received,std::int64_t now,std::uint64_t publication,std::uint64_t base=0){
    store.edit()=source;store.received(received);store.heater_base(base);
    while(store.publication()<publication)store.advance();
    return viewer.observe(store,now);
   }
   bool changed()const{return viewer.changed();}
  } cache{store,{}};
  Json source={{"fresh",true},{"printer_state","ready"},{"payload",Json::array({1,2,3})}};
  const auto&view=cache.observe(source,100,100,1);assert(cache.changed()&&view["fresh"]==true);
  const auto*payload=&view.at("payload").at(0);
  const auto&same=cache.observe(source,100,200,1);assert(!cache.changed()&&same["status_age_ms"]==100);
  assert(&same.at("payload").at(0)==payload); // No payload allocation on GUI-only ticks.
  const auto&heartbeat=cache.observe(source,150,200,1);assert(!cache.changed()&&heartbeat["status_age_ms"]==50);
  assert(&heartbeat.at("payload").at(0)==payload); // Receipt-only update retains nested model identity.
  cache.observe(source,100,2100,1);assert(!cache.changed());
  assert(cache.observe(source,100,2101,1)["fresh"]==false&&cache.changed());
  cache.observe(source,100,2200,1);assert(!cache.changed());
  assert(cache.observe(source,100,4101,1)["display_fresh"]==false&&cache.changed());
  assert(cache.observe(source,5000,5000,2)["fresh"]==true&&cache.changed());
  source["payload"][0]=4;assert(cache.observe(source,5000,5001,3)["payload"][0]==4&&cache.changed());
  assert(cache.observe(source,5000,4999,3)["fresh"]==false&&cache.changed());
  source["fresh"]=false;assert(cache.observe(source,5000,5002,4)["fresh"]==false&&cache.changed());
  source["fresh"]=true;source["heads"]=Json::array({{{"target",190}}});
  cache.observe(source,6000,6000,5);
  const auto*metadata=&cache.observe(source,6000,6000,5).at("payload").at(0);
  source["heads"][0]["target"]=0;
  source["receipts"]={{"local","done"}};
  const auto&heat=cache.observe(source,6001,6001,7,5);
  assert(heat.at("heads")==source.at("heads")&&heat.at("receipts")==source.at("receipts"));
  assert(&heat.at("payload").at(0)==metadata);
  source.erase("receipts");
  assert(!cache.observe(source,6002,6002,8,5).contains("receipts"));
  source["payload"][0]=12;
  assert(cache.observe(source,6003,6003,10,9).at("payload").at(0)==12);
  assert(source.count("status_age_ms")==0); // Shared input remains immutable.
 }

 {
  using namespace wmp_ui::native;
  assert(!publish_case_light_status(Json::object(),1,light_observation)&&light_calls==0);
  Json state={{"wmp_case_light",{{"policy_version",2},{"enabled",true}}},
    {"gcode_button Door_button1",{{"state","PRESSED"}}},
    {"gcode_button Door_button2",{{"state","RELEASED"}}}};
  assert(publish_case_light_status(state,42,light_observation));
  assert(light_calls==1&&light_preference==1&&light_doors==2&&light_at==42);
  state["wmp_case_light"]["enabled"]=false;
  state["gcode_button Door_button1"]["state"]="RELEASED";
  assert(publish_case_light_status(state,43,light_observation)&&light_preference==0&&light_doors==3);
  state["wmp_case_light"]["enabled"]=1;
  state.erase("gcode_button Door_button1");state.erase("gcode_button Door_button2");
  assert(publish_case_light_status(state,44,light_observation)&&light_preference==-1&&light_doors==-1);
  state["wmp_case_light"]["policy_version"]=1;
  assert(!publish_case_light_status(state,45,light_observation));
  invalidate_case_light_status(light_observation);assert(light_at==-1&&light_preference==-1&&light_doors==-1);
  state["wmp_case_light"]["policy_version"]=2;state["webhooks"]={{"state","shutdown"}};
  assert(!publish_case_light_status(state,46,light_observation)&&light_at==-1);
  Json subscribed={{"webhooks",{{"state","ready"}}},{"wmp_screen",{
    {"case_light",{{"policy_version",2},{"enabled",true}}},
    {"door_1","PRESSED"},{"door_2","PRESSED"}}}};
  publish_subscribed_case_light_status(subscribed,47,light_observation);
  assert(light_at==47&&light_preference==1&&light_doors==0);
  subscribed["wmp_screen"]["door_1"]="RELEASED";
  publish_subscribed_case_light_status(subscribed,48,light_observation);
  assert(light_at==48&&light_doors==1);
  subscribed["webhooks"]["state"]="shutdown";
  publish_subscribed_case_light_status(subscribed,49,light_observation);
  assert(light_at==-1&&light_doors==-1);

 }

 {Json raw_status={{"wm_material",{{"toolchange_pause",{{"manual_toolhead_available",true},{"manual_toolhead_reason",""}}}}}};
  const auto data=native::project(raw_status,Json::object(),false,"test");assert(data.at("toolchange_pause").at("manual_toolhead_available")==true);}

 assert(argc>=2&&argc<=7);std::ifstream input(argv[1]);Json raw;input>>raw;
 const auto profile=native::identity(raw["management"]["identity_settings"]["h0"]["values"]);
 assert(profile["nozzle_temp"]==210&&profile["nozzle_temp_min"]==190&&profile["nozzle_temp_max"]==220);
 assert(!native::identity(Json{{"nozzle_temp",0}}).contains("nozzle_temp"));
 Json status={{"webhooks",{{"state","ready"}}},{"print_stats",{{"state","standby"},{"filename",""}}},{"extruder",{{"temperature",28.4},{"target",0.0}}},{"extruder1",{{"temperature",31.2},{"target",220.0}}}};
 {
  auto sequenced=status;sequenced["wm_material"]={{"material_request_sequence_protocol",1},{"filament_request_sequence",1025},{"toolhead_request_sequence",2048}};
  // Request sequences are no longer read, even from an older printer.
  auto data=native::project(sequenced,Json::object(),false,"session");
  assert(!data.contains("material_request_sequence_protocol")&&!data.contains("filament_request_sequence")&&!data.contains("toolhead_request_sequence"));
 }
 {
  auto policy=status;policy["wm_material"]={{"filament_recipe_write_protocol",1},{"filament_recipe_write",{{"h0",{{"allowed",true},{"reason",""}}},{"h1",{{"allowed",false},{"reason","Head is used by print"}}}}}};
  auto data=native::project(policy,Json::object(),false,"session");data["job"]["state"]="printing";
  assert(filament_recipe_write_allowed(data,"h0")&&!filament_recipe_write_allowed(data,"h1"));
  assert(data["filament_recipe_write"]==policy["wm_material"]["filament_recipe_write"]);
  data["fresh"]=false;assert(!filament_recipe_write_allowed(data,"h0"));
  data["fresh"]=true;data["owner"]="openace";assert(!filament_recipe_write_allowed(data,"h0"));
 }
 {
  auto owner=raw;
  owner["loaded"]["h1"]={{"state","in_transit"},{"unload_review_source","ace0:2"}};
  auto hardware=status;
  hardware["wm_material"]["filament_presence"]["h1"]={{"state","empty"}};
  const auto data=native::project(hardware,owner,true,"session");
  assert(data["heads"][1]["loaded"]==Json({{"state","in_transit"},{"unload_review_source","ace0:2"}}));
 }
 // The print notice follows the current owner observation without changing job state.
 {
  auto printing=status;
  printing["print_stats"]={{"state","printing"},{"filename","job.gcode"}};
  auto owner=raw;
  owner["attention"]={{"code","runout_pending"},{"message","Slot 2 is running out."},{"head","h1"}};
  auto view=native::project(printing,owner,true,"session");
  assert(view["openace_print_notice"]=="Slot 2 is running out.");
  assert(view["openace_print_notice_head"]=="h1");
  assert(native::stock_openace_warning_caption(view)=="Slot 2 is running out.");
  assert(native::stock_openace_warning_caption(native::project(printing,owner,false,"session")).empty());
  assert(native::stock_openace_warning_caption(native::project(status,owner,true,"session"))=="Slot 2 is running out.");
  assert(!native::project(status,owner,true,"session").contains("openace_print_notice"));
  assert(!native::project(printing,owner,false,"session").contains("openace_print_notice"));
  owner["attention"]=nullptr;
  const auto cleared=native::project(printing,owner,true,"session");
  assert(!cleared.contains("openace_print_notice")&&native::stock_openace_warning_caption(cleared).empty());
  auto paused=printing;paused["print_stats"]["state"]="paused";
  owner["job"]=nullptr;
  assert(!native::project(paused,owner,true,"session").contains("openace_resuming"));
  owner["job"]={{"active",true},{"resuming","filament"}};
  assert(native::project(paused,owner,true,"session")["openace_resuming"]=="filament");
  owner["job"]["resuming"]="printer";
  assert(native::project(paused,owner,true,"session")["openace_resuming"]=="printer");
  assert(!native::project(printing,owner,true,"session").contains("openace_resuming"));
  owner["job"]["resuming"]=nullptr;
  assert(!native::project(paused,owner,true,"session").contains("openace_resuming"));
 }
 // Only current execution holds the printer; history remains visible for review.
 {
  auto owner=raw;
  const auto baseline=native::project(status,owner,true,"unused");
  owner["filament_repair"]=Json::array({
   {{"head","h0"},{"reason","Source path must be checked"},{"blocking_flags",Json::array({"CORRECTION_REQUIRED"})}},
   {{"head","h0"},{"reason","Source path must be checked"}},
   {{"head","h9"},{"reason","Not an installed head"}},
   {{"head","h1"},{"reason",false}},nullptr});
  auto view=native::project(status,owner,true,"unused");
  assert(view["filament_repairs"]==Json::array({{{"head","h0"},{"label","Head 1 needs attention"},{"reason","Source path must be checked"}}}));
  // Displaying an owner observation does not redefine admission or routing.
  for(const auto*key:{"capabilities","heads","routes","sources","operation"})assert(view[key]==baseline[key]);
  assert(native::project(status,owner,false,"unused")["filament_repairs"].empty());
  owner["filament_repair"]=Json::array({{{"head","h1"},{"reason",""}}});
  assert(native::project(status,owner,true,"unused")["filament_repairs"][0]["reason"]=="Unfinished filament operation.");
  for(const auto&bad:Json::array({nullptr,42,"invalid",Json::object()})){
   owner["filament_repair"]=bad;
   assert(native::project(status,owner,true,"unused")["filament_repairs"].empty());
  }
 }
 {
  const auto supported=native::project(status,raw,true,"unused");
  for(const auto*action:{"adopt","save_identity","save_unit"})assert(supported["capabilities"][action]==true);
  assert(!supported["capabilities"].contains("accept_replacement"));
  auto empty_owner=raw;empty_owner["units"]=Json::array();empty_owner["management"]["units"]=Json::object();
  empty_owner["management"]["add_candidates"]=Json::array({{{"expect_context",std::string(64,'b')},{"usb_serial","new-device"}}});
  const auto empty_view=native::project(status,empty_owner,true,"unused");
  assert(empty_view["units"].empty()&&empty_view["capabilities"]["adopt"]==true&&empty_view["candidates"].size()==1);
  for(const auto&value:Json::array({nullptr,0,2,true,"1",1.0})){
   auto owner=raw;owner["management"]["capabilities"]["version"]=value;
   auto view=native::project(status,owner,true,"unused");
   for(const auto*action:{"adopt","save_identity","save_unit"})assert(view["capabilities"][action]==false);
  }
  for(const auto&entry:std::map<std::string,std::string>{{"unit_add_expect_context","adopt"},{"identity_settings","save_identity"}}){
   auto owner=raw;owner["management"]["capabilities"].erase(entry.first);
   const auto view=native::project(status,owner,true,"unused");
   assert(view["capabilities"][entry.second]==false&&view["capabilities"]["save_unit"]==true);
   assert(view["units"]==supported["units"]&&view["candidates"]==supported["candidates"]);
  }
 }
 {
  auto owner=raw;owner["operation"]="load h0 from ace0:0";
  auto view=native::project(status,owner,true,"unused");
  assert(view["operation"]["state"]=="running");
  assert(view["operation"]["owner_detail"]==owner["operation"]);
  assert(!view["heater_manual_ready"].get<bool>());
  owner["operation"]=nullptr;view=native::project(status,owner,true,"unused");
  assert(view["operation"]["state"]=="idle");
  owner.erase("operation");view=native::project(status,owner,true,"unused");
  assert(view["operation"]["state"]=="unknown");
  view=native::project(status,owner,false,"standalone");
  assert(view["operation"].empty());
 }
 {
  auto current=status;
  current["wm_material"]={{"session_id","dryer-helper"},{"dryer_protocol",1},
   {"dryers",{{"ace0",{{"state","stop"},{"temperature_c",28},{"supported",true}}}}},
   {"dryer_operations",{{"ace0",{{"result",{{"state","acknowledged"}}}}}}}};
  auto view=native::project(current,raw,true,"unused");
  assert(view["dryer_session"]=="dryer-helper"&&view["dryer_protocol"]==1);
  assert(view["dryers"]["ace0"]["state"]=="stop");
  assert(view["dryer_operations"]["ace0"]["result"]["state"]=="acknowledged");
  auto ace_dryer=raw;
  ace_dryer["config_revision"]=8;
  ace_dryer["devices"]["units"]["ace0"]["connected"]=true;
  current["openace_dryer"]={{"session","ace-dryer"},{"units",{{"ace0",{
   {"state","holding"},{"temp",39},{"target",40},{"humidity",38},{"remaining_s",125},
   {"min",15},{"max",65},{"max_min",1440},{"policy",{{"feeding",true},{"limit",45}}}
  }}}}};
  view=native::project(current,ace_dryer,true,"unused");
  const auto&dryer=view.at("dryers").at("ace0");
  assert(dryer.at("policy").at("feeding")==true&&dryer.at("humidity_percent")==38);
  assert(dryer.at("remaining_seconds")==125&&dryer.at("target_c")==40);

  view=native::project(current,Json::object(),false,"standalone");
  assert(view["dryers"].empty()&&view["dryer_operations"].empty()&&view["dryer_protocol"]==0);
 }
 {
  // The public service replaces the legacy command path for ACE sources.
  auto current=status;
  current["wm_material"]={{"session_id","helper"},{"filament_service_protocol",1},
   {"openace_load_protocol",0},{"openace_unload_protocol",0}};
  auto view=native::project(current,raw,true,"unused");
  assert(view["capabilities"]["load"]==true&&view["capabilities"]["unload"]==true);
  assert(view["procedures"].empty()); // Plans come from review, not legacy status.
  view=native::project(current,Json::object(),false,"standalone");
  assert(view["capabilities"]["load"]==false&&view["capabilities"]["unload"]==false);
  current["wm_material"]["session_id"]="";
  view=native::project(current,raw,true,"unused");
  assert(view["capabilities"]["load"]==false&&view["capabilities"]["unload"]==false);
 }
 {
  Json receipt={{"session","old-helper"},{"id","load1"},{"head","h2"},{"action","load"},{"source","direct"},
   {"state","waiting"},{"cancel_requested",false},{"review",{{"backend_session","owner-session"}}},
   {"result",{{"client_session","old-helper"},{"request_id","load1"},{"operation_id","operation"},
    {"backend_session","owner-session"},{"head","h2"},{"action","load"},{"source","direct"},{"state","waiting"},
    {"waiting",{{"kind","insert_filament"}}}}}};
  auto current=status;current["wm_material"]={{"session_id","new-helper"},{"filament_service_protocol",1},{"filament_service",receipt},{"filament_service_hold",true},{"filament_service_error",""}};
  for(bool present:{false,true}){
   auto view=native::project(current,present?raw:Json::object(),present,"unused");
   if(!present){
    assert(view["filament_service"].empty()&&view["managed_operation_hold"]==false);
    continue;
   }
   assert(view["filament_service"]==receipt&&view["managed_operation_hold"]==true);
   assert(filament_service_blocked(view)&&!filament_identity_editable(view,"h2"));
   assert(filament_service_summary(view)=="Load - Head 3\nInsert filament");
   view["filament_service"]["cancel_requested"]=true;
   assert(filament_service_summary(view)=="Load - Head 3\nStopping...");
   view["fresh"]=false;assert(filament_service_summary(view)=="Filament change\nWaiting for printer status");
  }
  // Only a running or waiting record holds controls; any finished record,
  // complete or not, with or without its facts, is history.
  Json view={{"fresh",true},{"filament_service",receipt},{"filament_service_hold",false}};
  assert(filament_service_blocked(view));
  auto&record=view["filament_service"];
  for(const auto*state:{"complete","interrupted","recovered","refused","unknown","failed"}){
   record["state"]=state;record["result"]["state"]="other";
   assert(!filament_service_blocked(view)&&filament_service_summary(view).empty());
  }
  view["filament_service_error"]="Disk full";assert(!filament_service_blocked(view));
  for(const auto&bad:Json::array({Json(),3,"bad",Json::array()})){
   view={{"filament_service",bad}};assert(!filament_service_blocked(view));
  }
  assert(!filament_service_blocked(Json::object()));
 }
 {
  auto mapping_status=status;
  mapping_status["wm_material"]={{"session_id","helper"},{"tool_map_protocol",1},{"tool_map_available",true},{"tool_map_operation",{{"id","map1"},{"state","unknown"}}}};
  mapping_status["wm_material"]["extruder_service_reverse_heads"]={{"h2",true},{"h1",false}};
  const auto projected=native::project(mapping_status,raw,true,"unused");
  assert(step_reverse_available(projected,"h2")&&!step_reverse_available(projected,"h1"));
  assert(projected["capabilities"]["save_assignments"]==true&&projected["tool_map_session"]=="helper");
  assert(projected["tool_map_table"]==raw["default_tool_map"]&&projected["tool_map_operation"]["id"]=="map1");
  assert(native::project(mapping_status,Json::object(),false,"standalone")["capabilities"]["save_assignments"]==false);
  mapping_status["wm_material"]["tool_map_available"]=false;
  assert(native::project(mapping_status,raw,true,"unused")["capabilities"]["save_assignments"]==false);
 }
 // A different ACE is a new unit (openACE unit-is-its-UID): an observed
 // identity or accept context never offers a replacement on the screen.
 {
  auto ace=raw;const Json old_id={{"device","old"}},new_id={{"device","new"}};
  ace["management"]["units"]["ace0"]={{"accepted_identity",old_id},{"observed_identity",new_id},{"accept_context",std::string(64,'a')}};
  ace["management"]["capabilities"]["unit_accept_expect_context"]=1;ace["identity_persistence"]="saved";
  const auto projected=native::project(status,ace,true,"unused");
  assert(!projected["capabilities"].contains("accept_replacement")&&!projected.contains("unit_identity_persistence"));
  assert(projected["units"][0]["accepted_identity"]==old_id&&!projected["units"][0].contains("observed_identity")&&
   !projected["units"][0].contains("accept_context"));
  // Selective Moonraker queries return explicit null for absent legacy fields.
  for(const auto&value:Json::array({nullptr,0,true,Json::object(),Json::array()})){
   ace["identity_persistence"]=value;
   assert(native::project(status,ace,true,"unused")["heads"].size()==projected["heads"].size());
  }
 }
 // The printer prepares externally started jobs with either filament owner.
 {
  auto preparing=status;
  const Json progress={{"id","job-42"},{"active",true},{"phase","homing"}};
  preparing["wm_material"]["print_preparation"]=progress;
  for(bool managed:{false,true}){
   assert(native::project(preparing,raw,managed,"session")["print_preparation"]==progress);
  }
  preparing["wm_material"]["print_preparation"]=nullptr;
  assert(native::project(preparing,raw,true,"session")["print_preparation"]==Json::object());
 }
 // An idle print status cannot erase unresolved managed recovery/cancellation.
 for(const auto*key:{"print_cancel","recovery_attempt"}){
  for(const auto*state:{"pending","running","stopping"}){
   auto held=status;held["wm_material"][key]={{"state",state}};
   assert(native::project(held,Json::object(),false,"session")["managed_operation_hold"]==true);
  }
  const bool recovery=std::string(key)=="recovery_attempt";
  for(const auto*state:{"complete",recovery?"abandoned":"failed","unknown","stopped","unrecognized"}){
   auto settled=status;settled["wm_material"][key]={{"state",state}};
   assert(native::project(settled,Json::object(),false,"session")["managed_operation_hold"]==false);
  }
  auto wrong_terminal=status;wrong_terminal["wm_material"][key]={{"state",recovery?"failed":"abandoned"}};
  assert(native::project(wrong_terminal,Json::object(),false,"session")["managed_operation_hold"]==false);
  auto malformed=status;malformed["wm_material"][key]={{"state",3}};
  assert(native::project(malformed,Json::object(),false,"session")["managed_operation_hold"]==false);
 }
 // An error label is stopped only when the independent SD/pause facts agree.
 for(bool active:{false,true})for(bool paused:{false,true}){
  auto stopped=status;stopped["print_stats"]["state"]="error";
  stopped["virtual_sdcard"]={{"is_active",active}};stopped["pause_resume"]={{"is_paused",paused}};
  auto p=native::project(stopped,Json::object(),false,"session");
  assert(p["job"]["state"]==(paused?"paused":active?"printing":"idle"));
 }
 // openACE mode reads an error as idle only when pause and SD are both
 // reported false and no SD file is bound.
 {
  const auto ace_error=[&](Json pause,Json active,Json file){
   auto stopped=status;stopped["print_stats"]["state"]="error";
   stopped["pause_resume"]={{"is_paused",pause}};stopped["virtual_sdcard"]={{"is_active",active},{"file_path",file}};
   return native::project(stopped,raw,true,"session")["job"]["state"];
  };
  assert(ace_error(false,false,nullptr)=="idle");
  assert(ace_error(false,false,"/home/t13dp/printer_data/gcodes/part.gcode")=="error");
  assert(ace_error(true,false,nullptr)=="paused");
  assert(ace_error(true,false,"/home/t13dp/printer_data/gcodes/part.gcode")=="paused");
  assert(ace_error(false,true,nullptr)=="printing");
  // Missing pause or SD facts leave the error.
  assert(ace_error(nullptr,false,nullptr)=="error"&&ace_error(false,nullptr,nullptr)=="error");
  auto unreported=status;unreported["print_stats"]["state"]="error";
  assert(native::project(unreported,raw,true,"session")["job"]["state"]=="error");
 }
 // Managed maintenance uses the active recovery worker, independent of old records.
 {
  auto managed=status;
  managed["wm_material"]={{"recovery_restore_error","Saved recovery requires review"},
    {"print_cancel",{{"state","unknown"}}},
    {"recovery_attempt",{{"owner","openace"},{"state","failed"}}}};
  auto p=native::project(managed,raw,true,"session");
  assert(p["managed_operation_hold"]==false);
  assert(p["recovery_restore_error"]=="Saved recovery requires review");
  managed["wm_material"]["recovery_attempt"]["state"]="running";
  assert(native::project(managed,raw,true,"session")["managed_operation_hold"]==true);
  managed["wm_material"]["recovery_attempt"]["owner"]="standalone";
  assert(native::project(managed,raw,true,"session")["managed_operation_hold"]==false);
 }
 // Compact helper values replace bulk config/saved-variable objects for both owners.
 {
  auto damaged=status;
  damaged["wm_material"]={{"recovery_attempt",Json::object()},
                         {"recovery_restore_error","Saved recovery requires review"}};
  auto projected=native::project(damaged,Json::object(),false,"session");
  assert(projected["managed_operation_hold"]==false);
  assert(projected["recovery_restore_error"]=="Saved recovery requires review");
 }
 {
  auto compact=status;
  compact["wm_material"]={{"screen_status_protocol",1},{"heater_settings",{{"extruder",{{"min_temp",0},{"max_temp",300},{"nozzle_diameter",0.6}}}}},{"physical_mapping",Json::array({3,1,2,0})}};
  for(bool ace:{false,true}){
   auto projected=native::project(compact,raw,ace,"session");
   assert(projected["heater_limits"]["h0"]["max"]==300);
   assert(projected["heads"][0]["nozzle"]["diameter"]=="0.6 mm");
   if(!ace)assert(projected["physical_mapping"]==Json::array({3,1,2,0}));
  }
  auto old=native::project(compact,raw,false,"session");
  compact["wm_material"]["physical_mapping"][0]=2;
  auto changed=native::project(compact,raw,false,"session");
  assert(old["revision"]!=changed["revision"]);
  compact["wm_material"]["heater_settings"]=Json::object();
  assert(!native::project(compact,raw,false,"session")["capabilities"]["temperature"].get<bool>());
 }
 auto projected=native::project(status,raw,true,"standalone");
 assert(projected["owner"]=="openace");assert(projected["heads"].size()==2);assert(projected["heads"][0]["actual"]==28);
 assert(projected["heads"][0]["loaded"]["state"]=="unknown");assert(projected["sources"][0]["identity"]["brand"]=="Maker Co");
 StubBackend backend;App app(backend);app.update(projected);assert(app.data()["fresh"]==true);
 auto standalone=native::project(status,Json::object(),false,"session");assert(standalone["owner"]=="standalone");assert(standalone["units"].empty());assert(!standalone["capabilities"]["save_identity"].get<bool>());
 for(const auto*brand:{"Bambu Lab","Generic","WonderMaker","SUNLU","eSUN","Polymaker"})assert(std::find(standalone["brands"].begin(),standalone["brands"].end(),brand)!=standalone["brands"].end());
 for(const auto*material:{"PLA Silk","PVA","HIPS","PCTG","PA6","PA12","PP"})assert(std::find(standalone["materials"].begin(),standalone["materials"].end(),material)!=standalone["materials"].end());
 assert(std::find(projected["brands"].begin(),projected["brands"].end(),"Maker Co")!=projected["brands"].end());
 auto failed_status=status;failed_status["wmp_recovery"]={{"calibration_failed","PID failed"},{"calibration_active",false},{"calibration_checkpoint","abc"},{"calibration_session","cal-session"}};
 for(bool ace:{false,true}){auto failed=native::project(failed_status,ace?raw:Json::object(),ace,"session");assert(failed["calibration_checkpoint"]=="abc"&&failed["calibration_session"]=="cal-session");assert(failed["calibration_failed"]=="PID failed"&&!failed["calibration_active"].get<bool>());}
 {
  auto input=failed_status;
  Json editor={{"protocol",1},{"session","cal-session"},{"request",std::string(32,'a')},
   {"state","editing"},{"error",""},{"sequence",2},{"token",std::string(32,'b')},
   {"binding_valid",true},{"z_position",1.25},{"position",nullptr},{"private", "omit"}};
  input["wmp_recovery"]["probe_editor"]=editor;
  auto projected_editor=native::project(input,Json::object(),false,"session")["probe_editor"];
  assert(projected_editor["available"]==true&&projected_editor["z_position"]==1.25);
  assert(!projected_editor.contains("private"));
  assert(native::project(input,raw,true,"session")["probe_editor"]["available"]==false);
  for(const auto&bad:{Json(),Json::array(),Json("bad"),Json(1)})
   assert(native::probe_editor_status(bad,"cal-session",true)["available"]==false);
  for(const auto*key:{"protocol","session","request","state","sequence","binding_valid","token","z_position","position","stop_requested","stop_protocol","cleanup_available","failure_discard_available","action_refused"}){
   auto bad=editor;bad[key]=Json::object();
   assert(native::probe_editor_status(bad,"cal-session",true)["available"]==false);
  }
  auto conflict=editor;conflict["state"]="accepted";
  conflict["config_conflict"]={{"accepted_offset","1.5"},{"current_offset","2.0"},{"review",std::string(64,'d')}};
  assert(native::probe_editor_status(conflict,"cal-session",true)["config_conflict"]==conflict["config_conflict"]);
  for(const auto*key:{"accepted_offset","current_offset","review"}){
   auto bad=conflict;bad["config_conflict"][key]="nan";
   assert(native::probe_editor_status(bad,"cal-session",true)["available"]==false);
  }
  conflict["state"]="kept";conflict.erase("config_conflict");
  assert(native::probe_editor_status(conflict,"cal-session",true)["available"]==true);
  auto save_review=editor;save_review["state"]="save_review";save_review["save_review_required"]=true;
  assert(native::probe_editor_status(save_review,"cal-session",true)["save_review_required"]==true);
  save_review["save_review_protocol"]=2;save_review["save_review_sequence"]=1;save_review["save_review_confirmable"]=true;
  save_review["save_review"]={{"token",std::string(64,'a')},{"section","probe"},{"offset","1.25"},{"configuration_matches",true},{"outcome","review_required"}};
  save_review["save_review_result"]={{"session","cal-session"},{"request",save_review["request"]},{"sequence",1},{"action","REVIEW"},{"state","complete"},{"error",""}};
  assert(native::probe_editor_status(save_review,"cal-session",true)["save_review_result"]==save_review["save_review_result"]);
  for(const auto&change:{Json{{"sequence",0}},Json{{"action","SAVE"}},Json{{"session","old"}},Json{{"state","saved"}}}){
   auto bad=save_review;bad["save_review_result"].update(change);
   assert(native::probe_editor_status(bad,"cal-session",true)["available"]==false);
  }
  auto retained=save_review;retained["save_retain_protocol"]=1;
  retained["save_review"]["configuration_matches"]=false;retained["save_review"]["retainable"]=true;retained["save_review"]["loaded_offset"]="2.0";
  assert(native::probe_editor_status(retained,"cal-session",true)["save_review"]["retainable"]==true);
  retained["save_review"]["loaded_offset"]=nullptr;
  assert(native::probe_editor_status(retained,"cal-session",true)["available"]==false);
  auto compared=save_review;
  compared["save_review"]["differences"]=Json::array({{{"section","probe"},{"key","z_offset"},{"recorded","1.5"},{"disk",nullptr},{"loaded","2.0"}}});
  compared["save_review"]["difference_count"]=1;compared["save_review"]["pending_changes"]=false;
  assert(native::probe_editor_status(compared,"cal-session",true)["save_review"]["differences"]==compared["save_review"]["differences"]);
  compared["save_review"]["difference_count"]=0;
  assert(native::probe_editor_status(compared,"cal-session",true)["available"]==false);
  auto acknowledged=save_review;acknowledged["state"]="save_acknowledged";acknowledged["save_review_required"]=false;
  assert(native::probe_editor_status(acknowledged,"cal-session",true)["available"]==true);
  save_review["save_review_required"]="bad";
  assert(native::probe_editor_status(save_review,"cal-session",true)["available"]==false);
  auto stopping=editor;stopping["state"]="stopping";stopping["stop_requested"]=true;stopping["stop_protocol"]=1;
  auto stop_view=native::probe_editor_status(stopping,"cal-session",true);
  assert(stop_view["available"]==true&&stop_view["stop_requested"]==true&&stop_view["stop_protocol"]==1);
  auto failed=editor;failed["state"]="failed";failed["receipt_state"]="preparation_failed";failed["cleanup_available"]=true;
  auto cleanup_view=native::probe_editor_status(failed,"cal-session",true);
  assert(cleanup_view["available"]==true&&cleanup_view["cleanup_available"]==true);
  failed.erase("receipt_state");failed["cleanup_available"]=false;failed["failure_discard_available"]=true;
  assert(native::probe_editor_status(failed,"cal-session",true)["failure_discard_available"]==true);
  auto rejected=editor;rejected["state"]="rejected";rejected["action_refused"]=true;
  assert(native::probe_editor_status(rejected,"cal-session",true)["action_refused"]==true);
  auto stale=editor;stale["session"]="old";
  assert(native::probe_editor_status(stale,"cal-session",true)["available"]==false);
  editor["binding_valid"]=false;
  assert(native::probe_editor_status(editor,"cal-session",true)["binding_valid"]==false);
 }
 {
  const std::string attempt_request(32,'c');
  Json scrub={{"protocol",1},{"head",2},{"phase","heating"},{"target",160.0},{"error",""},{"request",attempt_request}};
  Json progress={{"protocol",1},{"head",-1},{"phase","homing"},{"request",attempt_request}};
  auto input=status;input["wmp_recovery"]={{"nozzle_scrub",scrub},{"calibration_progress",progress}};
  for(bool ace:{false,true}){
   auto projected_scrub=native::project(input,ace?raw:Json::object(),ace,"session");
   assert(projected_scrub["nozzle_scrub"]==scrub&&projected_scrub["calibration_progress"]==progress);
  }
  auto failed=input;failed["wmp_recovery"]["nozzle_scrub"]["phase"]="failed";failed["wmp_recovery"]["nozzle_scrub"]["error"]="Head 3 did not mount.";
  assert(native::project(failed,Json::object(),false,"session")["nozzle_scrub"]==failed["wmp_recovery"]["nozzle_scrub"]);
  const Json unavailable={{"phase","unavailable"}};
  assert(native::project(status,Json::object(),false,"session")["nozzle_scrub"]==unavailable);
  assert(native::project(status,Json::object(),false,"session")["calibration_progress"]==unavailable);
  for(const auto&change:{Json{{"protocol",2}},Json{{"protocol","1"}},Json{{"head",4}},Json{{"head",-2}},Json{{"head",1.5}},Json{{"phase","positioned"}},Json{{"phase",1}},Json{{"target","160"}},Json{{"error",nullptr}}}){
   auto bad=input;bad["wmp_recovery"]["nozzle_scrub"].update(change);
   assert(native::project(bad,Json::object(),false,"session")["nozzle_scrub"]==unavailable);
  }
  for(const auto*key:{"protocol","head","phase","target","error","request"}){
   auto bad=input;bad["wmp_recovery"]["nozzle_scrub"].erase(key);
   assert(native::project(bad,Json::object(),false,"session")["nozzle_scrub"]==unavailable);
  }
  for(const auto&change:{Json{{"protocol",0}},Json{{"head",4}},Json{{"head","1"}},Json{{"phase","heating"}},Json{{"phase",nullptr}}}){
   auto bad=input;bad["wmp_recovery"]["calibration_progress"].update(change);
   assert(native::project(bad,Json::object(),false,"session")["calibration_progress"]==unavailable);
  }
  // request: the attempt's 32 lowercase hexadecimal characters, or "" when none.
  for(const auto*key:{"nozzle_scrub","calibration_progress"}){
   auto none=input;none["wmp_recovery"][key]["request"]="";
   assert(native::project(none,Json::object(),false,"session")[key]==none["wmp_recovery"][key]);
   for(const auto&bad_request:{Json(std::string(31,'c')),Json(std::string(33,'c')),Json(std::string(32,'C')),Json(std::string(32,'g')),Json(1),Json(),Json::object()}){
    auto bad=input;bad["wmp_recovery"][key]["request"]=bad_request;
    assert(native::project(bad,Json::object(),false,"session")[key]==unavailable);
   }
  }
  {auto bad=input;bad["wmp_recovery"]["calibration_progress"].erase("request");
   assert(native::project(bad,Json::object(),false,"session")["calibration_progress"]==unavailable);}
  for(const auto&bad_value:{Json(),Json::array(),Json("homing"),Json(1)}){
   auto bad=input;bad["wmp_recovery"]["nozzle_scrub"]=bad_value;bad["wmp_recovery"]["calibration_progress"]=bad_value;
   auto projected_bad=native::project(bad,Json::object(),false,"session");
   assert(projected_bad["nozzle_scrub"]==unavailable&&projected_bad["calibration_progress"]==unavailable);
  }
  for(const auto*phase:{"idle","mounting","position","height","docking"}){
   auto good=input;good["wmp_recovery"]["calibration_progress"]={{"protocol",1},{"head",3},{"phase",phase},{"request",attempt_request}};
   assert(native::project(good,Json::object(),false,"session")["calibration_progress"]==good["wmp_recovery"]["calibration_progress"]);
  }
 }
 {
  // Open doors: bit n while door switch n+1 reports RELEASED; -1 without any
  // door state or while Klipper is not ready.
  const auto doors=[](const Json&in){return native::project(in,Json::object(),false,"session")["doors"];};
  assert(doors(status)==-1);
  auto both=status;both["gcode_button Door_button1"]={{"state","PRESSED"}};both["gcode_button Door_button2"]={{"state","RELEASED"}};
  assert(doors(both)==2);
  both["gcode_button Door_button1"]["state"]="RELEASED";assert(doors(both)==3);
  both["gcode_button Door_button1"]["state"]="PRESSED";both["gcode_button Door_button2"]["state"]="PRESSED";assert(doors(both)==0);
  {auto one=status;one["gcode_button Door_button1"]={{"state","RELEASED"}};assert(doors(one)==1);}
  {auto bad=both;bad["gcode_button Door_button1"]["state"]="open";bad["gcode_button Door_button2"]=Json("RELEASED");assert(doors(bad)==-1);}
  {auto down=both;down["gcode_button Door_button2"]["state"]="RELEASED";down["webhooks"]["state"]="shutdown";assert(doors(down)==-1);}
 }
 {
  // Nozzle touch status and the measured/measuring progress fields.
  const std::string attempt_request(32,'c');
  Json touch={{"protocol",2},{"request",attempt_request},{"heads",Json::array({0,1,2,3})},{"flagged",Json::array({1,3})},{"restore","none"}};
  Json progress={{"protocol",1},{"head",2},{"phase","height"},{"request",attempt_request}};
  auto input=status;input["wmp_recovery"]={{"nozzle_touch",touch},{"calibration_progress",progress}};
  // heads entries that are not objects are left out.
  const Json expected_touch={{"protocol",2},{"request",attempt_request},{"heads",Json::array()},{"flagged",Json::array({1,3})},{"restore","none"}};
  assert(native::project(input,Json::object(),false,"session")["nozzle_touch"]==expected_touch);
  // Protocol 1 (the per-group rule) and any other protocol project to an empty object.
  for(const auto&protocol:{Json(1),Json(3),Json(2.0),Json("2"),Json()}){
   auto other=input;other["wmp_recovery"]["nozzle_touch"]["protocol"]=protocol;
   assert(native::project(other,Json::object(),false,"session")["nozzle_touch"]==Json::object());
  }
  {
   // Per-head readings: head, centres, centre_span and flagged. Malformed
   // entries and repeated heads are left out; anything but a list projects
   // to an empty list.
   const Json one={{"head",1},{"centres",3},{"centre_span",0.0062},{"flagged",false}};
   auto good=input;
   good["wmp_recovery"]["nozzle_touch"]["heads"]=Json::array({{{"head",0},{"centres",0},{"centre_span",0},{"flagged",false}},one,
                                                              {{"head",3},{"centres",5},{"centre_span",0.0217},{"flagged",true},{"extra",1}}});
   assert(native::project(good,Json::object(),false,"session")["nozzle_touch"]["heads"]==Json::array({
    {{"head",0},{"centres",0},{"centre_span",0},{"flagged",false}},one,{{"head",3},{"centres",5},{"centre_span",0.0217},{"flagged",true}}}));
   for(const auto&change:{Json{{"head",4}},Json{{"head",-1}},Json{{"head",1.5}},Json{{"head","1"}},Json{{"head",true}},Json{{"head",nullptr}},
                          Json{{"centres",-1}},Json{{"centres",1.5}},Json{{"centres","3"}},Json{{"centres",true}},
                          Json{{"centre_span",-0.001}},Json{{"centre_span","0.006"}},Json{{"centre_span",true}},Json{{"centre_span",nullptr}},
                          Json{{"flagged",1}},Json{{"flagged","true"}},Json{{"flagged",nullptr}}}){
    auto entry=one;entry.update(change);
    auto bad=input;bad["wmp_recovery"]["nozzle_touch"]["heads"]=Json::array({entry,{{"head",2},{"centres",1},{"centre_span",0.001},{"flagged",false}}});
    const auto projected=native::project(bad,Json::object(),false,"session")["nozzle_touch"];
    assert(projected["heads"]==Json::array({{{"head",2},{"centres",1},{"centre_span",0.001},{"flagged",false}}}));
    assert(projected["flagged"]==Json::array({1,3})&&projected["restore"]=="none");
   }
   for(const auto*key:{"head","centres","centre_span","flagged"}){
    auto entry=one;entry.erase(key);
    auto bad=input;bad["wmp_recovery"]["nozzle_touch"]["heads"]=Json::array({entry});
    assert(native::project(bad,Json::object(),false,"session")["nozzle_touch"]["heads"]==Json::array());
   }
   // Entries of the earlier protocol carry none of the fields.
   {auto old=input;old["wmp_recovery"]["nozzle_touch"]["heads"]=Json::array({{{"head",1},{"groups",3},{"spread_max",0.0062},{"over",0},{"discards",1},{"flagged",false}}});
    assert(native::project(old,Json::object(),false,"session")["nozzle_touch"]["heads"]==Json::array());}
   {auto twice=input;twice["wmp_recovery"]["nozzle_touch"]["heads"]=Json::array({one,{{"head",1},{"centres",9},{"centre_span",0.5},{"flagged",true}}});
    assert(native::project(twice,Json::object(),false,"session")["nozzle_touch"]["heads"]==Json::array({one}));}
   for(const auto&not_list:{Json(),Json::object(),Json("heads"),Json(1)}){
    auto bad=input;bad["wmp_recovery"]["nozzle_touch"]["heads"]=not_list;
    const auto projected=native::project(bad,Json::object(),false,"session")["nozzle_touch"];
    assert(projected["heads"]==Json::array()&&projected["flagged"]==Json::array({1,3}));
   }
   {auto absent=input;absent["wmp_recovery"]["nozzle_touch"].erase("heads");
    assert(native::project(absent,Json::object(),false,"session")["nozzle_touch"]["heads"]==Json::array());}
  }
  assert(native::project(input,Json::object(),false,"session")["calibration_progress"]==progress);
  assert(native::project(status,Json::object(),false,"session")["nozzle_touch"]==Json::object());
  for(const auto*restore:{"none","done","failed"}){
   auto good=input;good["wmp_recovery"]["nozzle_touch"]["restore"]=restore;
   assert(native::project(good,Json::object(),false,"session")["nozzle_touch"]["restore"]==restore);
  }
  for(const auto&flagged:{Json::array(),Json::array({0}),Json::array({0,1,2,3})}){
   auto good=input;good["wmp_recovery"]["nozzle_touch"]["flagged"]=flagged;
   assert(native::project(good,Json::object(),false,"session")["nozzle_touch"]["flagged"]==flagged);
  }
  {auto none=input;none["wmp_recovery"]["nozzle_touch"]["request"]="";
   assert(native::project(none,Json::object(),false,"session")["nozzle_touch"]["request"]=="");}
  for(const auto&bad_flagged:{Json::array({4}),Json::array({-1}),Json::array({1,1}),Json::array({3,1}),Json::array({1.5}),Json::array({"1"}),Json::array({true}),Json::array({0,1,2,3,3}),Json::array({0,1,2,3,4}),Json("1"),Json(1),Json::object(),Json()}){
   auto bad=input;bad["wmp_recovery"]["nozzle_touch"]["flagged"]=bad_flagged;
   assert(native::project(bad,Json::object(),false,"session")["nozzle_touch"]==Json::object());
  }
  for(const auto&change:{Json{{"restore","unknown"}},Json{{"restore",1}},Json{{"restore",nullptr}},Json{{"protocol",1}},Json{{"protocol","2"}},Json{{"request",std::string(31,'c')}},Json{{"request",std::string(32,'C')}},Json{{"request",1}}}){
   auto bad=input;bad["wmp_recovery"]["nozzle_touch"].update(change);
   assert(native::project(bad,Json::object(),false,"session")["nozzle_touch"]==Json::object());
  }
  for(const auto*key:{"protocol","request","flagged","restore"}){
   auto bad=input;bad["wmp_recovery"]["nozzle_touch"].erase(key);
   assert(native::project(bad,Json::object(),false,"session")["nozzle_touch"]==Json::object());
  }
  for(const auto&bad_value:{Json(),Json::array(),Json("none"),Json(1)}){
   auto bad=input;bad["wmp_recovery"]["nozzle_touch"]=bad_value;
   assert(native::project(bad,Json::object(),false,"session")["nozzle_touch"]==Json::object());
  }
  // measured and measuring are projected when present; absent they stay absent.
  {auto good=input;good["wmp_recovery"]["calibration_progress"]["measured"]=Json::array({0,2});good["wmp_recovery"]["calibration_progress"]["measuring"]=true;
   assert(native::project(good,Json::object(),false,"session")["calibration_progress"]==good["wmp_recovery"]["calibration_progress"]);}
  {auto good=input;good["wmp_recovery"]["calibration_progress"]["measured"]=Json::array();good["wmp_recovery"]["calibration_progress"]["measuring"]=false;
   assert(native::project(good,Json::object(),false,"session")["calibration_progress"]==good["wmp_recovery"]["calibration_progress"]);}
  for(const auto&bad_measured:{Json::array({4}),Json::array({1,1}),Json::array({2,1}),Json::array({1.5}),Json::array({0,1,2,3,3}),Json("0"),Json::object(),Json()}){
   auto bad=input;bad["wmp_recovery"]["calibration_progress"]["measured"]=bad_measured;bad["wmp_recovery"]["calibration_progress"]["measuring"]=false;
   assert(native::project(bad,Json::object(),false,"session")["calibration_progress"]==Json({{"phase","unavailable"}}));
  }
  for(const auto&bad_measuring:{Json(1),Json("true"),Json(),Json::array()}){
   auto bad=input;bad["wmp_recovery"]["calibration_progress"]["measured"]=Json::array();bad["wmp_recovery"]["calibration_progress"]["measuring"]=bad_measuring;
   assert(native::project(bad,Json::object(),false,"session")["calibration_progress"]==Json({{"phase","unavailable"}}));
  }
 }
 {
  // Attempt status: only the protocol values of offsets are projected, and
  // early_save_available only as a boolean; anything else reads as false.
  Json attempt={{"protocol",1},{"session",std::string(32,'a')},{"request",std::string(32,'c')},{"state","failed"},{"error","x"},
   {"next",3},{"earlier_results",true},{"offset_stage",true}};
  assert(native::calibration_attempt_result(attempt).size()==5);
  for(const auto*value:{"none","measured","stopped"}){
   attempt["offsets"]=value;const auto projected=native::calibration_attempt_result(attempt);
   assert(projected.size()==6&&projected["offsets"]==value);
  }
  for(const auto&bad:{Json("saved"),Json(1),Json(),Json::object()}){
   attempt["offsets"]=bad;assert(native::calibration_attempt_result(attempt).size()==5);
  }
  for(const bool value:{true,false}){
   attempt["offsets"]="stopped";attempt["early_save_available"]=value;const auto projected=native::calibration_attempt_result(attempt);
   assert(projected.size()==7&&projected["early_save_available"].is_boolean()&&projected.value("early_save_available",!value)==value);
  }
  for(const auto&bad:{Json(1),Json("true"),Json(),Json::object()}){
   attempt["early_save_available"]=bad;const auto projected=native::calibration_attempt_result(attempt);
   assert(!projected.contains("early_save_available")&&!projected.value("early_save_available",false));
  }
  // The fields pass through project() with the attempt.
  attempt["early_save_available"]=true;
  auto input=status;input["wmp_recovery"]={{"calibration_attempt_protocol",1},{"calibration_attempt",attempt}};
  const auto projected=native::project(input,Json::object(),false,"session")["calibration_attempt"];
  assert(projected.size()==7&&projected["offsets"]=="stopped"&&projected["early_save_available"]==true&&projected["state"]=="failed");
  // A refused attempt is projected: the scrub flow stops on it.
  attempt["state"]="refused";
  assert(native::calibration_attempt_result(attempt)["state"]=="refused");
  // Cleanup that held the head is projected for every operation that reports it.
  attempt["state"]="failed";attempt["cancel_requested"]=true;
  attempt["cancel_cleanup"]={{"state","complete"},{"offsets","not_needed"},{"park","held"},{"error",""}};
  for(const auto&operation:{Json("calibration"),Json("home"),Json("bed_level")}){
   attempt["operation"]=operation;
   assert(native::calibration_attempt_result(attempt)["cancel_cleanup"]==attempt["cancel_cleanup"]);
  }
 }
 auto position_status=status;position_status["wm_material"]["filament_position"]={{"ready",false},{"reason","Z position is unknown"}};
 auto standalone_position=native::project(position_status,Json::object(),false,"position-session");
 assert(standalone_position["filament_position"]==position_status["wm_material"]["filament_position"]);
 auto ace_position=native::project(position_status,raw,true,"position-session");
 assert(!ace_position.contains("filament_position"));
 auto thermal_status=status;
 thermal_status["wm_material"]={{"filament_sequence_protocol",1},{"filament_procedures",Json::array({{{"head","h0"},{"action","load"},{"source","external:h0"},{"description","Prepare head"},{"temperature_description","Load temperature: 245 C. Material transition."},{"target",245},{"transition_note","Material transition."}}})}};
 auto thermal_projected=native::project(thermal_status,Json::object(),false,"session");
 assert(thermal_projected["procedures"][0]["target_temperature"]=="245"&&thermal_projected["procedures"][0]["transition_note"]=="Material transition.");
 assert(thermal_projected["procedures"][0]["temperature_description"]=="Load temperature: 245 C. Material transition.");
 assert(!thermal_projected["procedures"][0].contains("token")); // Plans need no token.
 {
  auto tokened=thermal_status;tokened["wm_material"]["filament_procedures"][0]["token"]="review-token";
  assert(!native::project(tokened,Json::object(),false,"session")["procedures"][0].contains("token"));
 }
 App thermal_app(backend);thermal_app.update(thermal_projected);assert(thermal_app.data()["fresh"]==true);
 auto head_service_status=status;
 head_service_status["wm_material"]={{"toolhead_action_protocol",1},{"toolhead_service_available",false}};
 assert(native::project(head_service_status,raw,true,"session")["capabilities"]["toolhead_action"]==false);
 assert(native::project(head_service_status,Json::object(),false,"session")["capabilities"]["toolhead_action"]==true);
 head_service_status["wm_material"]["toolhead_service_available"]=true;
 assert(native::project(head_service_status,raw,true,"session")["capabilities"]["toolhead_action"]==true);
 assert(native::project(head_service_status,raw,true,"session")["toolhead_paused_available"]==false);
 head_service_status["wm_material"]["toolhead_paused_available"]=true;
 assert(native::project(head_service_status,raw,true,"session")["toolhead_paused_available"]==true);
 assert(native::project(head_service_status,Json::object(),false,"session")["toolhead_paused_available"]==false);
 auto removal_status=status;
 removal_status["wm_material"]={{"session_id","helper"},{"unit_removal_protocol",1},{"unit_removal_available",true},{"unit_removal_previews",{{"ace0",{{"allowed",true}}}}}};
 assert(native::project(removal_status,raw,true,"session")["capabilities"]["remove_unit"]==false);
 auto removal_ace=raw;removal_ace["unit_remove_unmap"]=true;
 auto removal_projected=native::project(removal_status,removal_ace,true,"session");
 assert(removal_projected["capabilities"]["remove_unit"]==true&&!removal_projected.contains("unit_removal_previews"));
 auto removal_absent=native::project(removal_status,Json::object(),false,"session");
 assert(removal_absent["capabilities"]["remove_unit"]==false&&!removal_absent.contains("unit_removal_previews"));
 auto import_status=status;import_status["wm_material"]={{"profile_import_protocol",1},{"filament_catalogue",Json::array({{{"name","Saved preset"}}})}};
 auto deferred=native::project(import_status,Json::object(),false,"session");assert(deferred["capabilities"]["profile_import"]==false&&deferred["filament_catalogue"].empty());
 raw["management"]["units"]["ace0"]=Json::object();raw["management"]["source_settings"]["ace0:0"]=Json::object();
 raw["units"]=Json::array({{{"id","ace0"},{"name","Front ACE"},{"connected",false}}});
 raw["default_tool_map"]={{"7",{{"head","h1"},{"unit","ace0"},{"slot",0}}}};
 projected=native::project(status,raw,true,"session");assert(projected["units"][0]["assignments"]["ace0:0"]=="h1");assert(projected["sources"].back()["available"]==false);assert(projected["sources"].back()["slot"]==0);
 raw["devices"]["units"]["ace0"]={{"connected",true}};assert(native::project(status,raw,true,"session")["units"][0]["connected"]==true);
 raw["loaded"]["h1"]={{"state","loaded"},{"verified",false},{"identity",{{"material","PETG"},{"vendor","Actual brand"},{"color","#abcdef"}}},{"destination",{{"head","h1"},{"unit","ace0"},{"slot",0}}}};
 auto observed=native::project(status,raw,true,"session");assert(observed["heads"][1]["loaded"]["source"]=="ace0:0");assert(observed["heads"][1]["loaded"]["identity"]["brand"]=="Actual brand");
 assert(projected["revision"]!=observed["revision"]); // connection availability changed
 auto prior=observed["revision"];status["extruder"]["temperature"]=35.0;assert(native::project(status,raw,true,"session")["revision"]==prior);
 raw["default_tool_map"]["7"]["head"]="h0";assert(native::project(status,raw,true,"session")["revision"]!=prior);
 // A selected extruder is not physical attachment evidence, including openACE.
 status["toolhead"]={{"extruder","extruder1"}};auto mounting=native::project(status,raw,true,"session");assert(mounting["heads"][1]["active"]==false);assert(mounting["heads"][1]["mounting"]=="Attachment unknown");
 status["wm_material"]={{"attachment",{{"state","attached"},{"head","h1"}}}};mounting=native::project(status,raw,true,"session");assert(mounting["heads"][1]["active"]==true);assert(mounting["heads"][1]["mounting"]=="Mounted");assert(mounting["heads"][0]["mounting"]=="Not mounted");
 App mounted(backend);mounted.update(mounting);assert(mounted.data()["fresh"]==true);
 raw["management"]["add_candidates"]=Json::array({{{"expect_context",std::string(64,'a')},{"usb_serial","device-ABC"},{"usb_path","1-2.3"}}});
 auto discovered=native::project(status,raw,true,"session");assert(discovered["candidates"][0]["context"]==std::string(64,'a'));assert(discovered["candidates"][0]["device_label"]=="USB serial: device-ABC · 1-2.3");
 App discovery(backend);discovery.update(discovered);assert(discovery.data()["fresh"]==true);
 raw["management"]["add_candidates"][0]["usb_serial"]=nullptr;assert(native::project(status,raw,true,"session")["candidates"][0]["device_label"]=="USB path: 1-2.3");

 auto flags=status;
 flags["wm_material"]["session_id"]="flags-session";
 flags["wm_material"]["filament_presence"]["h1"]={{"state","loaded"},{"evidence","sensor"},{"session","flags-session"}};
 flags["wm_material"]["filament_loaded"]["h1"]={{"state","empty"},{"sensor_present",true},{"evidence","sensor"},{"session","flags-session"}};
 auto waiting=native::project(flags,Json::object(),false,"flags-session");
 assert(waiting["heads"][1]["loaded"]["state"]=="empty");
 assert(waiting["heads"][1]["loaded"]["sensor_present"]==true);
 for(const auto&route:waiting["routes"])assert(!route.value("eligible",true));
 flags["wm_material"]["filament_loaded"]["h1"]["state"]="loaded";
 auto loaded_routes=native::project(flags,Json::object(),false,"flags-session")["routes"];
 for(const auto&route:loaded_routes)assert(route.value("eligible",false)==(route.value("head","")=="h1"));
 auto ace_waiting=raw;ace_waiting["loaded"]["h1"]={{"state","empty"}};
 assert(native::project(flags,ace_waiting,true,"session")["heads"][1]["loaded"]["state"]=="empty");

}
