// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Candidate-only extension. Include before any legacy native/worker headers so
// enqueue and delivery both resolve the same serializer. The release bundle
// must be rebuilt and resealed with these sources. Wrong include order fails build.
#define management_command sealed_management_command
#include "../openace-compat/screen1113/source/client/management_commands.hpp"
#undef management_command
namespace wmp_openace {
inline std::string management_command(const json&status,const json&request) {
 // A different ACE is a new unit (openACE unit-is-its-UID): no command takes it
 // into an existing unit, so the sealed OPENACE_UNIT_ACCEPT form is never built.
 if(request.value("action","")=="unit_accept")throw std::runtime_error("A different ACE is added as a new ACE.");
 if(request.value("action","")=="unit_remove"&&request.value("unmap",false)){
  if(status.value("unit_remove_unmap",json())!=json(true))throw std::runtime_error("This openACE version does not support removing assigned units.");
  const auto unit=exact_text(request,"unit");
  bool present=false;
  for(const auto&row:status.at("units"))if(row.value("id","")==unit)present=true;
  if(!present)throw std::runtime_error("This ACE unit is no longer registered.");
  return "OPENACE_UNIT_REMOVE UNIT="+safe_gcode_literal(unit)+" UNMAP=1";
 }
 if(request.contains("editor_fence"))return sealed_management_command(status,request);
 if(request.value("action","")=="tool_map_apply"||request.value("action","")=="tool_map_refresh"){
  const auto&edit=request.at("edit");
  const auto session=exact_text(request,"session"),id=exact_text(request,"id");
  for(const auto&token:{session,id})if(token.empty()||token.size()>96||token.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)throw std::runtime_error("Invalid mapping request identity.");
  if(request.value("action","")=="tool_map_refresh")return "WMP_TOOL_MAP_REFRESH SESSION="+session+" ID="+id;
  if(edit.at("backend_session")!=status.at("session_id")||edit.at("config_revision")!=status.at("config_revision"))
   throw std::runtime_error(edit.contains("adopt")?"Unit configuration changed; reopen the review.":"Tool map changed; reopen assignments.");
  if(edit.contains("adopt")){
   const auto&editor=status.at("editor");
   const auto&candidate=request.at("candidate");
   const auto&settings=edit.at("adopt");
   const auto identity=settings.contains("usb_serial")?"usb_serial":"usb_path";
   if(editor.at("revision")!=request.at("editor_revision")||candidate.at(identity)!=settings.at(identity)||
      !candidate.at("claimed_by").is_null()||
      std::count(editor.at("candidates").begin(),editor.at("candidates").end(),candidate)!=1)
    throw std::runtime_error("Discovered ACE unit changed; reopen adoption.");
  }else if(edit.at("before")!=status.at("default_tool_map")){
   throw std::runtime_error("Tool map changed; reopen assignments.");
  }
  const auto body=edit.dump();if(body.size()>32768)throw std::runtime_error("Mapping request is too large.");
  static const char hex[]="0123456789abcdef";std::string encoded;encoded.reserve(body.size()*2);
  for(unsigned char c:body){encoded+=hex[c>>4];encoded+=hex[c&15];}
  return "WMP_TOOL_MAP_APPLY SESSION="+session+" ID="+id+" REQUEST="+encoded;
 }
 if(request.value("action","")!="set_filament"||!request.contains("fields")||!request["fields"].is_object())return sealed_management_command(status,request);
 auto base=request;auto edited=status;
 const auto&m=status.at("management");std::string key;
 if(base.contains("unit"))(void)source_address(m,base,&key);else key=exact_text(base,"head");
 for(const auto*field:{"vendor","nozzle_temp_min","nozzle_temp_max"}){
  if(!base["fields"].contains(field))continue;
  if(std::string(field)=="vendor"){
   const auto vendor=exact_text(base["fields"],field);
   if(vendor.empty()||vendor.size()>64)throw std::runtime_error("Choose a brand between 1 and 64 characters");
   (void)safe_gcode_literal(vendor);
  }else if(!base["fields"][field].is_number()||base["fields"][field].get<double>()<0||base["fields"][field].get<double>()>350)throw std::runtime_error("Invalid filament temperature range");
  if(!management_capability(m,"identity_settings")||!m.at("identity_settings").contains(key))throw std::runtime_error("Filament settings unavailable");
  if(edited["management"]["identity_settings"][key].is_null())edited["management"]["identity_settings"][key]={{"values",{{"material",""},{"color",""},{"nozzle_temp",0},{"bed_temp",0},{"name",""},{"vendor",""},{"line",""},{"color_name",""},{"spool_id",nullptr},{"nozzle_temp_min",0},{"nozzle_temp_max",0}}}};
  edited["management"]["identity_settings"][key]["values"][field]=base["fields"][field];base["fields"].erase(field);
 }
 (void)sealed_management_command(status,base);
 return sealed_management_command(edited,base);
}
}
