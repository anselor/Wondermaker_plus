// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// TempField: the one formatter for "actual / target C" temperature text and
// the Tools page nozzle temperature control (caption, target button, off).
// Callers convert readings to whole degrees themselves (truncate or round).
// stepper() builds a "<caption>  -  55 °C  +" target chooser.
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
 // X (heater off) button through the host's keyed controls: buttons
 // `height` tall, X `off_width` wide (38 x 40 by default).
 template<class Host>
 static void control(Host&host,const Json&head,int x,int y,int width,int height=40,int off_width=38){
  host.label("actual","Nozzle temperature",x,y,width,22);
  host.button("target",target_caption(head),x,y+24,width-off_width-6,height);
  host.button("off","X",x+width-off_width,y+24,off_width,height);
  // Heater controls are never held by another operation.
  host.enabled("target",head.is_object());host.enabled("off",true);
 }
 // "55 °C"
 static std::string degrees(int value){return std::to_string(value)+suffix(Unit::degrees_c);}
 // value moved by delta and kept within [low, high].
 static int stepped(int value,int delta,int low,int high){
  const int next=value+delta;return next<low?low:next>high?high:next;
 }
 // Stepper geometry: 48x48 buttons, a 72 px value between them and the
 // caption 8 px left of the "-" button.
 static constexpr int stepper_button=48,stepper_value=72,stepper_gap=4,stepper_caption_gap=8;
 static constexpr int stepper_width=2*stepper_button+stepper_value+2*stepper_gap;
 // Controls "<id>:caption", "<id>:down", "<id>:value" and "<id>:up". The
 // "+" button ends at `right`; the buttons and value span y..y+48. The
 // caption is right-aligned by the owner in caption_width x 20 at caption_y.
 // "-" is disabled at low and "+" at high.
 template<class Host>
 static void stepper(Host&host,const std::string&id,const std::string&caption,int value,int low,int high,
                     int right,int y,int caption_width,int caption_y){
  const int down=right-stepper_width;
  host.label(id+":caption",caption,down-stepper_caption_gap-caption_width,caption_y,caption_width,20);
  host.button(id+":down","-",down,y,stepper_button,stepper_button);
  host.label(id+":value",degrees(value),down+stepper_button+stepper_gap,y+10,stepper_value,28);
  host.button(id+":up","+",right-stepper_button,y,stepper_button,stepper_button);
  host.enabled(id+":down",value>low);host.enabled(id+":up",value<high);
 }
};
}}
