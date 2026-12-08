// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "running_now.hpp"
#include "running_now_sources.hpp"
#include "stock_api.hpp"
#include "ui/layer_popup.hpp"
#include "ui/status_glyph.hpp"
#include <algorithm>
#include <functional>
#include <string>
#include <vector>
namespace wmp_ui { namespace native {
// The status-bar icon for RunningNow, its short list and the Save/Discard
// choice for calibration results. The icon sits between the stock warning
// text (x 14..475) and the Wi-Fi icon (x 600) of the 800x55 stock status
// bar; it never shows text, so it cannot hide another alert. The list and
// the dialog cover the current tab's content pane (surface::tab_pane) on the
// system layer: the stock firmware hides the top layer when it closes a popup
// (it stays hidden on Home) and cleans it when it shows a warning
// (docs/upstream-client-callers.md, warning constructor 0x54c93c). The system
// layer is above every page, so they show on Home and on every tab; outside
// the pane, the sidebar and the status bar (with this icon) stay tappable.
class RunningNowView {
public:
 // Open the view of this entry ("save-calibration" opens Save/Discard here).
 std::function<void(const std::string&)> open;
 std::function<void()> save,discard;
 RunningNowView(){
  list_.pressed=[this](const std::string&key){close_list();if(open)open(key);};
  dialog_.pressed=[this](const std::string&id){
   close_dialog();
   if(id=="save"&&save)save();
   else if(id=="discard"&&discard)discard();
  };
 }
 RunningNowView(const RunningNowView&)=delete;
 RunningNowView&operator=(const RunningNowView&)=delete;

 static constexpr int icon_x=532,icon_w=60,bar_h=55;
 // Badge colours: failed red, waiting on the person yellow, save the accent orange.
 static constexpr std::uint32_t failed_colour=0xffe53935U,attention_colour=0xffffd600U,save_colour=lv::theme::accent;
 static std::uint32_t badge_colour(const std::string&badge){return badge=="failed"?failed_colour:badge=="attention"?attention_colour:save_colour;}

 // Keep the icon in the current page's status bar (null: none on screen).
 void update(const RunningNow&registry,void*statusbar){
  entries_=registry.entries();
  if(registry.empty()||!lv::valid(statusbar)){remove_icon();close_list();if(registry.find("save-calibration")==nullptr)close_dialog();return;}
  const auto key=registry.icon()+"|"+registry.badge();
  if(lv::valid(button_)&&statusbar==bar_&&key==rendered_)return;
  remove_icon();
  if(!build_icon(statusbar,registry.icon(),registry.badge()))return;
  bar_=statusbar;rendered_=key;
  if(list_.active())show_list();
 }
 bool icon_shown()const{return lv::valid(button_);}
 bool list_shown()const{return list_.active();}
 bool dialog_shown()const{return dialog_.active();}
 // The Save/Discard choice for pending calibration results.
 // discard: offer Discard (a pending bed mesh only while the printer can
 // discard it); without it the dialog offers Save, and a tap outside closes.
 bool show_save_dialog(bool discard=true){
  close_list();close_dialog();
  auto*layer=LayerPopup::system_layer();if(!layer||!dialog_.open(surface::tab_pane(layer)))return false;
  const int w=520,h=300; // Centred in the pane.
  auto*panel=dialog_.panel(dialog_.root(),(dialog_.width()-w)/2,(dialog_.height()-h)/2,w,h,lv::theme::card);
  auto*message=panel?dialog_.label(panel,std::string("Save calibration results?\n\nSave writes them to the printer settings and restarts the printer firmware. ")+
   std::string(discard?"Discard restores the saved bed mesh without a restart; other results stay until the next restart.":
   "The new bed mesh can be discarded once the printer is idle."),20,16,480,180):nullptr;
  if(!message){close_dialog();return false;}
  if(!dialog_.action(panel,"save","Save",discard?20:145,220,230,64,lv::theme::accent)||
     (discard&&!dialog_.action(panel,"discard","Discard",270,220,230,64,lv::theme::panel))){close_dialog();return false;}
  return true;
 }
 void close_list(){list_.close();}
 void close_dialog(){dialog_.close();}
 // Tap on the icon: the one entry, or the list of several.
 void tapped(const std::string&key){
  if(!key.empty()){close_list();if(open)open(key);return;}
  if(list_.active())close_list();else show_list();
 }

private:
 void*button_=nullptr,*bar_=nullptr;LayerPopup list_,dialog_;
 std::string rendered_;std::vector<RunningEntry> entries_;

 // 32x32 glyph for an entry's icon at (x, y).
 static bool draw_icon(void*parent,const std::string&icon,int x,int y){
  if(icon==running_icon::filament)return glyph::spool(parent,x,y);
  if(icon==running_icon::calibration)return glyph::mesh(parent,x,y);
  if(icon==running_icon::head)return glyph::toolhead(parent,x,y);
  return glyph::busy(parent,x,y);
 }
 bool build_icon(void*statusbar,const std::string&icon,const std::string&badge){
  button_=glyph::hit_area(statusbar,icon_x,0,icon_w,bar_h);if(!button_)return false;
  if(!lv::on_event<RunningNowView,&RunningNowView::icon_event>(button_,lv::event_clicked,this)||
     !lv::on_event<RunningNowView,&RunningNowView::icon_event>(button_,lv::event_delete,this)||
     !draw_icon(button_,icon,(icon_w-32)/2,(bar_h-32)/2)){remove_icon();return false;}
  if(!badge.empty()&&!glyph::dot(button_,icon_w-18,6,14,badge_colour(badge))){remove_icon();return false;}
  return true;
 }
 void remove_icon(){auto*p=button_;button_=bar_=nullptr;rendered_.clear();if(lv::valid(p))lv::fn<void(*)(void*)>(lv_obj_del)(p);}
 void icon_event(void*event){
  const auto code=lv::event_code(event);
  if(code==lv::event_delete){if(lv::event_target(event)==button_){button_=bar_=nullptr;rendered_.clear();close_list();}return;}
  if(lv::event_target(event)!=button_)return;
  tapped(entries_.size()==1?entries_[0].key:std::string());
 }
 // One 64 px row per entry under the icon: its name and, for a failure, a
 // wait on the person or a result to save, a coloured mark.
 void show_list(){
  close_list();if(entries_.empty())return;
  auto*layer=LayerPopup::system_layer();if(!layer||!list_.open(surface::tab_pane(layer)))return;
  // At the top-right of the pane, under the status-bar icon.
  const int rows=int(std::min<std::size_t>(entries_.size(),(list_.height()-8)/64)),w=360;
  if(rows<1){close_list();return;}
  auto*panel=list_.panel(list_.root(),list_.width()-w,0,w,rows*64+8,lv::theme::card);if(!panel){close_list();return;}
  for(int i=0;i<rows;++i){
   const auto&e=entries_[i];
   auto*row=list_.row(panel,e.key,4,4+i*64,w-8,60,lv::theme::panel);
   if(!row||!draw_icon(row,e.icon,12,14)||!list_.label(row,e.label,56,16,w-8-56-40,30,lv::theme::font_large,1)){close_list();return;} // LV_LABEL_LONG_DOT
   if(e.state!=RunningState::running&&!glyph::dot(row,w-8-30,23,14,badge_colour(e.state==RunningState::failed?"failed":e.state==RunningState::attention?"attention":"save"))){close_list();return;}
  }
 }
};
}}
