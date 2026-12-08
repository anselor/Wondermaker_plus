// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Figure: a small static drawing made of filled rectangles, captions, lines
// and images in a transparent box. Neither the box nor its parts take taps.
// Deleting the parent deletes the figure; forget() drops the pointer without
// deleting.
#include "lv.hpp"
#include "../stock_dialog_backdrop.hpp"
#include <cstdint>
#include <string>
namespace wmp_ui { namespace native {
class Figure{
public:
 void*root()const{return root_;}
 bool active()const{return lv::valid(root_);}
 // A box at (x,y,w,h) of the parent, top-left aligned.
 bool open(void*parent,int x,int y,int w,int h){
  root_=lv::fn<void*(*)(void*)>(lv_obj_create)(parent);if(!lv::valid(root_)){root_=nullptr;return false;}
  stock_dialog_backdrop(root_);lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(root_,2);
  lv::place_aligned(root_,x,y,w,h);return true;
 }
 void forget(){root_=nullptr;}
 // A filled rectangle in figure coordinates.
 void*rect(int x,int y,int w,int h,std::uint32_t rgb){
  if(!active())return nullptr;
  auto*node=lv::fn<void*(*)(void*)>(lv_obj_create)(root_);if(!node)return nullptr;
  stock_dialog_backdrop(node);lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(node,2);
  lv::background(node,rgb);lv::place_aligned(node,x,y,w,h);
  return node;
 }
 // lv_point_t.
 struct Point{std::int16_t x,y;};
 // A polyline of count points in a w x h box at (x,y). LVGL keeps the points
 // pointer, so points must outlive the line (normally a static array).
 void*line(const Point*points,std::uint16_t count,int x,int y,int w,int h,int width,std::uint32_t rgb){
  if(!active())return nullptr;
  auto*node=lv::fn<void*(*)(void*)>(lv_line_create)(root_);if(!node)return nullptr;
  lv::style_value(node,lv_obj_set_style_line_width,width);
  lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_line_color)(node,rgb,0);
  lv::fn<void(*)(void*,const Point*,std::uint16_t)>(lv_line_set_points)(node,points,count);
  lv::place(node,x,y,w,h);
  return node;
 }
 // An image of an lv_img_dsc_t (or a path) at (x,y), w x h.
 void*image(const void*source,int x,int y,int w,int h){
  if(!active())return nullptr;
  auto*node=lv::fn<void*(*)(void*)>(lv_img_create)(root_);if(!node)return nullptr;
  lv::fn<void(*)(void*,const void*)>(lv_img_set_src)(node,source);lv::place(node,x,y,w,h);
  return node;
 }
 // A caption in figure coordinates.
 void*caption(int x,int y,int w,int h,const std::string&text,std::uintptr_t font=lv::theme::font_body,std::uint32_t rgb=lv::theme::text){
  if(!active())return nullptr;
  auto*node=lv::fn<void*(*)(void*)>(lv_label_create)(root_);if(!node)return nullptr;
  lv::text(node,text);lv::style_label(node,font,rgb);lv::place_aligned(node,x,y,w,h);
  return node;
 }
private:
 void*root_=nullptr;
};
}}
