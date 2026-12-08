// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// SettingsRow: a drill-down row as in the stock Settings and About lists,
// 56 px tall: the title at the left, a value, a chevron at the right and a
// separator line along the top, all in MyriadPro_Regular_22 white. Taps on
// the captions, chevron and line reach the row; the owner binds the row.
#include "lv.hpp"
#include "../stock_dialog_backdrop.hpp"
#include <cstdint>
#include <string>
namespace wmp_ui { namespace native {
struct SettingsRow{
 static constexpr int height=56;
 void*row=nullptr,*title=nullptr,*value=nullptr;
 // A row at the top of `list`, `width` wide. Returns an empty row (null
 // members) when the row object cannot be created.
 static SettingsRow create(void*list,const std::string&title,const std::string&value,int width){
  SettingsRow r;
  r.row=lv::fn<void*(*)(void*)>(lv_obj_create)(list);if(!r.row)return r;
  stock_dialog_backdrop(r.row);lv::place_aligned(r.row,0,0,width,height);
  r.title=lv::fn<void*(*)(void*)>(lv_label_create)(r.row);caption(r.title,title,35,250);
  r.value=lv::fn<void*(*)(void*)>(lv_label_create)(r.row);caption(r.value,value,424,width-474);
  // The static points outlive LVGL's retained point pointer.
  auto*chevron=lv::fn<void*(*)(void*)>(lv_line_create)(r.row);
  struct Point{std::int16_t x,y;};
  static const Point right[]={{0,0},{10,11},{0,22}};
  lv::fn<void(*)(void*,const Point*,std::uint16_t)>(lv_line_set_points)(chevron,right,3);
  lv::fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_line_width)(chevron,2,0);
  lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_line_color)(chevron,0xffffffffU,0);
  lv::fn<void(*)(void*,int,int)>(lv_obj_set_pos)(chevron,width-44,17);
  lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(chevron,2);
  auto*line=lv::fn<void*(*)(void*)>(lv_obj_create)(r.row);stock_dialog_backdrop(line);lv::place_aligned(line,25,0,width-50,1);
  lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(line,2);
  lv::background(line,0xff707070U,127);
  return r;
 }
private:
 static void caption(void*label,const std::string&text,int x,int width){
  lv::caption_text(label,text);lv::place_aligned(label,x,12,width,32);
  lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(label,2);
  lv::style_label(label,MyriadPro_Regular_22,0xffffffffU);
 }
};
}}
