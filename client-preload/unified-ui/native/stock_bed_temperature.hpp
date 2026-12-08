// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Bed temperature for Maintenance Bed Leveling. A "Bed temperature  -  55 °C  +"
// stepper sits at the right of the stock Bed Leveling row of
// auto_check_prepare_page and is shown while that row is selected and
// Klipper publishes the bed limit. A run started from the page with both
// true at START sends the worker's G29 as "G29 BED=<value>"
// (Runtime::stock_calibration_command_for_worker); otherwise the vendor's
// bare G29 goes out unchanged.
//
// Stock 1.1.13 page (screen_auto_check_prepare, verified by disassembly):
// six 693x74 row buttons (_ZL3btn, auto_check_rows) at y = 75 * index in the
// scrolling list, style click_style with no padding. Row 0 is Bed Leveling,
// selected while auto_check_selected[0] is nonzero. Its 20x20 icon is at
// (36,12); "Bed Leveling" (22 px) and "Keep the bed flat to improve print
// quality." (16 px, 307 px wide) start at x 75, the second line at y 42.
#include "ui/control_set.hpp"
#include "ui/temp_field.hpp"
#include "nozzle_scrub_vendor.hpp"
#include "../model.hpp"
#include <string>
namespace wmp_ui { namespace native {
class StockBedTemperature {
public:
 // G29 accepts 40 C up to the bed heater's max_temp - 5 C, which Klipper
 // publishes as wmp_recovery bed_temperature_max. A Klipper without it may
 // not accept G29 BED=, so the field stays hidden and G29 stays bare.
 static constexpr int initial=55,low=40,step=5;
 // Right margin, caption width ("Bed temperature" is 125 px in 16 px type)
 // and the caption's line, level with the stock "Bed Leveling" title.
 static constexpr int margin=16,caption_width=128,caption_y=12;
 static const char*id(){return "bed-temperature";}
 static std::string command(int value){return "G29 BED="+std::to_string(value);}
 // The published limit; 0 when absent, not a number or below 40.
 static int high(const Json&data){
  const auto limit=data.value("bed_temperature_max",Json());
  if(!limit.is_number())return 0;
  const double value=limit.get<double>();
  return value>=low&&value<=300?int(value):0;
 }
 static bool selected(){return nozzle_scrub_vendor().selected[0]!=0;}
 static void*stock_row(){return *nozzle_scrub_vendor_data<void*const volatile>(auto_check_rows);}

 StockBedTemperature(){controls_.pressed=[this](const std::string&control){pressed(control);};}
 StockBedTemperature(const StockBedTemperature&)=delete;
 StockBedTemperature&operator=(const StockBedTemperature&)=delete;
 // Kept for this touchscreen process; a new page shows the last value.
 int value()const{return value_;}
 // The BED= value for a START now: 0 (bare G29) unless Bed Leveling is
 // selected and the limit is published; clamped into the current range.
 int start_value(const Json&data)const{
  const int limit=high(data);
  return selected()&&limit?TempField::stepped(value_,0,low,limit):0;
 }
 // Adopts the Bed Leveling row of a newly created page.
 bool attach(const Json&data){
  if(!adopt())return false;
  refresh(data);
  return true;
 }
 // Shows the stepper while Bed Leveling is selected and the limit is
 // published, within that limit. A page set up again since the last call
 // (new row 0, or the old row's controls deleted) is adopted first.
 void refresh(const Json&data){
  auto*row=stock_row();
  if(!stock_object_valid(row))return;
  if((row!=controls_.content()||!controls_.has(std::string(id())+":caption"))&&!adopt())return;
  high_=high(data);
  const std::string prefix=id();
  if(high_){
   value_=TempField::stepped(value_,0,low,high_);
   TempField::stepper(controls_,prefix,"Bed temperature",value_,low,high_,right_,top_,caption_width,caption_y);
  }
  for(const char*part:{":caption",":down",":value",":up"})controls_.visible(prefix+part,high_&&selected());
  style(prefix+":caption",lv::theme::font_body,3);style(prefix+":value",lv::theme::font_large,2);
  for(const char*part:{":down",":up"})if(controls_.has(prefix+part))lv::font(controls_.widgets(prefix+part).second,lv::theme::font_action);
 }
 // GUI tick: while the limit is published and the stepper is not on the
 // current row 0, adopt a live row 0 of the shown page. Covers pages the
 // vendor sets up without the page-open hook (Runtime::leave_stock_calibration).
 void follow(const Json&data){
  if(!high(data))return;
  auto*row=stock_row();
  if(!row||(row==controls_.content()&&controls_.has(std::string(id())+":caption")))return;
  if(stock_object_valid(row)&&lv::on_active_screen(row))attach(data);
 }
private:
 ControlSet controls_;
 // Mounts the controls on row 0 of the current page. Only a row that
 // lv_obj_is_valid confirms is read; a freed row is never touched.
 bool adopt(){
  auto*row=stock_row();
  if(!stock_object_valid(row))return false;
  const int width=stock_function<int(*)(void*)>(lv_obj_get_content_width)(row);
  const int height=stock_function<int(*)(void*)>(lv_obj_get_content_height)(row);
  if(width<600||height<TempField::stepper_button)return false;
  controls_.mount(row);right_=width-margin;top_=(height-TempField::stepper_button)/2;
  return true;
 }
 int value_=initial,high_=0,right_=0,top_=0;
 // Labels take taps so a near miss of "-" or "+" does not toggle the row.
 void style(const std::string&control,std::uintptr_t font,int align){
  if(!controls_.has(control))return;
  auto*label=controls_.widgets(control).first;
  lv::font(label,font);lv::style_value(label,lv_obj_set_style_text_align,align);
  lv::fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(label,2);
 }
 void pressed(const std::string&control){
  const std::string prefix=id();
  if(!selected()||!high_)return;
  if(control==prefix+":down")value_=TempField::stepped(value_,-step,low,high_);
  else if(control==prefix+":up")value_=TempField::stepped(value_,step,low,high_);
  else return;
  TempField::stepper(controls_,prefix,"Bed temperature",value_,low,high_,right_,top_,caption_width,caption_y);
 }
};
}}
