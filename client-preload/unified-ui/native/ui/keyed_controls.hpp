// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// KeyedControls: stock-styled controls kept in a KeyedTree, for views that
// re-render in place every frame (the ACE filaments page). Each call returns
// the keyed object, created on first use; text and stock styles are written
// through the tree, so an unchanged frame allocates nothing. Event bindings
// and enabled rules stay with the caller.
//   panel         - stock panel (style 0x463c908), not scrollable; key "" uses
//                   the position
//   rule          - 1 px line in a solid colour
//   label         - body font, theme text colour, keyed by position
//   text_label    - wrapping label with a set width and the height of its
//                   text (never sized), so a scroll pane's content height
//                   counts every line; keyed by name
//   button        - stock button; its caption label is the first child,
//                   centred
//   header_action - transparent 34 px header target (or a taller one with
//                   the caption in its top 34 px) with a bold caption
//                   right-aligned; disabled captions are muted
//   form_dropdown - stock dropdown in the editor look (20 px text)
//   head_dropdown - stock dropdown in the head-selector look; a changed
//                   choice gets an orange border and fill
//   options       - dropdown options and selection, written only on change
//   image         - stock image recoloured to one colour, not clickable
//   scroll_pane   - an unkeyed vertical scroll pane for the view itself
#include "keyed_tree.hpp"
#include "../button_caption.hpp"
#include "../stock_dialog_backdrop.hpp"
#include <string>
namespace wmp_ui { namespace native {

struct KeyedControls {
 static constexpr std::uintptr_t panel_style=0x463c908,button_style=0x463c8e8,button_pressed_style=0x463c8f8;
 static constexpr int header_action_height=34,head_dropdown_height=42;
 // Finger-sized header targets (auto-preload pages): caption in the top 34 px.
 static constexpr int preload_header_height=48;

