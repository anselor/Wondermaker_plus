// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "running_now.hpp"
#include "running_now_sources.hpp"
#include "stock_api.hpp"
#include "ui/lv.hpp"
#include <functional>
#include <string>
#include <vector>
namespace wmp_ui { namespace native {
// The status-bar icon for RunningNow, its short list and the Save/Discard
// choice for calibration results. The icon sits between the stock warning
// text (x 14..475) and the Wi-Fi icon (x 600) of the 800x55 stock status
// bar; it never shows text, so it cannot hide another alert. The list and
// the dialog open on the system layer: the stock firmware hides the top layer
// when it closes a popup (it stays hidden on Home) and cleans it when it shows
// a warning (docs/upstream-client-callers.md, warning constructor 0x54c93c).
class RunningNowView {
public:
 // Open the view of this entry ("save-calibration" opens Save/Discard here).
 std::function<void(const std::string&)> open;
 std::function<void()> save,discard;

 static constexpr int icon_x=532,icon_w=60,bar_h=55;
 static constexpr std::uint32_t failed_colour=0xffe53935U,save_colour=lv::theme::accent;

 // Keep the icon in the current page's status bar (null: none on screen).
 void update(const RunningNow&registry,void*statusbar){
  entries_=registry.entries();
  if(registry.empty()||!lv::valid(statusbar)){remove_icon();close_list();if(registry.find("save-calibration")==nullptr)close_dialog();return;}
  const auto key=registry.icon()+"|"+registry.badge();
  if(lv::valid(button_)&&statusbar==bar_&&key==rendered_)return;
  remove_icon();
  if(!build_icon(statusbar,registry.icon(),registry.badge()))return;
  bar_=statusbar;rendered_=key;
  if(lv::valid(list_))show_list();
 }
 bool icon_shown()const{return lv::valid(button_);}
 bool list_shown()const{return lv::valid(list_);}
 bool dialog_shown()const{return lv::valid(dialog_);}
 // The Save/Discard choice for pending calibration results.
 // discard: offer Discard (a pending bed mesh only while the printer can
 // discard it); without it the dialog offers Save, and a tap outside closes.
 bool show_save_dialog(bool discard=true){
  close_list();close_dialog();
  auto*layer=overlay_layer();if(!layer)return false;
  dialog_=backdrop(layer);if(!dialog_)return false;
  auto*panel=box(dialog_,140,90,520,300,lv::theme::card);
  auto*message=lv::fn<void*(*)(void*)>(lv_label_create)(panel);
  if(!panel||!message){close_dialog();return false;}
  lv::caption(message,std::string("Save calibration results?\n\nSave writes them to the printer settings and restarts the printer firmware. ")+
   std::string(discard?"Discard restores the saved bed mesh without a restart; other results stay until the next restart.":
   "The new bed mesh can be discarded once the printer is idle."),
   lv::theme::font_body,lv::theme::text);
  lv::place(message,20,16,480,180);lv::fn<void(*)(void*,int)>(lv_label_set_long_mode)(message,0);
  save_=discard?action(panel,"Save",20,220,230,64,lv::theme::accent):action(panel,"Save",145,220,230,64,lv::theme::accent);
  discard_=discard?action(panel,"Discard",270,220,230,64,lv::theme::panel):nullptr;
  if(!save_||(discard&&!discard_)){close_dialog();return false;}
  return true;
 }
 void close_list(){auto*p=list_;list_=nullptr;rows_.clear();if(lv::valid(p))lv::fn<void(*)(void*)>(lv_obj_del)(p);}
 void close_dialog(){auto*p=dialog_;dialog_=save_=discard_=nullptr;if(lv::valid(p))lv::fn<void(*)(void*)>(lv_obj_del)(p);}
 // Tap on the icon: the one entry, or the list of several.
 void tapped(const std::string&key){
  if(!key.empty()){close_list();if(open)open(key);return;}
  if(lv::valid(list_))close_list();else show_list();
 }

private:
 void*button_=nullptr,*bar_=nullptr,*list_=nullptr,*dialog_=nullptr,*save_=nullptr,*discard_=nullptr;
 std::string rendered_;std::vector<RunningEntry> entries_;std::vector<std::pair<void*,std::string>> rows_;

