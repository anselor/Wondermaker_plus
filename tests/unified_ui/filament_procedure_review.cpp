// SPDX-License-Identifier: GPL-3.0-or-later
#include "native/filament_procedure_review.hpp"
#include <cassert>
using namespace wmp_ui;using namespace wmp_ui::native;
struct RecordingBackend:Backend{
 unsigned calls=0;Request request;bool throws=false;
 std::string unavailable(const std::string&)const override{return "";}
 Receipt submit(const Request&r)override{++calls;request=r;if(throws)throw std::runtime_error("uncertain");return {"one","pending","Queued"};}
};
int main(){
 for(const auto*owner:{"standalone","openace"}){
  Json source={{"id","source-a"},{"head","h2"},{"available",true},{"identity",{{"material","PLA"},{"color","#aaaaaa"}}}};
  Json plan={{"head","h2"},{"source","source-a"},{"action","load"},{"revision","rev"},{"target_temperature","210"}};
  Json data={{"owner",owner},{"session","session"},{"revision","rev"},{"fresh",true},{"job",{{"state","idle"}}},{"capabilities",{{"load",true},{"unload",true}}},{"heads",Json::array({{{"id","h2"},{"loaded",{{"state","empty"}}}}})},{"sources",Json::array({source})},{"procedures",Json::array({plan})}};
  auto temperatures=data;temperatures["heads"][0]["actual"]=75;temperatures["heads"][0]["target"]=250;
  assert(filament_temperature_detail(temperatures,"h2")["value"]=="75 / 250 °C");
  assert(filament_temperature_detail(temperatures,"h2")["note"]=="The nozzle is hot.");
  temperatures["heads"][0]["actual"]=25;assert(!filament_temperature_detail(temperatures,"h2").contains("note"));
  assert(filament_temperature_detail(temperatures,"h3").empty());

  // Nothing captured at open can block the press: revision, session, plan
  // and source details may all change, or the plan may be missing.
  {
   FilamentProcedureReview review;RecordingBackend backend;
   assert(review.open(data,"h2","load")&&review.ready(data));
   auto changed=data;changed["revision"]="new";changed["session"]="other";changed["procedures"]=Json::array();
   changed["sources"][0]["identity"]["color"]="#bbbbbb";changed["heads"][0]["loaded"]["sensor_present"]=true;
   assert(review.ready(changed));
   assert(review.confirm(changed,backend).state=="pending"&&backend.calls==1);
   assert(backend.request.arguments["head"]=="h2"&&backend.request.arguments["source"]=="source-a");
   // The source alone names the choice; no plan token is sent.
   assert(!backend.request.arguments.contains("procedure_token"));
   assert(backend.request.revision=="new");
   // One press starts one request.
   assert(!review.ready(changed));assert(review.confirm(changed,backend).state=="pending"&&backend.calls==1);
  }
  // A plan token from an older printer is ignored; the source is sent.
  {
   FilamentProcedureReview review;RecordingBackend backend;assert(review.open(data,"h2","load"));
   auto newer=data;newer["procedures"][0]["token"]=std::string(64,'b');
   assert(review.refresh(newer)&&review.confirm(newer,backend).state=="pending");
   assert(!backend.request.arguments.contains("procedure_token")&&backend.request.arguments["source"]=="source-a");
  }
  // Hand-fed Load with no published plan yet: pressable straight away.
  {
   auto pending=data;pending["procedures"]=Json::array();pending["sources"][0]["kind"]="external";
   FilamentProcedureReview hand_fed;RecordingBackend motion;
   assert(hand_fed.open(pending,"h2","load")&&hand_fed.ready(pending));
   assert(hand_fed.confirm(pending,motion).state=="pending"&&motion.calls==1);
  }
  // Only live physical reasons refuse, in plain words.
  {
   FilamentProcedureReview review;RecordingBackend backend;assert(review.open(data,"h2","load"));
   struct Case{const char*key;Json value;const char*why;};
   for(const auto&c:{Case{"fresh",false,"Waiting for the printer..."},Case{"calibration_active",true,"Finish calibration first."}}){
    auto blocked=data;blocked[c.key]=c.value;
    assert(!review.ready(blocked)&&review.block_reason(blocked)==c.why);
    assert(review.confirm(blocked,backend).state=="refused"&&backend.calls==0);
   }
   auto printing=data;printing["job"]["state"]="printing";assert(review.block_reason(printing)=="Pause or finish the print first.");
   for(const auto*key:{"filament_operation","toolhead_operation","extruder_service"}){
    auto running=data;running[key]={{"state","running"}};
    assert(review.block_reason(running)=="Wait for the current operation to finish.");
   }
   auto loaded=data;loaded["heads"][0]["loaded"]={{"state","loaded"},{"source","source-a"}};
   assert(review.block_reason(loaded)=="Unload Head 3 first.");
   loaded["heads"][0]["loaded"]["sensor_present"]=false;assert(review.ready(loaded));
   // An old record of any kind is history.
   auto history=data;history["filament_operation"]={{"state","unknown"}};history["toolhead_operation"]={{"state","failed"}};
   history["calibration_failed"]="Docking failed";history["managed_operation_hold"]=false;
   history["filament_service"]={{"state","interrupted"}};
   assert(review.ready(history));
   // A pause allows Load/Unload; the printer decides what it can do.
   auto paused=data;paused["job"]["state"]="paused";assert(review.ready(paused));
   auto off=data;off["capabilities"]["load"]=false;assert(!review.ready(off));
   // A published plan error is fetched lazily and may be stale (for example
   // "Wait for openACE to report idle" just after a change ended); it never
   // disables the press. The printer refuses with its own reason if it must.
   auto stale=data;stale["procedures"]=Json::array();stale["procedure_errors"]={{"h2:load","Wait for openACE to report idle before loading"}};
   assert(review.ready(stale)&&review.block_reason(stale).empty());
   assert(review.confirm(data,backend).state=="pending"&&backend.calls==1);
  }
  // Unload acts on whatever is in the head, including an unknown or
  // in-transit state and a head without a recorded source.
  for(const Json&loaded:{Json{{"state","loaded"},{"source","source-a"}},Json{{"state","unknown"}},
                         Json{{"state","in_transit"},{"unload_review_source","source-a"}},Json::object()}){
   auto current=data;current["heads"][0]["loaded"]=loaded;
   FilamentProcedureReview unload;RecordingBackend sink;
   assert(unload.open(current,"h2","unload")&&unload.ready(current));
   assert(unload.confirm(current,sink).state=="pending");
   const auto expected=loaded.value("source",loaded.value("unload_review_source","external:h2"));
   assert(sink.request.arguments["source"]==expected);
  }
  // Several sources: choose one; a throwing backend leaves the dialog submitted.
  {
   auto several=data;auto second=source;second["id"]="source-b";several["sources"].push_back(second);
   FilamentProcedureReview review;RecordingBackend backend;
   assert(review.open(several,"h2","load")&&!review.ready(several)&&review.sources().size()==2);
   assert(review.block_reason(several)=="Choose the filament to load.");
   assert(review.select(several,"source-b")&&review.ready(several));
   backend.throws=true;try{review.confirm(several,backend);assert(false);}catch(const std::runtime_error&){}
   assert(!review.ready(several));
   auto missing=several;missing["sources"]=Json::array();
   FilamentProcedureReview none;assert(none.open(missing,"h2","load")&&!none.ready(missing));
   assert(none.block_reason(missing)=="No filament is available for Head 3.");
  }
  // A head loaded from one ACE slot can Load another ACE slot (a swap);
  // a hand-fed or unknown load still asks for an Unload first.
  {
   auto swap=data;swap["heads"][0]["loaded"]={{"state","loaded"},{"source","ace0:2"}};
   swap["sources"]=Json::array({{{"id","ace1:0"},{"kind","ace"},{"head","h2"},{"available",true}}});
   FilamentProcedureReview review;assert(review.open(swap,"h2","load")&&review.ready(swap));
   swap["heads"][0]["loaded"]["source"]="external:h2";assert(review.block_reason(swap)=="Unload Head 3 first.");
   swap["heads"][0]["loaded"]["source"]="ace1:0";assert(review.block_reason(swap)=="Unload Head 3 first.");
   assert(ModePolicy::swap(Json{{"state","loaded"},{"source","ace0:2"}},"ace1:0"));
   assert(!ModePolicy::swap(Json{{"state","in_transit"},{"source","ace0:2"}},"ace1:0"));
  }
  assert(!FilamentProcedureReview().open(data,"h1","load"));
  assert(!FilamentProcedureReview().open(data,"h2","take"));
 }

 // ModePolicy: one place for owner, source kind and action permissions.
 {
  assert(mode_of(Json{{"owner","standalone"},{"fresh",true}}).live_standalone());
  assert(mode_of(Json{{"owner","openace"},{"fresh",false}}).openace()&&!mode_of(Json{{"owner","openace"}}).live_openace());
  assert(mode_of(Json::object()).unknown()&&mode_of(Json{{"owner","unknown"}}).unknown()&&!mode_of(Json::object()).controlled());
  assert(mode_of(Json{{"owner","legacy"}}).owner()==ControlOwner::Other&&!mode_of(Json{{"owner","legacy"}}).unknown());
  assert(mode_of(Json(nullptr)).unknown());
  assert(std::string(mode_of(Json{{"owner","openace"}}).operation_session_key())=="print_helper_session");
  assert(std::string(mode_of(Json{{"owner","standalone"}}).operation_session_key())=="session");
  assert(ace_source(Json{{"kind","ace"}})&&external_source(Json{{"kind","external"}})&&source_kind(Json{{"kind","x"}})==SourceKind::Other&&!ace_source(Json()));
  assert(mode_of(Json{{"owner","openace"}}).numbered_steps(Json{{"physical_owner","wm"}})&&!mode_of(Json{{"owner","openace"}}).numbered_steps(Json::object()));
  Json data={{"owner","openace"},{"fresh",true},{"job",{{"state","idle"}}},{"capabilities",{{"load",true},{"unload",true},{"toolhead_action",true},{"save_nozzle",true}}},
   {"heads",Json::array({{{"id","h1"},{"loaded",{{"state","loaded"},{"source","ace0:1"}}}}})}};
  const Json ace={{"id","ace0:2"},{"kind","ace"}},hand={{"id","external:h1"},{"kind","external"}};
  assert(mode_of(data).filament_action("h1","load",ace).allowed);           // a swap
  assert(mode_of(data).filament_action("h1","load",hand).reason=="Unload Head 2 first.");
  assert(mode_of(data).filament_action("h1","unload",Json()).allowed);
  assert(mode_of(data).filament_action("h3","unload",Json()).reason=="This head is not available.");
  data["job"]["state"]="printing";assert(mode_of(data).filament_action("h1","unload",Json()).reason=="Pause or finish the print first.");
  data["job"]["state"]="idle";data["filament_operation"]={{"state","running"}};
  assert(mode_of(data).filament_action("h1","unload",Json()).reason=="Wait for the current operation to finish.");
  data.erase("filament_operation");data["calibration_active"]=true;
  assert(mode_of(data).filament_action("h1","unload",Json()).reason=="Finish calibration first.");
  data.erase("calibration_active");data["fresh"]=false;
  assert(mode_of(data).filament_action("h1","unload",Json()).reason=="Waiting for the printer...");
  data["capabilities"]["unload"]=false;
  assert(mode_of(data).filament_action("h1","unload",Json()).reason=="Load and unload are not available on this printer.");
  data["fresh"]=true;
  assert(mode_of(data).toolhead_action(false)&&!mode_of(data).toolhead_action(true));
  assert(mode_of(data).nozzle_edit(false)&&!mode_of(data).nozzle_edit(true));
  data["owner"]="standalone";assert(mode_of(data).nozzle_edit(true));
  data["owner"]="other";assert(!mode_of(data).toolhead_action(false));
  // Editing follows the shared identity rule: allowed, or its reason.
  data["owner"]="openace";data["job"]["state"]="paused";
  assert(mode_of(data).filament_edit("h1").allowed);
  data["owner"]="standalone";data["job"]["state"]="printing";
  const auto edit=mode_of(data).filament_edit("h1");
  assert(!edit.allowed&&edit.reason==filament_identity_reason(data,"h1"));
 }
}