 static void*panel(KeyedTree&tree,void*parent,int x,int y,int w,int h,const std::string&key=""){
  auto*p=tree.widget(parent,lv_obj_create,"panel:"+(key.empty()?KeyedTree::position_key(x,y):key));
  tree.style(p,panel_style);lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(p,16);lv::place_aligned(p,x,y,w,h);return p;
 }
 static void*rule(KeyedTree&tree,void*parent,int x,int y,int w,std::uint32_t colour){
  auto*p=panel(tree,parent,x,y,w,1);stock_dialog_backdrop(p);lv::background(p,colour);return p;
 }
 static void*label(KeyedTree&tree,void*parent,const std::string&text,int x,int y,int w,int h){
  auto*p=tree.widget(parent,lv_label_create,KeyedTree::position_key(x,y));
  lv::style_label(p,lv::theme::font_body,lv::theme::text);tree.text(p,text);lv::place_aligned(p,x,y,w,h);return p;
 }
 // A fresh LVGL label is LV_SIZE_CONTENT tall; only the width is set here.
 static void*text_label(KeyedTree&tree,void*parent,const std::string&key,const std::string&text,int x,int y,int w,std::uintptr_t font=lv::theme::font_body){
  auto*p=tree.widget(parent,lv_label_create,"text:"+key);
  lv::style_label(p,font,lv::theme::text);tree.text(p,text);
  lv::fn<void(*)(void*,int)>(lv_label_set_long_mode)(p,0);
  lv::fn<void(*)(void*,int)>(lv_obj_set_width)(p,w);lv::align(p,1,x,y);return p;
 }
 static void*button(KeyedTree&tree,void*parent,const std::string&id,const std::string&text,int x,int y,int w,int h){
  auto*p=tree.widget(parent,lv_btn_create,id+":"+KeyedTree::position_key(x,y));
  tree.style(p,button_style);tree.style(p,button_pressed_style,0x20);lv::place_aligned(p,x,y,w,h);
  label(tree,p,text,6,4,w-12,h-8);center_button_caption(p,caption(p),text);return p;
 }
 static void*header_action(KeyedTree&tree,void*parent,const std::string&id,const std::string&text,int x,int width,bool enabled,int height=header_action_height){
  auto*p=tree.widget(parent,lv_obj_create,"action:"+id);
  stock_dialog_backdrop(p);lv::place_aligned(p,x,0,width,height);
  label(tree,p,text,4,2,width-8,26);
  auto*c=caption(p);lv::font(c,lv::theme::font_action);lv::style_value(c,lv_obj_set_style_text_align,2);
  lv::enabled(p,enabled);if(!enabled)lv::colour(c,lv::theme::muted);
  return p;
 }
 static void*form_dropdown(KeyedTree&tree,void*parent,const std::string&key,int x,int y,int w,int h){
  auto*p=tree.widget(parent,lv_dropdown_create,key);
  tree.style(p,button_style);lv::place_aligned(p,x,y,w,h);
  lv::font(p,MyriadPro_Regular_20);
  lv::fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(p,reinterpret_cast<void*>(lv_font_montserrat_14),0x20000);
  lv::style_value(p,lv_obj_set_style_pad_top,10);lv::colour(p,lv::theme::text);
  return p;
 }
 static void*head_dropdown(KeyedTree&tree,void*parent,const std::string&key,int x,int y,int w,bool changed){
  auto*p=tree.widget(parent,lv_dropdown_create,key);
  tree.style(p,button_style);lv::place_aligned(p,x,y,w,head_dropdown_height);
  lv::style_value(p,lv_obj_set_style_border_width,changed?3:0);
  lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_border_color)(p,0xffff8b45U,0);
  lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(p,changed?0xff693c2cU:0xff505256U,0);
  lv::font(p,lv_font_montserrat_14);lv::style_value(p,lv_obj_set_style_pad_top,12);lv::colour(p,lv::theme::text);
  return p;
 }
 // Returns true when new options closed the dropdown's open list.
 static bool options(KeyedTree&tree,void*dropdown,const std::string&options,unsigned selected){
  auto&entry=tree.record(dropdown);bool closed=false;
  if(entry.options!=options){
   if(lv::fn<bool(*)(void*)>(lv_dropdown_is_open)(dropdown)){lv::fn<void(*)(void*)>(lv_dropdown_close)(dropdown);closed=true;}
   lv::fn<void(*)(void*,const char*)>(lv_dropdown_set_options)(dropdown,options.c_str());entry.options=options;
  }
  if(lv::fn<unsigned(*)(void*)>(lv_dropdown_get_selected)(dropdown)!=selected)lv::fn<void(*)(void*,unsigned)>(lv_dropdown_set_selected)(dropdown,selected);
  return closed;
 }
 static void*image(KeyedTree&tree,void*parent,const std::string&key,const void*source,int x,int y,int w,int h,std::uint32_t rgb){
  auto*p=tree.widget(parent,lv_img_create,key);
  lv::fn<void(*)(void*,const void*)>(lv_img_set_src)(p,source);
  lv::place_aligned(p,x,y,w,h);
  lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_img_recolor)(p,rgb,0);
  lv::fn<void(*)(void*,unsigned char,unsigned)>(lv_obj_set_style_img_recolor_opa)(p,255,0);
  lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(p,2);
  return p;
 }
 // Null when allocation fails. The pane belongs to the caller, not the tree.
 static void*scroll_pane(void*parent){
  auto*p=lv::fn<void*(*)(void*)>(lv_obj_create)(parent);if(!p)return nullptr;
  lv::fn<void(*)(void*,int)>(lv_obj_set_scroll_dir)(p,12);
  lv::fn<void(*)(void*,int)>(lv_obj_set_scrollbar_mode)(p,3);
  return p;
 }
 static void*caption(void*button){return lv::fn<void*(*)(void*,int)>(lv_obj_get_child)(button,0);}
};

}}
