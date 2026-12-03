// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// TempField: the one formatter for "actual / target C" temperature text and
// the Tools page nozzle temperature control (caption, target button, off).
// Callers convert readings to whole degrees themselves (truncate or round).
#include "../../model.hpp"
#include <string>
namespace wmp_ui { namespace native {
struct TempField{
 enum class Unit{c,degrees_c};  // " C" or " °C"
 static const char*suffix(Unit unit){return unit==Unit::c?" C":" \xc2\xb0""C";}
 // "187 / 250 C"
 static std::string value(int actual,int target,Unit unit=Unit::c){
  return std::to_string(actual)+" / "+std::to_string(target)+suffix(unit);
 }
 // "Head 2: 187 / 250 C"
 static std::string line(const std::string&label,int actual,int target,Unit unit=Unit::c){
  return label+": "+value(actual,target,unit);
 }
 // Appends line() to newline-separated text.
 static void append(std::string&lines,const std::string&label,int actual,int target,Unit unit=Unit::c){
  if(!lines.empty())lines+='\n';
  lines+=line(label,actual,target,unit);
 }
 // Target button caption for one head: "?" when there is no reading.
 static std::string target_caption(const Json&head){
  const std::string actual=head.is_object()&&head.contains("actual")?std::to_string(int(head["actual"].get<double>())):"?";
  return actual+" / "+std::to_string(head.is_object()?head.value("target",0):0)+suffix(Unit::c);
 }
 // Builds "Nozzle temperature", the target button (opens the keypad) and the
 // X (heater off) button through the host's keyed controls. The X button keeps
 // its existing 38x40 size.
 template<class Host>
 static void control(Host&host,const Json&head,int x,int y,int width){
  host.label("actual","Nozzle temperature",x,y,width,22);
  host.button("target",target_caption(head),x,y+24,width-44,40);
  host.button("off","X",x+width-38,y+24,38,40);
  // Heater controls are never held by another operation.
  host.enabled("target",head.is_object());host.enabled("off",true);
 }
};
}}
