// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Status glyphs: small icons drawn from plain shapes (no image assets), and
// the transparent tap target that carries them in the stock status bar.
// Shapes are not clickable, so a tap reaches the control they belong to.
#include "lv.hpp"
namespace wmp_ui { namespace native {
namespace glyph {
constexpr int round=0x7fff;   // LV_RADIUS_CIRCLE
// A filled shape: no theme padding or border; not clickable, not scrollable.
inline void*shape(void*parent,int x,int y,int w,int h,std::uint32_t colour,int radius=0){
 auto*o=lv::fn<void*(*)(void*)>(lv_obj_create)(parent);if(!o)return nullptr;
 for(auto property:{lv_obj_set_style_border_width,lv_obj_set_style_pad_top,lv_obj_set_style_pad_bottom,
                    lv_obj_set_style_pad_left,lv_obj_set_style_pad_right})lv::style_value(o,property,0);
 lv::style_value(o,lv_obj_set_style_radius,radius);
 lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(o,2|16); // not CLICKABLE, not SCROLLABLE
 lv::place(o,x,y,w,h);lv::background(o,colour);
 return o;
}
// A circle outline of diameter d and line width `width`.
inline void*ring(void*parent,int x,int y,int d,int width,std::uint32_t colour){
 auto*o=shape(parent,x,y,d,d,colour,round);if(!o)return nullptr;
 lv::style_value(o,lv_obj_set_style_bg_opa,0);
 lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_border_color)(o,colour,0);
 lv::style_value(o,lv_obj_set_style_border_width,width);
 return o;
}
// A filled circle of diameter d.
inline void*dot(void*parent,int x,int y,int d,std::uint32_t colour){return shape(parent,x,y,d,d,colour,round);}

// 32x32 icons with their top-left corner at (x, y).
// A spool: rim and hub.
inline bool spool(void*parent,int x,int y,std::uint32_t c=lv::theme::text){
 return ring(parent,x+1,y+1,30,4,c)&&dot(parent,x+11,y+11,10,c);
}
// A bed mesh: 3 x 3 points.
inline bool mesh(void*parent,int x,int y,std::uint32_t c=lv::theme::text){
 for(int i=0;i<9;++i)if(!shape(parent,x+1+(i%3)*11,y+1+(i/3)*11,8,8,c,2))return false;
 return true;
}
// A toolhead: body and nozzle.
inline bool toolhead(void*parent,int x,int y,std::uint32_t c=lv::theme::text){
 return shape(parent,x+5,y+2,22,18,c,3)&&shape(parent,x+12,y+20,8,6,c)&&shape(parent,x+14,y+26,4,4,c);
}
// Busy: three dots.
inline bool busy(void*parent,int x,int y,std::uint32_t c=lv::theme::text){
 for(int i=0;i<3;++i)if(!dot(parent,x+2+i*11,y+12,8,c))return false;
 return true;
}

// A transparent tap target: no padding, border, radius or background;
// clickable, not scrollable.
inline void*hit_area(void*parent,int x,int y,int w,int h){
 auto*o=lv::fn<void*(*)(void*)>(lv_obj_create)(parent);if(!o)return nullptr;
 for(auto property:{lv_obj_set_style_border_width,lv_obj_set_style_radius,lv_obj_set_style_pad_top,
                    lv_obj_set_style_pad_bottom,lv_obj_set_style_pad_left,lv_obj_set_style_pad_right,lv_obj_set_style_bg_opa})
  lv::style_value(o,property,0);
 lv::fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(o,2);
 lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(o,16);
 lv::place(o,x,y,w,h);
 return o;
}
}
}}
