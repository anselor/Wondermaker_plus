// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// PageShell (phase 6 stage 3): the frame of a full page or panel.
//
//   +--------------------------------------------------+
//   | Title                          [ACTION] [CLOSE] |  title_y, bar_y
//   |--------------------------------------------------|  rule_y (1 px)
//   | body (scrollable unless the layout says not)     |
//   +--------------------------------------------------+
//
// The root is a child of a stock parent (or the active screen) and blocks
// taps to what lies behind it. Geometry comes from one inset:
//   title  (inset, title_y, w-2*inset-bar_width-bar_right, title_height)
//   rule   (inset, rule_y, w-2*inset, 1)
//   body   (inset-4, rule_y+8) to 4 px inside the bottom-right inset
// Deleting the parent clears every pointer; close() deletes the root.
#include "action_bar.hpp"
#include "surface.hpp"
#include "../stock_dialog_backdrop.hpp"
#include <functional>
#include <string>
#include <vector>
namespace wmp_ui { namespace native {

struct PageLayout {
 int inset=12,title_y=8,title_height=32,rule_y=48;
 int bar_right=8,bar_y=0;
 int bar_width=ActionBar::default_width,bar_height=ActionBar::default_height,bar_caption_height=ActionBar::default_height;
 bool opaque=true;   // card background; otherwise transparent over the parent
 bool title=true,rule=true,body=true;
 bool scroll=true;   // body scrolls vertically
};

class PageShell {
public:
 using Layout=PageLayout;
 // Action id of a pressed, enabled header action while the shell is on screen.
 std::function<void(const std::string&)> pressed;

 bool active()const{return lv::valid(root_);}
 void*root()const{return root_;}
 void*body()const{return body_;}
 void*title_label()const{return title_;}
 int width()const{return width_;}
 int height()const{return height_;}

 // parent null: the active screen. Returns false and leaves nothing behind
 // when an object or the delete binding cannot be created.
 bool open(void*parent,int x,int y,int w,int h,const Layout&layout=Layout()){
  close();
  if(!parent)parent=lv::active_screen();
  if(!lv::valid(parent))return false;
  root_=lv::fn<void*(*)(void*)>(lv_obj_create)(parent);if(!root_)return false;
  stock_dialog_backdrop(root_);lv::place(root_,x,y,w,h);
  if(layout.opaque)lv::background(root_,lv::theme::card);
  if(!lv::on_event<PageShell,&PageShell::deleted>(root_,lv::event_delete,this)){close();return false;}
  width_=w;height_=h;
  const int edge=layout.inset-4;
  if(layout.title){
   title_=lv::fn<void*(*)(void*)>(lv_label_create)(root_);if(!title_){close();return false;}
   lv::place(title_,layout.inset,layout.title_y,w-2*layout.inset-layout.bar_width-layout.bar_right,layout.title_height);
   lv::style_label(title_,lv::theme::font_title);
  }
  if(layout.rule){
   auto*rule=lv::fn<void*(*)(void*)>(lv_obj_create)(root_);if(!rule){close();return false;}
   stock_dialog_backdrop(rule);lv::place(rule,layout.inset,layout.rule_y,w-2*layout.inset,1);lv::background(rule,lv::theme::rule);
  }
  if(layout.body){
   body_=lv::fn<void*(*)(void*)>(lv_obj_create)(root_);if(!body_){close();return false;}
   stock_dialog_backdrop(body_);lv::place(body_,edge,layout.rule_y+8,w-2*edge,h-layout.rule_y-8-edge);
   if(layout.scroll){
    lv::fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(body_,16);       // SCROLLABLE
    lv::fn<void(*)(void*,int)>(lv_obj_set_scroll_dir)(body_,12);      // LV_DIR_VER
   }
  }
  bar_.attach(root_,w-layout.bar_right,layout.bar_y,layout.bar_width,layout.bar_height,layout.bar_caption_height);
  bar_.pressed=[this](const std::string&id){if(lv::on_screen(root_)&&pressed)pressed(id);};
  return true;
 }
 // On a surface (surface::tab_pane or surface::full_screen).
 bool open(const surface::Area&area,const Layout&layout=Layout()){
  if(!area.valid()){close();return false;}
  return open(area.parent,area.x,area.y,area.w,area.h,layout);
 }
 void close(){auto*p=root_;bar_.forget();forget();if(lv::valid(p))lv::fn<void(*)(void*)>(lv_obj_del)(p);}
 // Writes the title only when it changed.
 void title(const std::string&text){
  if(!lv::valid(title_)||text==title_text_)return;
  title_text_=text;lv::text(title_,text);
 }
 // The first action is rightmost; see ActionBar.
 void actions(const std::vector<ActionBar::Action>&list){if(active())bar_.set(list);}
 void*action(const std::string&id)const{return bar_.button(id);}
private:
 void*root_=nullptr,*title_=nullptr,*body_=nullptr;int width_=0,height_=0;
 std::string title_text_;ActionBar bar_;
 void forget(){root_=title_=body_=nullptr;width_=height_=0;title_text_.clear();}
 void deleted(void*event){if(lv::event_target(event)==root_){bar_.forget();forget();}}
};
}}
