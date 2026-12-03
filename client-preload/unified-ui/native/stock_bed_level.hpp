// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_header_action.hpp"
#include "../model.hpp"
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>

namespace wmp_ui { namespace native {

// Stock 1.1.13 screw order is front right, front left, rear left, rear right.
// The backend verifies the configured positions before publishing a result.
class StockBedLevel {
 void*root_=nullptr,*action_=nullptr,*close_=nullptr,*message_=nullptr,*entry_=nullptr;
 std::array<void*,4> corners_{};
 std::string action_name_;
 Json rendered_;
 static void text(void*node,const std::string&value){
  stock_function<void(*)(void*,const char*)>(lv_label_set_text)(node,value.c_str());
 }
 static void visible(void*node,bool show){
  stock_function<void(*)(void*,unsigned)>(show?lv_obj_clear_flag:lv_obj_add_flag)(node,1);
 }
 static void*label(void*parent,const std::string&value,int x,int y,int width,int height){
  auto*node=stock_function<void*(*)(void*)>(lv_label_create)(parent);if(!node)return nullptr;
  stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(
    node,reinterpret_cast<const void*>(MyriadPro_Regular_22),0);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(node,lv::theme::text,0);
  stock_function<void(*)(void*,int)>(lv_label_set_long_mode)(node,0);
  text(node,value);stock_object_place(node,x,y,width,height);
  return node;
 }
 void deleted(void*event){
  auto*self=this;
  if(!self)return;
  auto*target=stock_function<void*(*)(void*)>(lv_event_get_target)(event);
  if(target==self->entry_)self->entry_=nullptr;
  if(target==self->root_){self->root_=self->action_=self->close_=self->message_=nullptr;self->corners_={};self->rendered_=Json();}
 }
 bool watch_delete(void*node){return stock_object_valid(node)&&
  lv::on_event<StockBedLevel,&StockBedLevel::deleted>(node,33,this);}
 void pressed(void*event){
  auto*self=this;
  if(!self||stock_function<int(*)(void*)>(lv_event_get_code)(event)!=7)return;
  auto*target=stock_function<void*(*)(void*)>(lv_event_get_target)(event);
  if(target!=self->entry_&&(!self->open()||(target!=self->action_&&target!=self->close_)))return;
  if(!lv::shown_chain(target))return;
  if(stock_function<bool(*)(void*,unsigned)>(lv_obj_has_state)(target,128))return;
  if(self->dispatch)self->dispatch(target==self->entry_?"OPEN":target==self->close_?"CLOSE":self->action_name_);
 }
 bool hook(void*node){return stock_object_valid(node)&&
  lv::on_event<StockBedLevel,&StockBedLevel::pressed>(node,7,this);}
public:
 std::function<void(const std::string&)>dispatch;
 bool open()const{return stock_object_valid(root_);}
 void dismiss(){
  auto*root=root_;root_=action_=close_=message_=nullptr;corners_={};action_name_.clear();rendered_=Json();
  if(stock_object_valid(root))stock_function<void(*)(void*)>(lv_obj_del)(root);
 }
 bool install_entry(void*screen){
  if(!stock_object_valid(screen))return false;
  if(stock_object_valid(entry_))return true;
  const auto children=stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt);
  const auto child=stock_function<void*(*)(void*,int)>(lv_obj_get_child);
  const auto parent=stock_function<void*(*)(void*)>(lv_obj_get_parent);
  const auto handler=stock_function<void*(*)(void*,void(*)(void*))>(lv_obj_get_event_user_data);
  std::vector<void*> nodes{screen};
  for(std::size_t i=0;i<nodes.size();++i){
   auto*node=nodes[i];if(!stock_object_valid(node))continue;
   if(handler(node,reinterpret_cast<void(*)(void*)>(maintenance_event))==reinterpret_cast<void*>(1)){
    auto*container=parent(node);
    if(!stock_object_valid(container))return false;
    const int width=stock_function<int(*)(void*)>(lv_obj_get_content_width)(container);
    if(width<580)return false;
    entry_=stock_header_action(container,"BED LEVEL",width-392,0,138);
    if(hook(entry_)&&watch_delete(entry_))return true;
    if(stock_object_valid(entry_))stock_function<void(*)(void*)>(lv_obj_del)(entry_);
    entry_=nullptr;return false;
   }
   const auto count=children(node);
   if(nodes.size()+count>512)return false;
   for(unsigned j=0;j<count;++j)nodes.push_back(child(node,int(j)));
  }
  return false;
 }
 bool create(void*parent){
  dismiss();if(!stock_object_valid(parent))return false;
  const int w=stock_function<int(*)(void*)>(lv_obj_get_content_width)(parent);
  const int h=stock_function<int(*)(void*)>(lv_obj_get_content_height)(parent);
  if(w<580||h<330)return false;
  root_=stock_function<void*(*)(void*)>(lv_obj_create)(parent);if(!root_)return false;
  if(!watch_delete(root_)){dismiss();return false;}
  stock_dialog_backdrop(root_);stock_object_place(root_,0,0,w,h);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(root_,lv::theme::card,0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(root_,255,0);
  label(root_,"Assisted bed leveling",16,8,w-300,34);
  action_=stock_header_action(root_,"MEASURE",w-148,0,140);
  close_=stock_header_action(root_,"CLOSE",w-266,0,110);
  message_=label(root_,"",16,49,w-32,62);
  auto*plate=stock_function<void*(*)(void*)>(lv_obj_create)(root_);
  if(!stock_object_valid(plate)){dismiss();return false;}
  stock_dialog_backdrop(plate);stock_object_place(plate,16,118,w-32,h-163);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(plate,0xff27282bU,0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(plate,255,0);
  const int column=(w-32)/2,row=(h-163)/2;
  const int xs[]={column+12,12,12,column+12},ys[]={row+6,row+6,6,6};
  for(unsigned i=0;i<corners_.size();++i)corners_[i]=label(plate,"",xs[i],ys[i],column-20,row-8);
  label(root_,"Front of printer",16,h-34,w-32,28);
  if(!message_||!hook(action_)||!hook(close_)){dismiss();return false;}
  for(auto*node:corners_)if(!node){dismiss();return false;}
  return true;
 }
 void update(const Json&view){
  if(!open()||rendered_==view)return;
  rendered_=view;
  const auto state=view.value("state","");
  const bool moving=state=="preparing"||state=="measuring"||state=="stopping";
  const bool fresh=view.value("fresh",false);
  action_name_=moving?"STOP":"MEASURE";
  stock_header_action_caption(action_,action_name_,moving?state!="stopping":fresh);
  visible(close_,!moving);
  auto message=view.value("message","");
  if(message.empty()){
   if(state=="complete")message="Turn the indicated screws, then measure again. 00:15 is a quarter turn.";
   else if(state=="measuring")message="Measuring screw "+std::to_string(view.value("point",0))+" of 4";
   else if(state=="preparing")message="Preparing the printer";
   else if(state=="stopping")message="Stopping after the current probe move";
   else message="Clear the build plate and clean the nozzle before measuring.";
  }
  const auto failed_corner=view.value("corner",Json());
  if(state=="failed"&&failed_corner.is_string())message+="\nLast measured screw: "+failed_corner.get<std::string>();
  text(message_,message);
  const bool complete=state=="complete";
  const auto rows=view.value(complete?"rows":"unstable",Json::array());
  const char*corners[]={"Front right","Front left","Rear left","Rear right"};
  for(std::size_t i=0;i<corners_.size();++i){
   std::string value=corners[i];
   if(fresh&&rows.is_array()&&((complete&&rows.size()==4)||state=="failed")){
    for(const auto&result:rows){
     if(!result.is_object()||result.value("corner",-1)!=int(i))continue;
     value+="\n";
     if(!complete)value+="Inconsistent readings";
     else if(result.value("reference",false))value+="Reference";
     else if(result.value("turns","")=="00:00")value+="No adjustment";
     else{
      value+=result.value("direction","")=="CW"?"Clockwise ":"Counter-clockwise ";
      value+=result.value("turns","");
     }
     const auto spread=result.find("repeatability");
     if(spread!=result.end()&&spread->is_number()){
      const double mm=spread->get<double>();
      if(std::isfinite(mm)&&mm>=0){
       char caption[48];
       std::snprintf(caption,sizeof(caption),"\nProbe spread %.3f mm",mm);
       value+=caption;
      }
     }
     break;
    }
   }
   text(corners_[i],value);
  }
 }
};
}}
