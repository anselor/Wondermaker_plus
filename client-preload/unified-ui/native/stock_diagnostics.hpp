// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdlib>
#include "stock_api.hpp"
#include "ui/page_shell.hpp"
#include "ui/settings_row.hpp"
#include "ui/option_row.hpp"
#include <functional>
#include "ui/text_block.hpp"
#include "../model.hpp"
#ifndef WMP_UI_BUILD_ID
#define WMP_UI_BUILD_ID "development"
#endif
namespace wmp_ui { namespace native {
// Addition to stock About: release information and the two alert settings
// (render_settings). The settings' commands are the only commands sent.
class StockDiagnostics {
 void*content_=nullptr,*entry_=nullptr,*text_=nullptr;PageShell shell_;
 static constexpr int text_y=8;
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
 // Sends one setting's G-code; false when it could not be queued.
 std::function<bool(const std::string&)> send;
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
  std::string settings;
  const auto notice=d.value("openace_config_notice",Json());
  if(mode.openace()&&notice.is_object()&&!notice.value("message","").empty()){
   settings="\nopenACE settings: "+notice.value("message","");
   if(!notice.value("detail","").empty())settings+="\n"+notice.value("detail","");
  }
  return "Version: "+release_identity()+"\nPrinter firmware: 1.1.13\nFilament system: "+system+settings+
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
  entry_=SettingsRow::create(list,"WonderMaker+",release_caption(),width).row;if(!entry_)return;
  // Put WonderMaker+ first in both the stock list order and its layout.
  const auto rows=stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt)(list);
  unsigned index=0;
  for(unsigned i=0;i<rows;++i){auto*row=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(list,int(i));
   if(row==entry_||stock_function<int(*)(void*)>(lv_obj_get_height)(row)!=56||stock_function<int(*)(void*)>(lv_obj_get_width)(row)<640)continue;
   stock_function<void(*)(void*,int,int)>(lv_obj_set_pos)(row,0,int(++index)*57);
  }
  stock_function<void(*)(void*,int)>(lv_obj_move_to_index)(entry_,0);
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
  for(const auto*key:{"fresh","owner","status_age_ms","capabilities","print_start_protocol","openace_print_start_protocol","openace_config_notice","attention","case_light_attention"})
   if(data.contains(key))data_[key]=data.at(key);
  if(!visible()){close();return;}if(!stock_object_valid(text_))return;
  const auto value=describe(data_);if(value!=rendered_){rendered_=value;lv::caption_text(text_,value);}
  render_settings();}
 void close(){restore();shell_.close();text_=nullptr;for(auto&setting:settings_){setting.row=StockOptionRow();setting.wanted=-1;}rendered_.clear();}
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
  text_=TextBlock::create(shell_.body(),8,text_y,w-60,MyriadPro_Regular_22,0xffffffffU);if(!text_){close();return false;}
  const auto count=stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt)(content_);
  for(unsigned i=0;i<count;++i){auto*child=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(content_,int(i));if(child==shell_.root())continue;
   covered_.push_back({child,stock_function<bool(*)(void*,unsigned)>(lv_obj_has_flag)(child,1)});stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(child,1);
  }
  update(data_);return true;
 }
private:
 void pressed(void*e){if(visible()&&lv::event_target(e)==entry_)open();}
 // The alert settings, below the text, case light first. A row shows while
 // Klipper publishes its value; a tap shows the new value until status
 // reports it and sends the setting's command.
 struct Setting{const char*title,*command;StockOptionRow row;int wanted;};
 Setting settings_[2]={{"Flash the case light to get attention","SET_CASE_LIGHT_ATTENTION ENABLE=",StockOptionRow(),-1},
                       {"Shake the head to get attention","SET_ATTENTION_SHAKE ENABLE=",StockOptionRow(),-1}};
 // The saved value: 0 or 1, -1 while not published.
 int published(unsigned i)const{
  if(i==0){const auto v=data_.value("case_light_attention",Json());return v.is_boolean()?int(v.get<bool>()):-1;}
  const auto attention=data_.value("attention",Json::object());
  return attention.is_object()&&attention.value("known",false)?int(attention.value("shake",false)):-1;
 }
 void render_settings(){
  auto*body=shell_.body();
  const bool ready=stock_object_valid(body)&&stock_object_valid(text_);
  int y=0;
  if(ready){
   stock_function<void(*)(void*)>(lv_obj_update_layout)(body);
   y=text_y+stock_function<int(*)(void*)>(lv_obj_get_height)(text_)+16;
  }
  for(unsigned i=0;i<2;++i){
   auto&s=settings_[i];const int saved=published(i);
   if(s.wanted>=0&&saved==s.wanted)s.wanted=-1;
   if(saved<0||!ready){if(s.row.object)s.row.close();s.wanted=-1;continue;}
   const int width=stock_function<int(*)(void*)>(lv_obj_get_content_width)(body)-60;
   if(!stock_object_valid(s.row.object)){
    s.row=StockOptionRow::create(body,s.title,"",8,y,width,StockOptionRow::min_height);
    if(!s.row.object)continue;
    lv::on_event<StockDiagnostics,&StockDiagnostics::setting_pressed>(s.row.object,7,this);
   }
   s.row.layout(8,y,width,StockOptionRow::min_height,false);
   s.row.select(s.wanted>=0?s.wanted==1:saved==1);
   y+=StockOptionRow::min_height+StockOptionRow::gap;
  }
 }
 void setting_pressed(void*e){
  if(!visible()||!send)return;
  auto*target=lv::event_target(e);
  for(unsigned i=0;i<2;++i){
   auto&s=settings_[i];if(target!=s.row.object)continue;
   const int saved=published(i);if(saved<0)return;
   const bool shown=s.wanted>=0?s.wanted==1:saved==1;
   if(send(std::string(s.command)+(shown?"0":"1"))){s.wanted=shown?0:1;render_settings();}
   return;
  }
 }
 void deleted(void*e){if(lv::event_target(e)==content_){content_=entry_=text_=nullptr;covered_.clear();rendered_.clear();}}
};
}}
