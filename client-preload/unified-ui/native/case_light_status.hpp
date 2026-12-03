// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"
#include <dlfcn.h>
namespace wmp_ui { namespace native {
using CaseLightStatusSink = void(*)(int,int,long long);
inline CaseLightStatusSink case_light_status_sink(){
 static auto sink=reinterpret_cast<CaseLightStatusSink>(dlsym(RTLD_DEFAULT,"wmp_case_light_observe_status"));
 return sink;
}
// Open doors in a printer status: bit n is set while door switch n+1 reports
// RELEASED; -1 when neither switch reports PRESSED or RELEASED.
inline int case_light_doors(const Json&status){
 int doors=0;bool found=false;
 for(int i=0;i<2;++i){
  const auto key="gcode_button Door_button"+std::to_string(i+1);
  if(!status.contains(key)||!status.at(key).is_object())continue;
  const auto state=status.at(key).value("state",Json());
  if(state=="RELEASED"){doors|=1<<i;found=true;}
  else if(state=="PRESSED")found=true;
 }
 return found?doors:-1;
}
inline bool publish_case_light_observation(const Json&light,int doors,std::int64_t received_at,CaseLightStatusSink sink){
 if(!light.is_object()||light.value("policy_version",0)!=2)return false;
 const auto enabled=light.value("enabled",Json());
 const int preference=enabled.is_boolean()?(enabled.get<bool>()?1:0):-1;
 sink(preference,doors,received_at);return true;
}
inline bool publish_case_light_status(const Json&status,std::int64_t received_at,CaseLightStatusSink sink){
 if(!sink||!status.contains("wmp_case_light"))return false;
 // Moonraker may retain object values after Klipper stops. Such a reply must
 // not renew the door observation used for screen wake.
 if(status.contains("webhooks")&&(!status.at("webhooks").is_object()||status.at("webhooks").value("state","")!="ready")){
  sink(-1,-1,-1);return false;
 }
 return publish_case_light_observation(status.at("wmp_case_light"),case_light_doors(status),received_at,sink);
}
inline void publish_subscribed_case_light_status(const Json&status,std::int64_t received_at,CaseLightStatusSink sink){
 if(!sink)return;
 const auto webhooks=status.find("webhooks");
 if(webhooks==status.end()||!webhooks->is_object()||webhooks->value("state","")!="ready"){
  sink(-1,-1,-1);return;
 }
 const auto&screen=status.at("wmp_screen");
 const auto light=screen.find("case_light");
 if(light==screen.end())return;
 int doors=0;bool found=false;
 int bit=1;
 for(const auto*field:{"door_1","door_2"}){
  const auto state=screen.find(field);
  if(state!=screen.end()){
   if(*state=="RELEASED"){doors|=bit;found=true;}
   else if(*state=="PRESSED")found=true;
  }
  bit<<=1;
 }
 publish_case_light_observation(*light,found?doors:-1,received_at,sink);
}
inline void invalidate_case_light_status(CaseLightStatusSink sink){if(sink)sink(-1,-1,-1);}
}}