 static void*overlay_layer(){
  auto*display=lv::fn<void*(*)()>(lv_disp_get_default)();
  auto*layer=lv::fn<void*(*)(void*)>(lv_disp_get_layer_sys)(display);
  return lv::valid(layer)&&!lv::has_hidden_flag(layer)?layer:nullptr;
 }
 // A plain object: no theme padding, border or radius; not clickable, so a
 // tap reaches the control it belongs to.
 static void*shape(void*parent,int x,int y,int w,int h,std::uint32_t colour,int radius=0){
  auto*o=lv::fn<void*(*)(void*)>(lv_obj_create)(parent);if(!o)return nullptr;
  for(auto property:{lv_obj_set_style_border_width,lv_obj_set_style_pad_top,lv_obj_set_style_pad_bottom,
                     lv_obj_set_style_pad_left,lv_obj_set_style_pad_right})lv::style_value(o,property,0);
  lv::style_value(o,lv_obj_set_style_radius,radius);
  lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(o,2|16); // not CLICKABLE, not SCROLLABLE
  lv::place(o,x,y,w,h);lv::background(o,colour);
  return o;
 }
 static void*ring(void*parent,int x,int y,int d,int width,std::uint32_t colour){
  auto*o=shape(parent,x,y,d,d,colour,0x7fff);if(!o)return nullptr;
  lv::style_value(o,lv_obj_set_style_bg_opa,0);
  lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_border_color)(o,colour,0);
  lv::style_value(o,lv_obj_set_style_border_width,width);
  return o;
 }
 // 32x32 glyphs drawn from plain shapes at (x, y).
 static bool glyph(void*parent,const std::string&icon,int x,int y){
  const auto c=lv::theme::text;
  if(icon==running_icon::filament) // a spool: rim and hub
   return ring(parent,x+1,y+1,30,4,c)&&shape(parent,x+11,y+11,10,10,c,0x7fff);
  if(icon==running_icon::calibration){ // a bed mesh: 3 x 3 points
   for(int i=0;i<9;++i)if(!shape(parent,x+1+(i%3)*11,y+1+(i/3)*11,8,8,c,2))return false;
   return true;
  }
  if(icon==running_icon::head) // a toolhead: body and nozzle
   return shape(parent,x+5,y+2,22,18,c,3)&&shape(parent,x+12,y+20,8,6,c)&&shape(parent,x+14,y+26,4,4,c);
  for(int i=0;i<3;++i)if(!shape(parent,x+2+i*11,y+12,8,8,c,0x7fff))return false; // busy: three dots
  return true;
 }
 bool build_icon(void*statusbar,const std::string&icon,const std::string&badge){
  button_=lv::fn<void*(*)(void*)>(lv_obj_create)(statusbar);if(!button_)return false;
  for(auto property:{lv_obj_set_style_border_width,lv_obj_set_style_radius,lv_obj_set_style_pad_top,
                     lv_obj_set_style_pad_bottom,lv_obj_set_style_pad_left,lv_obj_set_style_pad_right,lv_obj_set_style_bg_opa})
   lv::style_value(button_,property,0);
  lv::fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(button_,2);
  lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(button_,16);
  lv::place(button_,icon_x,0,icon_w,bar_h);
  if(!lv::on_event<RunningNowView,&RunningNowView::icon_event>(button_,lv::event_clicked,this)||
     !lv::on_event<RunningNowView,&RunningNowView::icon_event>(button_,lv::event_delete,this)||
     !glyph(button_,icon,(icon_w-32)/2,(bar_h-32)/2)){remove_icon();return false;}
  if(!badge.empty()&&!shape(button_,icon_w-18,6,14,14,badge=="failed"?failed_colour:save_colour,0x7fff)){remove_icon();return false;}
  return true;
 }
 void remove_icon(){auto*p=button_;button_=bar_=nullptr;rendered_.clear();if(lv::valid(p))lv::fn<void(*)(void*)>(lv_obj_del)(p);}
 void icon_event(void*event){
  const auto code=lv::event_code(event);
  if(code==lv::event_delete){if(lv::event_target(event)==button_){button_=bar_=nullptr;rendered_.clear();close_list();}return;}
  if(lv::event_target(event)!=button_)return;
  tapped(entries_.size()==1?entries_[0].key:std::string());
 }
 // A full-screen transparent layer: a tap outside the panel closes it.
 void*backdrop(void*layer){
  auto*o=lv::fn<void*(*)(void*)>(lv_obj_create)(layer);if(!o)return nullptr;
  for(auto property:{lv_obj_set_style_border_width,lv_obj_set_style_radius,lv_obj_set_style_pad_top,
                     lv_obj_set_style_pad_bottom,lv_obj_set_style_pad_left,lv_obj_set_style_pad_right})lv::style_value(o,property,0);
  lv::background(o,0xff000000U,96);lv::place(o,0,0,800,480);
  lv::fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(o,2);lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(o,16);
  if(!lv::on_event<RunningNowView,&RunningNowView::popup_event>(o,lv::event_clicked,this)||
     !lv::on_event<RunningNowView,&RunningNowView::popup_event>(o,lv::event_delete,this)){lv::fn<void(*)(void*)>(lv_obj_del)(o);return nullptr;}
  return o;
 }
 static void*box(void*parent,int x,int y,int w,int h,std::uint32_t colour){
  auto*o=shape(parent,x,y,w,h,colour,8);if(o)lv::fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(o,2); // swallows taps
  return o;
 }
 void*action(void*parent,const std::string&text,int x,int y,int w,int h,std::uint32_t colour){
  auto*b=box(parent,x,y,w,h,colour);if(!b)return nullptr;
  auto*l=lv::fn<void*(*)(void*)>(lv_label_create)(b);if(!l)return nullptr;
  lv::caption(l,text,lv::theme::font_action,lv::theme::text);
  lv::fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_text_align)(l,2,0);lv::place(l,0,(h-24)/2,w,28);
  return lv::on_event<RunningNowView,&RunningNowView::popup_event>(b,lv::event_clicked,this)?b:nullptr;
 }
 // One 64 px row per entry under the icon: its name and, for a failure or a
 // result to save, a coloured mark.
 void show_list(){
  close_list();if(entries_.empty())return;
  auto*layer=overlay_layer();if(!layer)return;
  list_=backdrop(layer);if(!list_)return;
  const int rows=int(std::min<std::size_t>(entries_.size(),6)),w=360,x=800-w-8;
  auto*panel=box(list_,x,bar_h,w,rows*64+8,lv::theme::card);if(!panel){close_list();return;}
  for(int i=0;i<rows;++i){
   const auto&e=entries_[i];
   auto*row=box(panel,4,4+i*64,w-8,60,lv::theme::panel);if(!row){close_list();return;}
   if(!glyph(row,e.icon,12,14)){close_list();return;}
   auto*label=lv::fn<void*(*)(void*)>(lv_label_create)(row);if(!label){close_list();return;}
   lv::caption(label,e.label,lv::theme::font_large,lv::theme::text);lv::place(label,56,16,w-8-56-40,30);
   lv::fn<void(*)(void*,int)>(lv_label_set_long_mode)(label,1); // LV_LABEL_LONG_DOT
   if(e.state!=RunningState::running&&!shape(row,w-8-30,23,14,14,e.state==RunningState::failed?failed_colour:save_colour,0x7fff)){close_list();return;}
   if(!lv::on_event<RunningNowView,&RunningNowView::popup_event>(row,lv::event_clicked,this)){close_list();return;}
   rows_.push_back({row,e.key});
  }
 }
 void popup_event(void*event){
  auto*target=lv::event_target(event);
  if(lv::event_code(event)==lv::event_delete){
   if(target==list_){list_=nullptr;rows_.clear();}
   if(target==dialog_)dialog_=save_=discard_=nullptr;
   return;
  }
  if(target==list_){close_list();return;}
  if(target==dialog_){close_dialog();return;}
  for(const auto&row:rows_)if(row.first==target){const auto key=row.second;close_list();if(open)open(key);return;}
  if(target==save_){close_dialog();if(save)save();return;}
  if(target==discard_){close_dialog();if(discard)discard();return;}
 }
};
}}
