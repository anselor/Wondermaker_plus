// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"
namespace wmp_ui { namespace native {
// Calibration save and attempt receipts as the screen reads them from status.
inline Json calibration_save_result(const Json&value){
 if(!value.is_object()||!value.contains("protocol")||!value["protocol"].is_number_integer()||value["protocol"]!=1)return Json::object();
 for(const auto*key:{"session","request"})if(!value.contains(key)||!value[key].is_string()||value[key].get<std::string>().size()!=32||value[key].get<std::string>().find_first_not_of("0123456789abcdef")!=std::string::npos)return Json::object();
 if(!value.contains("state")||!value["state"].is_string())return Json::object();
 const auto state=value["state"].get<std::string>();if(state!="pending"&&state!="saved"&&state!="confirmed"&&state!="unconfirmed")return Json::object();
 if(value.contains("error")&&!value["error"].is_string())return Json::object();
 return Json{{"protocol",1},{"session",value["session"]},{"request",value["request"]},{"state",state},{"error",value.value("error","").substr(0,512)}};
}
inline Json calibration_attempt_result(const Json&value){
 if(!value.is_object()||!value.contains("protocol")||!value["protocol"].is_number_integer()||value["protocol"]!=1)return Json::object();
 for(const auto*key:{"session","request"})if(!value.contains(key)||!value[key].is_string()||value[key].get<std::string>().size()!=32||value[key].get<std::string>().find_first_not_of("0123456789abcdef")!=std::string::npos)return Json::object();
 if(!value.contains("state")||!value["state"].is_string()||!value.contains("error")||!value["error"].is_string())return Json::object();
 const auto state=value["state"].get<std::string>();if(state!="pending"&&state!="refused"&&state!="failed"&&state!="saved"&&state!="complete")return Json::object();
 Json out{{"protocol",1},{"session",value["session"]},{"request",value["request"]},{"state",state},{"error",value["error"].get<std::string>().substr(0,512)}};
 const auto operation=value.value("operation",Json());
 if(operation.is_string()&&(operation=="home"||operation=="calibration"))out["operation"]=operation;
 if(state=="complete"&&out.value("operation","")!="home")return Json::object();
 if(out.value("operation","")=="home"){
  const auto axes=value.value("home_axes",Json()),origin=value.value("home_origin",Json());
  if(axes.is_string()){const auto a=axes.get<std::string>();if(a=="X"||a=="Y"||a=="Z"||a=="X/Y"||a=="X/Z"||a=="Y/Z"||a=="X/Y/Z")out["home_axes"]=a;}
  if(origin.is_string()&&(origin=="raw"||origin=="request"))out["home_origin"]=origin;
 }
 if(value.contains("cancel_requested")&&value["cancel_requested"].is_boolean())out["cancel_requested"]=value["cancel_requested"];
 if(value.contains("cancel_phase")&&value["cancel_phase"].is_string())out["cancel_phase"]=value["cancel_phase"].get<std::string>().substr(0,160);
 const auto cleanup=value.value("cancel_cleanup",Json());
 if(cleanup.is_object()&&cleanup.contains("state")&&cleanup["state"].is_string()&&cleanup.contains("offsets")&&cleanup["offsets"].is_string()&&cleanup.contains("park")&&cleanup["park"].is_string()&&cleanup.contains("error")&&cleanup["error"].is_string()){
  const auto state=cleanup["state"].get<std::string>(),offsets=cleanup["offsets"].get<std::string>(),park=cleanup["park"].get<std::string>(),error=cleanup["error"].get<std::string>();
  const bool known_offsets=offsets=="restored"||offsets=="not_needed"||offsets=="unconfirmed";
  // held: the head stays where it stopped. Klipper reports it for Home, for a
  // calibration stopped under openACE ownership and for a stopped bed level.
  const bool known_park=park=="parked"||park=="already_docked"||park=="not_moved"||park=="unconfirmed"||park=="not_attempted"||park=="held";
  const bool complete=state=="complete"&&offsets!="unconfirmed"&&park!="unconfirmed"&&park!="not_attempted"&&error.empty();
  if(known_offsets&&known_park&&(complete||state=="running"||state=="incomplete"))out["cancel_cleanup"]={{"state",state},{"offsets",offsets},{"park",park},{"error",error.substr(0,512)}};
 }
 const auto checkpoints=value.value("checkpoints",Json());
 if(checkpoints.is_array()&&checkpoints.size()<=16){
  Json records=Json::array();
  for(const auto&r:checkpoints){
   if(!r.is_object()||!r.contains("type")||!r["type"].is_string()||!r.contains("state")||!r["state"].is_string()
      ||!r.contains("sha256")||!r["sha256"].is_string()||!r.contains("sequence")||!r["sequence"].is_number_integer())continue;
   const auto type=r["type"].get<std::string>(),state=r["state"].get<std::string>(),hash=r["sha256"].get<std::string>();
   const auto sequence=r["sequence"].get<std::int64_t>();
   const bool kind=type=="mesh"||type=="vibration"||type=="pid:extruder"||type=="pid:extruder1"||type=="pid:extruder2"||type=="pid:extruder3";
   if(!kind||sequence<0||(state!="saved"&&state!="pending"&&state!="unconfirmed"))continue;
   if(state=="saved"&&(hash.size()!=64||hash.find_first_not_of("0123456789abcdef")!=std::string::npos))continue;
   records.push_back({{"type",type},{"state",state},{"sequence",sequence},{"sha256",state=="saved"?hash:""}});
  }
  out["checkpoints"]=records;
 }
 // Outcome of the offset stage; absent from backends that do not report it.
 if(value.contains("offsets")&&value["offsets"].is_string()){
  const auto offsets=value["offsets"].get<std::string>();
  if(offsets=="none"||offsets=="measured"||offsets=="stopped")out["offsets"]=offsets;
 }
 // The backend will admit one SAVE_CONFIG for this failed attempt. Absent or
 // not a boolean reads as false.
 if(value.contains("early_save_available")&&value["early_save_available"].is_boolean())out["early_save_available"]=value["early_save_available"];
 return out;
}
}}
