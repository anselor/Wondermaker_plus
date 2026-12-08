// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// A refused openACE G-code command ("!! openace: Head 2 could not be
// unloaded: ...") reaches the stock WARNING popup (draw_warning_pop_callback,
// 0x54c93c), whose RESTART button runs FIRMWARE_RESTART. Klipper is still
// ready after a command error, so WM+ shows the message in the tab pane with
// DONE instead. A Klipper shutdown or error keeps the stock popup.
#include "klipper_error_text.hpp"
#include "../model.hpp"
#include <cstring>
#include <string>
namespace wmp_ui { namespace native {
// The message after "openace:", without "!! " and Klipper's error wrappers;
// empty when the text is not an openACE message.
inline std::string openace_command_error_text(const char*text){
 if(!text)return "";
 const auto size=strnlen(text,500);if(size>=500)return "";
 std::string value(text,size);
 if(value.compare(0,3,"!! ")==0)value.erase(0,3);
 value=klipper_error_text(value);
 static const std::string prefix="openace:";
 if(value.compare(0,prefix.size(),prefix)!=0)return "";
 value.erase(0,prefix.size());
 const auto first=value.find_first_not_of(" \t\r\n"),last=value.find_last_not_of(" \t\r\n");
 return first==std::string::npos?std::string():value.substr(first,last-first+1);
}
// Only a fresh status with Klipper ready proves the popup is not a shutdown.
inline bool openace_command_error_owned(const Json&data)noexcept{
 try{return data.is_object()&&data.value("fresh",false)&&data.value("printer_state","")=="ready";}
 catch(...){return false;}
}
// The same text is already on screen as an openACE attention reason on the
// visible Filament page.
inline bool openace_command_error_shown(const Json&data,const std::string&message,bool filament_visible)noexcept{
 try{
  if(!filament_visible||!data.is_object()||!data.value("fresh",false)||!mode_of(data).openace())return false;
  for(const auto&repair:data.value("filament_repairs",Json::array()))
   if(repair.is_object()&&repair.value("reason",Json())==message)return true;
 }catch(...){}
 return false;
}
}}
