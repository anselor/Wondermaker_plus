// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "model.hpp"
#include "filament_temperature.hpp"
#include "typed_management.hpp"
#include "tool_map_edit.hpp"
#include <random>
#include <cmath>
#include "../openace-compat/screen1113/source/client/worker_bridge.hpp"
namespace wmp_ui {
// The COLOR an identity is written back with: RRGGBB, or RRGGBBAA when it is
// not solid. openACE publishes a clear slot as its RGB plus transparent=true;
// sending the RGB alone would record an opaque colour, so a clear identity is
// sent as RRGGBB00 (openACE COLOR-01).
inline Json openace_identity_colour(const Json&identity){
 const auto colour=identity.at("color");
 if(!colour.is_string())return colour;
 const auto text=colour.get<std::string>();
 if(!filament_colour_text(text))return colour;
 const unsigned alpha=filament_alpha(identity);
 if(alpha>=kFilamentSolid)return text.size()==9?Json(text.substr(1,6)):colour;
 if(text.size()==9)return Json(text.substr(1));
 char digits[3];std::snprintf(digits,sizeof digits,"%02X",alpha);
 return Json(text.substr(1)+digits);
}
// Existing typed command path; no raw G-code and no direct network I/O here.
// Caller supplies the normalized revision and fresh raw status on the GUI thread.
// ScreenWorker revalidates the generated command/session at delivery time.
class OpenAceBackend : public Backend {
public:
 explicit OpenAceBackend(wmp_openace::UiChannel& channel):channel_(channel){}
 // Sees each built command before it is queued. A receipt with a state is
 // returned instead of queueing it (openACE start-up hold).
 std::function<Receipt(const std::string&command)> held;
 void update(Json raw, std::string revision, bool fresh) {raw_=std::move(raw);revision_=std::move(revision);fresh_=fresh;}
 const Json&mapping_request()const{return mapping_request_;}
 std::string unavailable(const std::string& action)const override {
  if(!fresh_)return "Fresh openACE status is required: status marked stale.";
  if(!raw_.is_object())return "openACE status object is unavailable.";
  if(!raw_.contains("session_id"))return "openACE status has no session_id.";
  if(raw_.contains("editor")&&(action=="save_identity"||action=="save_unit"||action=="adopt"))
   return raw_.at("editor").value("write_fence",Json())==Json(1)?"":"Editor writes are unavailable.";
  if(action=="save_identity"||action=="adopt"||action=="save_unit"){
   const auto management=raw_.value("management",Json::object());
   if(!wmp_openace::management_capability(management,"version"))return "Installed openACE management interface is unsupported.";
   if(action=="adopt"&&!wmp_openace::management_capability(management,"unit_add_expect_context"))return "Installed openACE does not support adoption from the screen.";
   if(action=="save_identity"&&!wmp_openace::management_capability(management,"identity_settings"))return "Installed openACE does not expose editable filament metadata.";
  }
  if(action=="save_identity"||action=="adopt"||action=="adopt_atomic"||action=="save_unit"||action=="save_assignments"||action=="refresh_assignments"||action=="remove_unit")return "";
  return "The unified "+action+" adapter is not implemented yet.";
 }
 Receipt submit(const Request&r)override {
  try {
   auto reason=unavailable(r.action);if(!reason.empty())return {"","refused",reason};
   // The request is built from the current openACE configuration; a revision
   // that moved since the screen was drawn does not refuse it.
   Json request;
   if(r.action=="adopt_atomic"){
    const auto&editor=raw_.at("editor");
    const auto&candidate=r.arguments.at("candidate");
    const auto&settings=r.arguments.at("settings");
    Json edit={{"backend_session",raw_.at("session_id")},{"config_revision",raw_.at("config_revision")},{"adopt",settings}};
    request={{"action","tool_map_apply"},{"edit",edit},{"session",r.arguments.at("helper_session")},
     {"id",mapping_prefix_+std::to_string(++mapping_serial_)},{"candidate",candidate},
     {"editor_revision",editor.at("revision")}};
   }else if(raw_.contains("editor")&&(r.action=="save_identity"||r.action=="save_unit"||r.action=="adopt")){
    const auto&editor=raw_.at("editor");
    request={{"editor_fence",{{"session",editor.at("session")},{"revision",editor.at("revision")}}}};
    if(r.action=="adopt"){
     request["action"]="unit_add";
     request["unit"]=r.arguments.at("logical_name");
     request["context"]=r.arguments.at("context");
    }else if(r.action=="save_identity"){
     const auto&draft=r.arguments.at("draft");
     request["action"]="set_filament";
     if(draft.value("kind","")=="ace"){request["unit"]=draft.at("unit");request["slot"]=draft.at("slot");}
     else request["head"]=draft.at("head");
     const auto&profile=draft.at("identity");
     const auto material=profile.at("material").get<std::string>();
     auto temperature=profile.value("nozzle_temp",double(filament_default_temperature(material)));
     if(!std::isfinite(temperature)||temperature<1||temperature>350||std::trunc(temperature)!=temperature)
      return {"","refused","Enter a whole-number loading temperature from 1 to 350 C."};
     request["fields"]={{"material",material},{"color",openace_identity_colour(profile)},{"vendor",profile.at("brand")},{"nozzle_temp",int(temperature)}};
    }else{
     const auto&draft=r.arguments.at("draft");
     const auto unit=draft.at("id").get<std::string>();
     Json assignments=Json::object();
     for(const auto&slot:editor.at("units").at(unit).at("slots")){
      const auto head=slot.at("head");
      assignments[unit+":"+std::to_string(slot.at("index").get<int>())]=head.is_string()?head.get<std::string>():"";
     }
     if(assignments!=draft.at("assignments"))return {"","refused","Save slot assignments separately from the unit name."};
     request["action"]="unit_rename";request["unit"]=unit;request["name"]=draft.at("name");
    }
   }else if(r.action=="adopt")request={{"action","unit_add"},{"unit",r.arguments.at("logical_name")},{"context",r.arguments.at("context")}};
   else if(r.action=="remove_unit")request={{"action","unit_remove"},{"unmap",true},{"unit",r.arguments.at("unit")}};
   else if(r.action=="refresh_assignments"){
    const auto&record=r.arguments.at("record");
    if(record.value("state","")!="unknown"||!record.value("readback_allowed",false))return {"","refused","This mapping result needs a new review after storage repair."};
    request={{"action","tool_map_refresh"},{"session",record.at("session")},{"id",record.at("id")},{"edit",record.at("request")}};
   }
   else if(r.action=="save_assignments"){
    const auto&draft=r.arguments.at("draft");
    bool same_name=false;for(const auto&unit:raw_.at("units"))if(unit.at("id")==draft.at("id")&&unit.at("name")==draft.at("name"))same_name=true;
    if(!same_name)return {"","refused","Save the unit name separately from its assignments."};
    const auto edit=raw_.value("editor",Json::object()).value("slot_assign",Json())==Json(1)?
     slot_assignment_edit(raw_.at("session_id"),raw_.at("config_revision"),raw_.at("default_tool_map"),raw_.at("physical_assignments"),draft,
                          slot_assignment_registration(raw_.at("editor"),draft)):
     unit_tool_map_edit(raw_,draft);
    if(edit.contains("slots")?edit.at("slots").empty():edit.at("before")==edit.at("after"))return {"","refused","No slot assignments changed."};
    request={{"action","tool_map_apply"},{"edit",edit},{"session",r.arguments.at("helper_session")},{"id",mapping_prefix_+std::to_string(++mapping_serial_)}};
   }
   else if(r.action=="save_identity") {
    const auto&draft=r.arguments.at("draft");const auto&id=draft.at("identity");
    request={{"action","set_filament"},{"fields",{{"material",id.at("material")},{"color",openace_identity_colour(id)}}}};
    std::string key;
    if(draft.value("kind","")=="ace") {request["unit"]=draft.at("unit");request["slot"]=draft.at("slot");key=draft.at("unit").get<std::string>()+":"+std::to_string(draft.at("slot").get<int>());}
    else {request["head"]=draft.at("head");key=draft.at("head").get<std::string>();}
    const auto&old=raw_.at("management").at("identity_settings").at(key);
    const auto values=old.is_object()?old.value("values",Json::object()):Json::object();auto vendor=values.value("vendor","");if(vendor.empty())vendor="Generic";
    if(id.at("brand")!=vendor||old.is_null())request["fields"]["vendor"]=id.at("brand");
    const bool material_changed=id.at("material")!=values.value("material","");
    if(material_changed){
     request["fields"]["nozzle_temp_min"]=0;request["fields"]["nozzle_temp_max"]=0;
    }
    if(id.contains("nozzle_temp")||material_changed||values.value("nozzle_temp",0.0)<=0){
     if(id.contains("nozzle_temp")&&!id.at("nozzle_temp").is_number())return {"","refused","Enter a loading temperature from 1 to 350 C."};
     const double temperature=id.contains("nozzle_temp")?id.at("nozzle_temp").get<double>():filament_default_temperature(id.at("material").get<std::string>());
     if(!std::isfinite(temperature)||temperature<1||temperature>350)return {"","refused","Enter a loading temperature from 1 to 350 C."};
     if(!material_changed){
      const double minimum=values.value("nozzle_temp_min",0.0),maximum=values.value("nozzle_temp_max",0.0);
      if((minimum>0&&temperature<minimum)||(maximum>0&&temperature>maximum))return {"","refused","Loading temperature is outside this filament profile's range."};
     }
     if(std::trunc(temperature)!=temperature)return {"","refused","Enter a whole-number loading temperature."};
     request["fields"]["nozzle_temp"]=static_cast<int>(temperature);
    }
   }else if(r.action=="save_unit") {
    const auto&draft=r.arguments.at("draft");const auto uid=draft.at("id").get<std::string>();
    // Rename and atomic routing are separate saves.
    Json assignments=Json::object();
    for(auto it=raw_.at("management").at("source_settings").begin();it!=raw_.at("management").at("source_settings").end();++it)if(it.key().compare(0,uid.size()+1,uid+":")==0)assignments[it.key()]="";
    for(auto it=raw_.at("default_tool_map").begin();it!=raw_.at("default_tool_map").end();++it){
     const auto&route=it.value();if(route.contains("unit")&&route["unit"].is_string()&&route["unit"]==uid) {
      auto source=uid+":"+std::to_string(route.at("slot").get<int>());auto head=route.at("head").get<std::string>();
      if(!assignments.value(source,std::string()).empty()&&assignments[source]!=head)return {"","refused","This slot has conflicting settings. Check it in openACE."};
      assignments[source]=head;
     }
    }
    if(assignments!=draft.at("assignments"))return {"","refused","Save slot assignments separately from the unit name."};
    request={{"action","unit_rename"},{"unit",uid},{"name",draft.at("name")}};
   }
   auto command=wmp_openace::management_command(raw_,request);
   if(held){auto routed=held(command);if(!routed.state.empty())return routed;}
   channel_.set_management_open(true);
   auto ticket=channel_.enqueue_management(request,command,raw_.at("session_id").get<std::int64_t>());
   if(!ticket)return {"","refused","Command queue busy; nothing was sent."};
   if(r.action=="save_assignments"||r.action=="refresh_assignments"||r.action=="adopt_atomic")mapping_request_=request;
   return {std::to_string(ticket),"pending","Saving..."};
  }catch(const std::exception&e){return {"","refused",e.what()};}
 }
private:
 static std::string mapping_prefix(){std::random_device random;return "map-"+std::to_string(random())+"-"+std::to_string(random())+"-";}
 wmp_openace::UiChannel& channel_;Json raw_,mapping_request_;std::string revision_,mapping_prefix_=mapping_prefix();unsigned mapping_serial_=0;bool fresh_=false;
};
}
