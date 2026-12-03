// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdlib>
#include "stock_api.hpp"
#include "button_caption.hpp"
#include "stock_header_action.hpp"
#include "stock_dialog_backdrop.hpp"
#include "ui/page_shell.hpp"
#include "../model.hpp"
#ifndef WMP_UI_BUILD_ID
#define WMP_UI_BUILD_ID "development"
#endif
namespace wmp_ui { namespace native {
// Read-only addition to stock About. No backend submission or machine commands.
class StockDiagnostics {
 void*content_=nullptr,*entry_=nullptr,*text_=nullptr;PageShell shell_;
 struct Covered{void*node;bool hidden;};std::vector<Covered>covered_;
 void restore(){
  for(const auto&o:covered_){
   if(stock_object_valid(o.node)&&stock_function<void*(*)(void*)>(lv_obj_get_parent)(o.node)==content_)
    stock_function<void(*)(void*,unsigned)>(o.hidden?lv_obj_add_flag:lv_obj_clear_flag)(o.node,1);
  }
  covered_.clear();
 }

 Json data_=Json::object();std::string rendered_;
 bool visible()const{
  return lv::on_active_screen(content_,20);
 }
public:
 static std::string release_identity(){
  const auto*value=std::getenv("WMP_RELEASE_IDENTITY");
  return value&&*value?std::string(value):std::string("UI ")+WMP_UI_BUILD_ID;
 }
 static std::string release_caption(){
  const auto value=release_identity();
  return value.size()>21?value.substr(0,9)+"..."+value.substr(value.size()-9):value; // Fits the stock value column.
 }
 static std::string describe(const Json&d){
  const auto mode=mode_of(d);
  const std::string system=!d.value("fresh",false)?"Unknown":mode.openace()?"openACE":mode.standalone()?"WM+ (no ACE)":"Unknown";
  return "Version: "+release_identity()+"\nPrinter firmware: 1.1.13\nFilament system: "+system+
   "\n\nFor support, export the Klipper and Moonraker logs from the web interface.";
 }
 void attach(void*content){
  if(!stock_object_valid(content)||content==content_)return;
  close();content_=content;entry_=nullptr;
  if(!lv::on_event<StockDiagnostics,&StockDiagnostics::deleted>(content_,33,this)){content_=nullptr;return;}
  void*list=nullptr;
  const auto count=stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt)(content_);
  for(unsigned i=0;i<count;++i){
   auto*candidate=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(content_,int(i));
   if(stock_function<int(*)(void*)>(lv_obj_get_width)(candidate)<640||stock_function<int(*)(void*)>(lv_obj_get_height)(candidate)<250)continue;
   const auto children=stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt)(candidate);unsigned rows=0;
   for(unsigned n=0;n<children;++n){auto*row=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(candidate,int(n));
    if(stock_function<int(*)(void*)>(lv_obj_get_height)(row)==56&&stock_function<int(*)(void*)>(lv_obj_get_width)(row)>=640)++rows;
   }
   if(rows==6){if(list)return;list=candidate;}
  }
  if(!list)return; // The frozen constructor has one six-row scroll list.
  const int width=stock_function<int(*)(void*)>(lv_obj_get_content_width)(list);
  entry_=stock_function<void*(*)(void*)>(lv_obj_create)(list);if(!entry_)return;
  stock_dialog_backdrop(entry_);lv::place_aligned(entry_,0,0,width,56);
  // Put WonderMaker+ first in both the stock list order and its layout.
  const auto rows=stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt)(list);
  unsigned index=0;
  for(unsigned i=0;i<rows;++i){auto*row=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(list,int(i));
   if(row==entry_||stock_function<int(*)(void*)>(lv_obj_get_height)(row)!=56||stock_function<int(*)(void*)>(lv_obj_get_width)(row)<640)continue;
   stock_function<void(*)(void*,int,int)>(lv_obj_set_pos)(row,0,int(++index)*57);
  }
  stock_function<void(*)(void*,int)>(lv_obj_move_to_index)(entry_,0);
  auto*label=stock_function<void*(*)(void*)>(lv_label_create)(entry_);lv::caption_text(label,"WonderMaker+");lv::place_aligned(label,35,12,250,32);
  // Taps on the captions open the dialog like the rest of the row.
  stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag)(label,2);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(label,0xffffffffU,0);
  stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(label,reinterpret_cast<void*>(MyriadPro_Regular_22),0);
  auto*value=stock_function<void*(*)(void*)>(lv_label_create)(entry_);lv::caption_text(value,release_caption());lv::place_aligned(value,424,12,width-474,32);
  stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag)(value,2);
  // Drill-down chevron like the stock Settings list rows; the static points
  // outlive LVGL's retained point pointer.
  auto*chevron=stock_function<void*(*)(void*)>(lv_line_create)(entry_);
  struct Point{std::int16_t x,y;};
  static const Point right[]={{0,0},{10,11},{0,22}};
  stock_function<void(*)(void*,const Point*,std::uint16_t)>(lv_line_set_points)(chevron,right,3);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_line_width)(chevron,2,0);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_line_color)(chevron,0xffffffffU,0);
  stock_function<void(*)(void*,int,int)>(lv_obj_set_pos)(chevron,width-44,17);
  stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag)(chevron,2);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(value,0xffffffffU,0);
  stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(value,reinterpret_cast<void*>(MyriadPro_Regular_22),0);
  auto*line=stock_function<void*(*)(void*)>(lv_obj_create)(entry_);stock_dialog_backdrop(line);lv::place_aligned(line,25,0,width-50,1);
  stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag)(line,2);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(line,0xff707070U,0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(line,127,0);
  lv::on_event<StockDiagnostics,&StockDiagnostics::pressed>(entry_,7,this);
 }
 void created(void*page){
  if(!stock_object_valid(page))return;
  // Stock construction sets sizes through styles; LVGL has not necessarily
  // resolved those sizes when the constructor hook returns.
  stock_function<void(*)(void*)>(lv_obj_update_layout)(page);
  void*content=nullptr;
  const int page_width=stock_function<int(*)(void*)>(lv_obj_get_width)(page);
  const auto count=stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt)(page);
  for(unsigned i=0;i<count;++i){auto*p=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(page,int(i));
   const int width=stock_function<int(*)(void*)>(lv_obj_get_width)(p);
   // Stock About also has a full-page sidebar wrapper. Only its inset content
   // panel is eligible; accepting both makes the constructor ambiguous.
   if(width>=640&&width<page_width&&stock_function<int(*)(void*)>(lv_obj_get_height)(p)>=300){if(content)return;content=p;}}
  if(content)attach(content);
 }
 void update(const Json&data){
  // The About page needs this compact summary, not copies of every procedure,
  // mapping and receipt on every refresh while the page is hidden.
  data_=Json::object();
  for(const auto*key:{"fresh","owner","status_age_ms","capabilities","print_start_protocol","openace_print_start_protocol"})
   if(data.contains(key))data_[key]=data.at(key);
  if(!visible()){close();return;}if(!stock_object_valid(text_))return;
  const auto value=describe(data_);if(value!=rendered_){rendered_=value;lv::caption_text(text_,value);}}
 void close(){restore();shell_.close();text_=nullptr;rendered_.clear();}
 bool open(){
  if(!visible())return false;
  if(shell_.active())return true;
  close();
  const int w=stock_function<int(*)(void*)>(lv_obj_get_content_width)(content_),h=stock_function<int(*)(void*)>(lv_obj_get_content_height)(content_);
  PageShell::Layout layout;
  layout.inset=16;layout.title_y=12;layout.title_height=40;layout.rule_y=60;
  layout.bar_right=16;layout.bar_y=8;layout.bar_width=132;layout.bar_caption_height=40;layout.opaque=false;
  if(!shell_.open(content_,0,0,w,h,layout)){close();return false;}
  shell_.title("About WonderMaker+");
  shell_.pressed=[this](const std::string&id){if(id=="close"&&visible())close();};
  shell_.actions({{"close","CLOSE"}});if(!shell_.action("close")){close();return false;}
  text_=stock_function<void*(*)(void*)>(lv_label_create)(shell_.body());
  stock_function<void(*)(void*,int,int)>(lv_obj_set_pos)(text_,8,8);
  stock_function<void(*)(void*,int)>(lv_obj_set_width)(text_,w-60); // Keep label's content-driven height for scrolling.
  stock_function<void(*)(void*,int)>(lv_label_set_long_mode)(text_,0);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(text_,0xffffffffU,0);
  stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(text_,reinterpret_cast<void*>(MyriadPro_Regular_22),0);
  const auto count=stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt)(content_);
  for(unsigned i=0;i<count;++i){auto*child=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(content_,int(i));if(child==shell_.root())continue;
   covered_.push_back({child,stock_function<bool(*)(void*,unsigned)>(lv_obj_has_flag)(child,1)});stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(child,1);
  }
  update(data_);return true;
 }
private:
 void pressed(void*e){if(visible()&&lv::event_target(e)==entry_)open();}
 void deleted(void*e){if(lv::event_target(e)==content_){content_=entry_=text_=nullptr;covered_.clear();rendered_.clear();}}
};
}}
