// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// TextBlock: a wrapping label of fixed width whose height follows its text,
// for the body of a scrollable page. The label keeps LVGL's content height,
// so long text extends the scroll range of its parent.
#include "lv.hpp"
#include <cstdint>
namespace wmp_ui { namespace native {
struct TextBlock{
 // Returns the label, or null when allocation fails.
 static void*create(void*parent,int x,int y,int width,std::uintptr_t font=lv::theme::font_body,std::uint32_t rgb=lv::theme::text){
  auto*label=lv::fn<void*(*)(void*)>(lv_label_create)(parent);if(!label)return nullptr;
  lv::fn<void(*)(void*,int,int)>(lv_obj_set_pos)(label,x,y);
  lv::fn<void(*)(void*,int)>(lv_obj_set_width)(label,width);
  lv::fn<void(*)(void*,int)>(lv_label_set_long_mode)(label,0); // LV_LABEL_LONG_WRAP
  lv::style_label(label,font,rgb);
  return label;
 }
 static void width(void*label,int width){lv::fn<void(*)(void*,int)>(lv_obj_set_width)(label,width);}
};
}}
