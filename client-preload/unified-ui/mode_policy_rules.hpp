// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// ModePolicy decisions that use the shared status helpers in model.hpp.
#include "model.hpp"
namespace wmp_ui {
inline bool ModePolicy::swap(const Json&loaded,const std::string&source){
 const auto current=loaded.value("source","");
 return loaded.value("state","")=="loaded"&&!current.empty()&&current!=source&&
  current.compare(0,9,"external:")!=0&&current.find(':')!=std::string::npos&&
  source.compare(0,9,"external:")!=0&&source.find(':')!=std::string::npos;
}
inline Permission ModePolicy::filament_action(const std::string&head,const std::string&action,const Json&source)const{
 const auto&data=*data_;
 const auto label=head_label(head,"this head");
 if(!data.value("capabilities",Json::object()).value(action,false))return Permission::refuse("Load and unload are not available on this printer.");
 if(!fresh_)return Permission::refuse("Waiting for the printer...");
 if(data.value("calibration_active",false))return Permission::refuse("Finish calibration first.");
 if(job()=="printing")return Permission::refuse("Pause or finish the print first.");
 const auto running=[&](const char*key){const auto state=data.value(key,Json::object()).value("state","");return state=="pending"||state=="running";};
 if(running("filament_operation")||running("toolhead_operation")||running("extruder_service")||filament_service_blocked(data))
  return Permission::refuse("Wait for the current operation to finish.");
 Json row;for(const auto&h:data.value("heads",Json::array()))if(h.value("id","")==head){row=h;break;}
 if(!row.is_object())return Permission::refuse("This head is not available.");
 const auto loaded=row.value("loaded",Json::object());
 if(action=="load"&&loaded.value("state","")=="loaded"&&loaded.value("sensor_present",true)!=false&&
    !(ace_source(source)&&swap(loaded,source.value("id",""))))
  return Permission::refuse("Unload "+label+" first.");
 return {};
}
inline Permission ModePolicy::filament_edit(const std::string&head)const{
 if(filament_identity_editable(*data_,head))return {};
 return Permission(false,filament_identity_reason(*data_,head));
}
inline bool ModePolicy::toolhead_action(bool pending)const{
 return !pending&&fresh_&&controlled()&&data_->value("capabilities",Json::object()).value("toolhead_action",false);
}
inline bool ModePolicy::nozzle_edit(bool pending)const{
 return (standalone()||!pending)&&fresh_&&data_->value("capabilities",Json::object()).value("save_nozzle",false);
}
}
