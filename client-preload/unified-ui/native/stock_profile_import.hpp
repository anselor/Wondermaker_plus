// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui/form_page.hpp"
#include "stock_api.hpp"
#include "../model.hpp"
#include "stock_dialog_backdrop.hpp"
#include <algorithm>
#include <functional>
#include <string>
#include <vector>
#include <stdexcept>
namespace wmp_ui { namespace native {
// USB profile review in stock content; only Save persists the reviewed records.
class StockProfileImport {
 void*root_=nullptr;FormPage form_;
 int width_=0,height_=0;Json data_,result_;std::string signature_,pending_,pending_action_;
public:
 std::function<void()>dismissed;
 std::function<Receipt(const std::string&,const std::string&)>requested;
 StockProfileImport(){
  form_.action=[this](const std::string&id){pressed(id);};
  form_.field=[this](const std::string&id){send("review",id);};
 }
 StockProfileImport(const StockProfileImport&)=delete;StockProfileImport&operator=(const StockProfileImport&)=delete;
 void update(const Json&data){
  data_=data;const auto result=data.value("profile_import",Json::object());
  if(!pending_.empty()){
   const auto receipt=data.value("receipts",Json::object()).value(pending_,Json::object());
   if(receipt.value("state","")=="refused"||receipt.value("state","")=="failed"||receipt.value("state","")=="unknown"){
    result_={{"state","error"},{"message",receipt.value("message","Import failed")}};pending_.clear();
    }else if(result.value("id","")==pending_&&result.value("state","")!="busy"){
    result_=result;pending_.clear();
    if(result_.value("state","")=="saved"&&active()){
     close();if(dismissed)dismissed();return;
    }
   }
  }
  if(active()){auto signature=result_.dump()+pending_+(ready()?"ready":"unavailable");if(signature!=signature_){signature_=signature;render();}}
 }
 bool ready()const{return data_.is_object()&&mode_of(data_).live_standalone()&&data_.value("capabilities",Json::object()).value("profile_import",false);}
 void send(const std::string&action,const std::string&value=""){
  if(!pending_.empty()||!ready()||!requested)return;
  const auto receipt=requested(action,value);
  if(receipt.id.empty())result_={{"state","error"},{"message",receipt.message}};
  else {pending_=receipt.id;pending_action_=action;result_={{"state","busy"}};}
  signature_.clear();if(active())render();
 }

 bool active()const{return stock_object_valid(root_);}
 void close(){auto*root=root_;root_=nullptr;form_.close();if(stock_object_valid(root))stock_function<void(*)(void*)>(lv_obj_del)(root);}
 bool show(void*parent)try{
  close();if(!stock_object_valid(parent))return false;
  root_=stock_function<void*(*)(void*)>(lv_obj_create)(parent);if(!root_)return false;
  if(!lv::on_event<StockProfileImport,&StockProfileImport::deleted>(root_,33,this)){close();return false;}
  const int w=stock_function<int(*)(void*)>(lv_obj_get_content_width)(parent),h=stock_function<int(*)(void*)>(lv_obj_get_content_height)(parent);
  if(w<400||h<280){close();return false;}
  lv::add_style(root_,0x463c8d8);stock_dialog_backdrop(root_);stock_object_place(root_,0,0,w,h);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(root_,lv::theme::panel,0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(root_,255,0);
  width_=w-16;height_=h-16;
  FormLayout layout;layout.style=0x463c8f8;
  layout.title_x=12;layout.title_y=4;layout.title_reserve=248;
  layout.rule_x=12;layout.rule_y=35;
  layout.bar_inset=12;layout.bar_y=0;layout.action_w=112;layout.action_h=32;layout.action_gap=4;
  layout.body=true;layout.body_x=8;layout.body_y=40;layout.body_bottom=8;layout.body_scroll=12;
  if(!form_.open(root_,8,8,width_,height_,layout)){close();return false;}
  form_.title("Import from USB");
  pending_.clear();result_=Json::object();render();send("scan");
  return true;
 }catch(...){close();return false;}
private:
 void label(const std::string&text,int y,int h){if(!form_.add(FieldRow::note("",text,8,y,width_-48,h)))throw std::runtime_error("Import label allocation failed");}
 void render(){
  const auto state=result_.value("state","");const bool busy=!pending_.empty();
  form_.actions({state=="review"?ActionBar::Action("save","SAVE",ready()&&!busy&&!result_.value("profiles",Json::array()).empty()):ActionBar::Action("refresh","REFRESH",ready()&&!busy),
                 ActionBar::Action("back",state=="saved"?"DONE":"BACK")});
  form_.clear_rows();
  int y=4;
  if(!ready()){label("USB profile import requires standalone WM+ support.",y,52);return;}
  if(busy){label(pending_action_=="save"?"Saving profiles...":"Reading USB profiles...",y,28);return;}
  if(state=="files"){
   for(const auto&file:result_.value("files",Json::array())){
    if(!form_.add(FieldRow::option(file.value("id",""),file.value("name",""),"",8,y,width_-48,64)))throw std::runtime_error("Import file choice allocation failed");
    y+=64+StockOptionRow::gap;
   }
   if(y==4)label(result_.value("message","No profile files found"),y,48);
  }else if(state=="review"){
   label(result_.value("name",""),y,44);y+=48;
   for(const auto&profile:result_.value("profiles",Json::array())){
    const auto identity=profile.value("identity",Json::object());
    label(profile.value("name","")+"\n"+identity_display_text(identity,"brand","")+" / "+identity.value("material","")+" / "+std::to_string(int(identity.value("nozzle_temp",0.0)))+" C",y,66);y+=70;
   }
   for(const auto*key:{"warnings","errors"})for(const auto&message:result_.value(key,Json::array())){label(message.get<std::string>(),y,70);y+=74;}
  }else if(state=="saved")label("Saved "+std::to_string(result_.value("count",0))+" profiles",y,40);
  else label(result_.value("message","Choose a USB profile file"),y,80);
 }
 void deleted(void*e){if(stock_function<void*(*)(void*)>(lv_event_get_target)(e)==root_)root_=nullptr;}
 void pressed(const std::string&id){
  if(!active())return;
  if(id=="back"){auto callback=dismissed;close();if(callback)callback();return;}
  if(id=="save")send("save",result_.value("token",""));
  else if(id=="refresh")send("scan");
 }
};
}}
