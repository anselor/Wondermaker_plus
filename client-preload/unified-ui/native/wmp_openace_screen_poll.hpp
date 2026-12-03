// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"
#include <stdexcept>
#include <algorithm>
namespace wmp_ui { namespace native {
// Bounded HTTP full snapshots of the public compact objects. No subscription
// delta semantics, command authority, or sensor timestamp is inferred here.
class OpenAceScreenPoll {
 Json metadata_=Json::object();std::string lifetime_;Json revision_,fault_;
 static void require(bool ok){if(!ok)throw std::runtime_error("Invalid compact openACE status");}
 static bool natural(const Json&j){return j.is_number_integer()&&j.get<std::int64_t>()>=0;}
public:
 static bool supported(const Json&objects){return objects.is_array()&&std::find(objects.begin(),objects.end(),"openace_live")!=objects.end()&&std::find(objects.begin(),objects.end(),"openace_material_state")!=objects.end();}
 static const char*query(){return "openace_live&openace_material_state";}
 void invalidate(){metadata_=Json::object();lifetime_.clear();revision_=Json();fault_=Json();}
 static void validate(const Json&live,const Json&material){
  require(live.is_object()&&material.is_object());
  for(const auto*k:{"session_id","config_revision","operation","fault_sequence","recovery_pending","material_change_prompt","connected","slot_presence"})require(live.contains(k));
  for(const auto*k:{"session_id","legacy_session_id","loaded","blocked_tools","active_tool_map","filament_repair","manual_flow","job"})require(material.contains(k));
  require(live["session_id"].is_string()&&!live["session_id"].get<std::string>().empty()&&live["session_id"].get<std::string>().size()<=128&&material["session_id"]==live["session_id"]);
  require(material["legacy_session_id"].is_number_integer()&&natural(live["config_revision"])&&natural(live["fault_sequence"])&&live["recovery_pending"].is_boolean());
  require((live["operation"].is_null()||live["operation"].is_string())&&(live["material_change_prompt"].is_null()||live["material_change_prompt"].is_object()));
  require(live["connected"].is_object()&&live["slot_presence"].is_object()&&live["connected"].size()<=128&&live["slot_presence"].size()<=128);
  for(auto it=live["connected"].begin();it!=live["connected"].end();++it){
   require(!it.key().empty()&&it.key().size()<=64&&it.value().is_boolean()&&live["slot_presence"].contains(it.key()));
   const auto&slots=live["slot_presence"][it.key()];
   require(slots.is_null()||(slots.is_array()&&slots.size()==4));
   if(slots.is_array())for(const auto&v:slots)require(v.is_boolean()||v.is_null());
   require(it.value()==Json(true)?slots.is_array():slots.is_null());
  }
  require(live["connected"].size()==live["slot_presence"].size());
  require(material["loaded"].is_object()&&material["blocked_tools"].is_object()&&material["active_tool_map"].is_object()&&material["filament_repair"].is_array());
  require((material["manual_flow"].is_null()||material["manual_flow"].is_object())&&(material["job"].is_null()||material["job"].is_object()));
 }
 bool needs_metadata(const Json&live)const{require(live.is_object()&&live.value("session_id",Json()).is_string()&&natural(live.value("config_revision",Json()))&&natural(live.value("fault_sequence",Json())));return lifetime_!=live.at("session_id").get<std::string>()||revision_!=live.at("config_revision")||fault_!=live.at("fault_sequence");}
 Json observe(const Json&live,const Json&material,const Json&full=Json()){
  validate(live,material);
  const bool needs=needs_metadata(live);
  if(!full.is_null()){
   require(full.is_object()&&full.value("session_id",Json())==material.at("legacy_session_id")&&full.value("config_revision",Json())==live.at("config_revision"));
   metadata_=Json::object();
   for(const auto*k:{"management","units","default_tool_map","capabilities","identity_persistence","unit_settings"})if(full.contains(k))metadata_[k]=full.at(k);
   lifetime_=live.at("session_id").get<std::string>();revision_=live.at("config_revision");fault_=live.at("fault_sequence");
  }else require(!needs);
  // Never carry inventory, prompts, loaded state, device state, or head contents
  // from a metadata snapshot into a later live observation.
  Json out=full.is_null()?metadata_:full;
  out["session_id"]=material.at("legacy_session_id");out["screen_lifetime"]=live.at("session_id");
  for(const auto*k:{"config_revision","operation","material_change_prompt","recovery_pending","fault_sequence"})out[k]=live.at(k);
  for(const auto*k:{"loaded","blocked_tools","active_tool_map","filament_repair","manual_flow","job"})out[k]=material.at(k);
  out["hub_search"]=live.value("hub_search",Json());
  out["devices"]["units"]=Json::object();
  for(auto it=live["connected"].begin();it!=live["connected"].end();++it)out["devices"]["units"][it.key()]={{"connected",it.value()}};
  out["slot_presence"]=live.at("slot_presence");
  return out;
 }
};
}}
