// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_api.hpp"
#include "ui/form_page.hpp"
#include "stock_identification_flow.hpp"
namespace wmp_ui { namespace native {
// Extruder Setup: a FormPage over the stock identification page with BACK and
// START header actions, a message and the active or failed steps.
class StockIdentification {
 static constexpr unsigned step_rows=7;
 FormPage form_;void*page_=nullptr;
 std::string rendered_;bool permitted_=false,setup_=false,can_back_=true;
 bool visible()const{
  return lv::on_active_screen(page_,20);
 }
 static std::string step_id(unsigned i){return "step"+std::to_string(i);}
 void clear(){form_.close();rendered_.clear();}
 bool open(){
  // The setup guide keeps its stock full-screen frame; Maintenance opens in
  // the tab pane. Text widths follow the display width.
  auto area=setup_?surface::full_screen():surface::tab_pane(page_);
  if(setup_)area.parent=page_; // The guide's stock frame, display sized.
  const int w=surface::full_screen().w,pw=area.w;
  FormLayout layout;layout.style=0x463c8d8;layout.background=0xff3c3f41U;
  layout.title_x=12;layout.title_y=10;layout.title_h=30;layout.title_reserve=pw-12-(w-364);
  layout.rule_x=12;layout.rule_y=40;layout.rule_w=w-124;layout.rule_colour=0xff606060U;
  layout.bar_inset=setup_?10:5;layout.bar_y=0;layout.action_w=110;layout.action_h=40;layout.action_gap=10;
  if(!form_.open(area,layout))return false;
  form_.title("Extruder Setup");
  if(!form_.add(FieldRow::note("body","",12,48,w-130,65))){clear();return false;}
  for(unsigned i=0;i<step_rows;++i)if(!form_.add(FieldRow::note(step_id(i),"",20,116+int(i)*29,w-140,28))){clear();return false;}
  return true;
 }
public:
 std::function<void()> back,submit;
 StockIdentification(){
  form_.action=[this](const std::string&id){
   if(id=="start"){if(visible()&&permitted_&&submit)submit();}
   else if(id=="back"&&visible()&&can_back_&&back)back();
  };
  form_.deleted=[this]{rendered_.clear();};
 }
 StockIdentification(const StockIdentification&)=delete;
 StockIdentification&operator=(const StockIdentification&)=delete;
 void created(void*page,bool setup=false){
  clear();page_=nullptr;setup_=setup;
  if(stock_object_valid(page)&&lv::on_event<StockIdentification,&StockIdentification::deleted>(page,33,this))page_=page;
 }
 void update(const Json&data,const std::string&message,bool enabled,bool restart,bool can_back=true,bool cancel=false){
  permitted_=enabled;can_back_=can_back;
  if(!visible())return;
  if(!form_.active()&&!open())return;
  const auto op=data.value("identification",Json::object());const auto rows=op.value("steps",Json::array());
  const bool done=op.value("state","")=="cancelled"||op.value("request_result",Json::object()).value("state","")=="cancelled";
  const std::string signature=message+rows.dump()+(cancel?"cancel":restart?"restart":"start")+(enabled?"yes":"no")+(can_back?"back":"locked")+(data.value("fresh",false)?"fresh":"stale")+(done?"done":"back");
  if(signature==rendered_)return;
  std::vector<ActionBar::Action> actions{ActionBar::Action("start",cancel?"CANCEL":restart?"RESTART":"START",enabled)};
  if(!setup_)actions.emplace_back("back",done?"DONE":"BACK",true,can_back);
  form_.actions(actions);
  form_.set_text("body",message);
  unsigned visible_rows=0;
  for(unsigned i=0;i<step_rows;++i){
   std::string text;std::uint32_t color=lv::theme::text;
   if(rows.is_array()&&i<rows.size()&&op.value("state","")!="complete"){
    const auto&r=rows[i];const auto state=r.value("state","");
    if(state=="active"||state=="failed"){
     text=r.value("label","");
     if(data.value("fresh",false)||state=="failed")color=0xffd24b00U;
    }
   }
   auto*step=form_.control(step_id(i));
   form_.set_text(step_id(i),text);
   lv::hidden(step,text.empty());
   if(!text.empty())stock_function<void(*)(void*,int,int)>(lv_obj_set_pos)(step,20,116+int(visible_rows++)*29);
   lv::colour(step,color);
  }
  rendered_=signature;
 }
private:
 void deleted(void*e){if(lv::event_target(e)==page_){page_=nullptr;rendered_.clear();}}
};
}}
