// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui/stock_header_action.hpp"
#include "ui/figure.hpp"
#include "ui/form_page.hpp"
#include "ui/surface.hpp"
#include "../model.hpp"
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>

namespace wmp_ui { namespace native {

// Stock 1.1.13 screw order is front right, front left, rear left, rear right.
// The backend verifies the configured positions before publishing a result.
class StockBedLevel {
 // Header actions: MEASURE (or STOP) at the right, CLOSE to its left, at
 // the ActionBar default height.
 static constexpr int kActionW=140,kCloseW=110,kActionH=ActionBar::default_height;
 FormPage form_;Figure plate_;
 void*entry_=nullptr,*message_=nullptr;
 std::array<void*,4> corners_{};
 std::string action_name_;
 Json rendered_;
 void forget(){message_=nullptr;corners_={};action_name_.clear();rendered_=Json();plate_.forget();}
 void deleted(void*event){
  auto*self=this;
  if(self&&lv::event_target(event)==self->entry_)self->entry_=nullptr;
 }
 bool watch_delete(void*node){return stock_object_valid(node)&&
  lv::on_event<StockBedLevel,&StockBedLevel::deleted>(node,lv::event_delete,this);}
 // The BED LEVEL entry in the stock Maintenance header.
 void pressed(void*event){
  auto*self=this;
  if(!self||lv::event_code(event)!=lv::event_clicked)return;
  auto*target=lv::event_target(event);
  if(target!=self->entry_||!lv::shown_chain(target))return;
  if(lv::fn<bool(*)(void*,unsigned)>(lv_obj_has_state)(target,lv::state_disabled))return;
  if(self->dispatch)self->dispatch("OPEN");
 }
 bool hook(void*node){return stock_object_valid(node)&&
  lv::on_event<StockBedLevel,&StockBedLevel::pressed>(node,lv::event_clicked,this);}
 void actions(const std::string&caption,bool enabled,bool close){
  form_.actions({ActionBar::Action("action",caption,enabled),ActionBar::Action("close","CLOSE",true,close,kCloseW)});
 }
public:
 std::function<void(const std::string&)>dispatch;
 StockBedLevel(){
  form_.action=[this](const std::string&id){if(dispatch)dispatch(id=="close"?"CLOSE":action_name_);};
  form_.deleted=[this]{forget();};
 }
 StockBedLevel(const StockBedLevel&)=delete;
 StockBedLevel&operator=(const StockBedLevel&)=delete;
 bool open()const{return form_.active();}
 void dismiss(){form_.close();forget();}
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
 // Over the parent's content area.
 bool create(void*parent){
  surface::Area area;area.parent=parent;
  if(stock_object_valid(parent)){
   area.w=stock_function<int(*)(void*)>(lv_obj_get_content_width)(parent);area.h=stock_function<int(*)(void*)>(lv_obj_get_content_height)(parent);
  }
  return create(area);
 }
 // On a surface (normally the tab pane): the title and header actions, the
 // message, the build plate with one caption per screw, and "Front of
 // printer" below the plate.
 bool create(const surface::Area&area){
  dismiss();if(!stock_object_valid(area.parent))return false;
  const int w=area.w,h=area.h;
  if(w<580||h<330)return false;
  FormLayout layout;
  layout.background=lv::theme::card;
  layout.title_x=16;layout.title_y=8;layout.title_reserve=284;layout.title_h=34;
  layout.rule=false;
  layout.bar_inset=8;layout.bar_y=0;layout.action_w=kActionW;layout.action_h=kActionH;layout.action_gap=ActionBar::gap;
  layout.top_layers=true; // The runtime opens it on the system layer.
  if(!form_.open(area,layout))return false;
  form_.title("Assisted bed leveling");
  actions("MEASURE",true,true);
  message_=form_.add(FieldRow::note("message","",16,kActionH+8,w-32,2*MyriadPro_Regular_22_line_height,lv::theme::font_large));
  const int plate_w=w-32,plate_h=h-163,column=plate_w/2,row=plate_h/2;
  if(!message_||!form_.action_button("action")||!form_.action_button("close")||!plate_.open(form_.root(),16,118,plate_w,plate_h)
     ||!plate_.rect(0,0,plate_w,plate_h,0xff27282bU)){dismiss();return false;}
  const int xs[]={column+12,12,12,column+12},ys[]={row+6,row+6,6,6};
  for(unsigned i=0;i<corners_.size();++i)corners_[i]=plate_.caption(xs[i],ys[i],column-20,row-8,"",lv::theme::font_large);
  if(!form_.add(FieldRow::note("front","Front of printer",16,h-34,w-32,28,lv::theme::font_large))){dismiss();return false;}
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
  actions(action_name_,moving?state!="stopping":fresh,!moving);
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
  lv::text(message_,message);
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
   lv::text(corners_[i],value);
  }
 }
};
}}
