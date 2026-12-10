// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"
#include <cstdio>
#include <mutex>
#include <set>

namespace wmp_ui { namespace native {
// An unknown tools[].blocked code goes to the screen log once; the screen
// shows plain words only.
inline void log_unknown_blocked_code(const std::string&code){
 static std::mutex mutex;static std::set<std::string> logged;
 std::lock_guard<std::mutex>lock(mutex);
 if(logged.size()<16&&logged.insert(code).second)std::fprintf(stderr,"WM+ openACE: unknown tool blocked code %s\n",Json(code).dump().c_str());
}
// Adapt the public v1 subscription to the current screen projection.
inline Json openace_ui_projection(const Json& ui) {
 const auto session=ui.at("session").get<std::string>();
 if(session.empty()||session.find_first_not_of("0123456789")!=std::string::npos)
  throw std::runtime_error("Invalid ACE session");
 const auto features=ui.value("features",Json());
 if(!features.is_array()||std::find(features.begin(),features.end(),"feed_unit")==features.end())
  throw std::runtime_error("Installed openACE build does not advertise unit feed");
 const bool remove_unmap=features.is_array()&&std::find(features.begin(),features.end(),"unit_remove_unmap")!=features.end();
 Json ace={{"session_id",std::stoll(session)},
  {"config_revision",ui.at("config_revision")},{"operation",ui.at("busy")},
  {"job",ui.at("job")},{"units",Json::array()},{"inventory",Json::object()},
  {"loaded",Json::object()},{"devices",{{"units",Json::object()}}},
  {"slot_presence",Json::object()},{"physical_assignments",Json::object()},
  {"default_tool_map",Json::object()},{"blocked_tools",Json::object()},
  {"unit_remove_unmap",remove_unmap},
  {"adopt_unit",std::find(features.begin(),features.end(),"adopt_unit")!=features.end()},
  {"slot_position",std::find(features.begin(),features.end(),"slot_position")!=features.end()},
  {"step_message",std::find(features.begin(),features.end(),"step_message")!=features.end()},
  {"start_hold",std::find(features.begin(),features.end(),"start_hold")!=features.end()},
  {"preload",std::find(features.begin(),features.end(),"preload")!=features.end()}};
 const auto identity=[](const Json& row){
  auto result=row;filament_colour_from_rgba(result);
  result["nozzle_temp"]=row.at("temp");
  if(result.at("color")=="")result["color"]="#888888";
  if(result.at("material")=="")result["material"]="Unknown";
  return result;
 };
 const auto destination=[](const std::string& source,const std::string& head){
  Json out={{"head",head},{"unit",nullptr},{"slot",nullptr}};
  if(source=="external:"+head)return out;
  const auto split=source.rfind(':');
  if(split==std::string::npos||split==0||split+2!=source.size()||
     source.back()<'0'||source.back()>'3')throw std::runtime_error("Invalid ACE source");
  out["unit"]=source.substr(0,split);
  out["slot"]=source.back()-'0';
  return out;
 };
 for(const auto&unit:ui.at("units")){
  const auto id=unit.at("id").get<std::string>();
  ace["units"].push_back({{"id",id},{"name",unit.at("name")},{"slots",4}});
  if(unit.value("label",Json()).is_string())ace["units"].back()["label"]=unit.at("label");
  // openACE unit-is-its-UID: no recorded identity (Remove offered), and the
  // unit's current error in user words, or null.
  if(unit.value("unidentified",Json()).is_boolean())ace["units"].back()["unidentified"]=unit.at("unidentified");
  const auto error=unit.value("error",Json());
  if(error.is_string()&&!error.get_ref<const std::string&>().empty()&&error.get_ref<const std::string&>().size()<=512)
   ace["units"].back()["error"]=error;
  ace["devices"]["units"][id]={{"connected",unit.at("connected")}};
  Json presence={nullptr,nullptr,nullptr,nullptr};
  for(const auto&slot:unit.at("slots")){
   const int index=slot.at("index").get<int>();
   if(index<0||index>3)throw std::runtime_error("Invalid ACE slot");
   const auto source=id+":"+std::to_string(index);
   presence.at(index)=slot.at("present");
   ace["physical_assignments"][source]=slot.at("head");
   ace["inventory"][source]=identity(slot);
  }
  ace["slot_presence"][id]=std::move(presence);
 }
 for(const auto&head:ui.at("heads")){
  const auto feed=head.value("feed",Json());
  if(feed!=Json("unit")&&feed!=Json("direct"))
   throw std::runtime_error("Invalid openACE head feed");
  const auto id=head.at("id").get<std::string>();
  const auto state=head.at("state").get<std::string>();
  auto& loaded=ace["loaded"][id];
  loaded={{"state",state},{"sensor",head.at("sensor")},{"feed",feed}};
  if(head.value("source_label",Json()).is_string())loaded["source_label"]=head.at("source_label");
  if(head.at("source").is_string()){
   const auto source=head.at("source").get<std::string>();
   loaded["destination"]=destination(source,id);
   const auto&can=head.at("can");
   const bool unload=std::find(can.begin(),can.end(),"unload")!=can.end();
   if(source!="external:"+id)loaded["unload_allowed"]=unload;
   // Part-way filament is the source slot's filament: keep its summary.
   if(state=="in_transit"&&source!="external:"+id&&head.contains("color")&&head.contains("material")&&head.contains("temp"))
    loaded["transit_identity"]=identity(head);
   if(state=="loaded"){
    loaded["identity"]=identity(head);
    if(source=="external:"+id)ace["inventory"][id]=loaded["identity"];
   }
   if(state=="in_transit"&&feed=="unit"){
    loaded["load_allowed"]=std::find(can.begin(),can.end(),"load")!=can.end();
    if(unload)loaded["unload_review_source"]=source;
   }
  }
 }
 // tools[].blocked is one of three codes (openACE ui_status.py); the code
 // travels in blocked_codes, its words in blocked_tools.
 Json codes=Json::object();
 const auto map_tools=[&](const Json&tools){
  Json routes=Json::object(),blocked=Json::object();codes=Json::object();
  for(auto tool=tools.begin();tool!=tools.end();++tool){
   const auto&row=tool.value();
   routes[tool.key()]=destination(row.at("source").get<std::string>(),row.at("head").get<std::string>());
   if(row.contains("blocked")){
    const auto code=row.at("blocked").get<std::string>();
    codes[tool.key()]=code;
    blocked[tool.key()]=code=="head_hand_loaded"?"Unload the hand-fed filament first.":
     code=="unit_disconnected"?"ACE unit is disconnected.":
     code=="slot_empty"?"ACE slot is empty.":"Tool is blocked.";
    if(code!="head_hand_loaded"&&code!="unit_disconnected"&&code!="slot_empty")log_unknown_blocked_code(code);
   }
  }
  return std::make_pair(std::move(routes),std::move(blocked));
 };
 auto configured=map_tools(ui.at("tools"));
 ace["default_tool_map"]=std::move(configured.first);
 const auto&job=ui.at("job");
 if(job.value("active",false)&&job.contains("tools")){
  auto active=map_tools(job.at("tools"));
  ace["active_tool_map"]=std::move(active.first);
  ace["blocked_tools"]=std::move(active.second);
 }else ace["blocked_tools"]=std::move(configured.second);
 ace["blocked_codes"]=std::move(codes);
 const auto retired=ui.value("retired_warnings",Json());
 if(retired.is_array()&&retired.size()<=8&&std::all_of(retired.begin(),retired.end(),[](const Json&warning){
  return warning.is_string()&&!warning.get_ref<const std::string&>().empty()
   &&warning.get_ref<const std::string&>().size()<=1024;
 }))ace["retired_warnings"]=retired;
 // REL-02: a config notice is published on its own, also during a print,
 // when it is never the attention. Only its words reach the screen.
 const auto config_notice=ui.value("config_notice",Json());
 if(config_notice.is_object()&&config_notice.value("message",Json()).is_string()&&
    !config_notice.at("message").get_ref<const std::string&>().empty())
  ace["config_notice"]={{"message",config_notice.at("message")},
   {"detail",config_notice.value("detail",Json()).is_string()?config_notice.at("detail"):Json("")}};
 const auto& attention=ui.at("attention");
 if(attention.is_object()){
  ace["attention"]=attention;
  const auto&message=attention.at("message");
  if(attention.value("code","")=="runout_pending")return ace;
  if(attention.at("head").is_string())
   ace["filament_repair"]=Json::array({{{"head",attention.at("head")},{"reason",message}}});
  else ace["general_attention"]=message;
 }
 return ace;
}
}}
