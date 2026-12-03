// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "wmp_openace_labels.hpp"
#include "button_caption.hpp"
#include "stock_progress_panel.hpp"
#include "filament_progress_view.hpp"
#include "stock_header_action.hpp"
#include "stock_api.hpp"
#include "stock_dialog_backdrop.hpp"
#include "confirm_dialog.hpp"
#include "filament_procedure_review.hpp"
#include "ui/slot_card.hpp"
#include "../filament_service_client.hpp"
#include <list>
namespace wmp_ui { namespace native {
// Review and progress inside stock content; no new navigation shell.
class StockFilamentProcedure {
 struct Binding{StockFilamentProcedure*owner;void*object;void*root;std::string action;};
 StockProgressPanel progress_;
 std::vector<void*>steps_,source_buttons_;SlotList sources_;int description_y_=8;
 void*body_=nullptr,*title_=nullptr,*rule_=nullptr;bool compact_=false;
 // The preflight confirmation; the workspace below it stays hidden until Load.
 ConfirmDialog confirm_;
 std::list<Binding>bindings_;void*root_=nullptr,*description_=nullptr,*begin_=nullptr,*close_=nullptr;
 FilamentProcedureReview review_;Json latest_,result_;bool submitted_=false;std::string request_id_;
 Json review_context_;Json rendered_local_;bool rendered_=false,stop_pressed_=false;Json stop_pressed_data_;std::string open_failure_;
 bool open_failed(const std::string&reason){open_failure_=reason;close();return false;}
 bool coordinated_=false,start_after_review_=false;void*service_stop_=nullptr;
public:
 FilamentServiceClient*service=nullptr;std::function<void()>wake_service;
 std::function<Receipt(FilamentProcedureReview&)>submit;
 std::function<bool(const std::string&)>cancel,stop_now;
 void begin(){
  if(coordinated_){
   // Save and load requests execution before the asynchronous review returns.
   // Retain that intent only while this dialog and its review remain current.
   start_after_review_=service->state().value("phase","")=="reviewing";
   if(!start_after_review_&&service->start()&&wake_service)wake_service();
   update(latest_);return;
  }
  if(submitted_||!submit)return;
  if(!review_.ready(latest_)){update(latest_);return;}
  submitted_=true;
  try{const auto result=submit(review_);request_id_=result.id;result_={{"state",result.state},{"message",result.message}};}
  catch(...){result_={{"state","unknown"},{"message","Load or unload may not have started."}};}
  update(latest_);
 }
 const std::string&open_failure()const{return open_failure_;}
 bool active()const{return stock_object_valid(root_);}
 bool visible()const{return stock_object_visible(root_);}
 bool has_result()const{return submitted_&&result_.is_object();}
 // Submitted and ended (its result is on screen).
 bool finished()const{return has_result()&&result_.value("state","")!="pending";}
 const std::string&request()const{return request_id_;}
 // The receipt whose result this dialog shows on screen, or empty.
 std::string shown_result()const{
  if(!visible())return {};
  if(coordinated_&&service)return service->state().value("record",Json::object()).value("id","");
  return finished()?request_id_:std::string();
 }
 // This dialog is following that openACE operation: its own request still
 // running, or a filament-service procedure running on that head. A finished
 // result left open on the same head does not follow a new operation.
 bool tracks(const std::string&id,const std::string&head)const{
  if(!active()||id.empty())return false;
  if(submitted_&&id==request_id_&&result_.value("state","")=="pending")return true;
  return coordinated_&&service&&head==review_.physical_head()&&running_service_phase(service->state().value("phase",""));
 }
 bool has_tool_result()const{return has_result()&&tool_recovery();}
 bool has_service_result(const std::string&head)const{
  if(!service)return false;
  const auto view=service->state();
  return view.value("head","")==head&&view.value("phase","")!="complete"&&view.value("record",Json()).is_object();
 }
 bool reopen_service(void*parent,const Json&data,const std::string&head){
  if(!has_service_result(head))return false;
  return open(parent,data,head,service->state().value("action",""),true,"",true);
 }
 void close(){start_after_review_=false;service_stop_=nullptr;progress_.close();confirm_.close();rendered_=false;steps_.clear();source_buttons_.clear();sources_.clear();body_=title_=rule_=nullptr;compact_=false;auto*p=root_;root_=description_=begin_=close_=nullptr;if(stock_object_valid(p))stock_function<void(*)(void*)>(lv_obj_del)(p);}
 static bool interrupted(const Json&data,bool tool=false){
  const auto op=data.value(tool?"toolhead_operation":"filament_operation",Json::object());const auto head=op.value("head","");
  return data.value("fresh",false)&&recovery_owner(data,tool)&&data.value(tool?"toolhead_recovery_protocol":"filament_recovery_protocol",0)==1&&
   op.value("state","")=="unknown"&&!op.value("id","").empty()&&!operation_session(data).empty()&&op.value("session","")==operation_session(data)&&
   head.size()==2&&head[0]=='h'&&head[1]>='0'&&head[1]<='3'&&(tool?(op.value("action","")=="take"||op.value("action","")=="dock"):(op.value("action","")=="load"||op.value("action","")=="unload"));
 }
 bool open_interrupted(void*parent,const Json&data,bool tool=false){
  if(!interrupted(data,tool))return false;
  const auto op=data.at(tool?"toolhead_operation":"filament_operation");
  if(!open(parent,data,op.at("head"),op.at("action"),true))return false;
  request_id_=op.at("id");submitted_=true;result_={{"state","unknown"},{"message",op.value("message","Filament operation interrupted.")}};update(data);return true;
 }
 bool open_tracking(void*parent,const Json&data,const std::string&head,const std::string&action,const Receipt&receipt){
  if(receipt.id.empty()||!open(parent,data,head,action,true))return false;
  request_id_=receipt.id;submitted_=true;result_={{"state",receipt.state},{"message",receipt.message}};update(data);return true;
 }
 bool reopen_result(void*parent,const Json&data){
  if(!submitted_||!result_.is_object())return false;
  const auto saved_review=review_;const auto saved_result=result_;const auto saved_request=request_id_;
  const auto head=review_.physical_head();const auto action=review_.action();
  const bool opened=open(parent,data,head,action,true);
  review_=saved_review;result_=saved_result;request_id_=saved_request;submitted_=true;if(opened)update(data);return opened;
 }
 bool open(void*parent,const Json&data,const std::string&head,const std::string&action,bool result_only=false,const std::string&source="",bool track_service=false)try{
  close();open_failure_.clear();
  if(!stock_object_valid(parent))return open_failed("Filament page parent is unavailable.");
  if((action=="take"||action=="dock")&&!result_only)return open_failed("Toolhead motion is not a filament review action: action="+action);
  std::string selected_source=source;
  if(selected_source.empty()&&action=="unload")selected_source=filament_unload_source(data,head);
  bool selected_ace=false;for(const auto&item:data.value("sources",Json::array()))if(item.value("id","")==selected_source)selected_ace=wmp_ui::ace_source(item);
  coordinated_=service&&(track_service||(selected_ace&&!result_only&&data.value("filament_service_protocol",0)==1))&&(action=="load"||action=="unload")&&mode_of(data).openace();
  if(track_service&&(!coordinated_||!has_service_result(head)))return open_failed("Filament service review is unavailable or changed.");
  if(coordinated_&&!track_service){
   Json hint;for(const auto&item:data.value("sources",Json::array()))if(item.value("id","")==selected_source)hint=item;
   if(!service->open(data,head,action,hint))return open_failed("Filament service review is unavailable or changed.");
   if(wake_service)wake_service();
  }
  review_context_=data;
  const bool review_opened=review_.open(data,head,action);
  if(!coordinated_&&!result_only){
   if(!review_opened)return open_failed(review_.reason());
   if(!source.empty()&&(!review_.source().is_object()||review_.source().value("id","")!=source)&&!review_.select(data,source))
    return open_failed("This filament is not available for "+filament_head_label(head)+".");
  }
  submitted_=false;stop_pressed_=false;request_id_.clear();result_=Json();latest_=data;
  int w=stock_function<int(*)(void*)>(lv_obj_get_content_width)(parent),h=stock_function<int(*)(void*)>(lv_obj_get_content_height)(parent);
  if(w<400||h<280)return open_failed("Filament page dimensions unavailable: width="+std::to_string(w)+", height="+std::to_string(h));
  if(review_.sources().size()>32)return open_failed("Filament review source count exceeds 32: count="+std::to_string(review_.sources().size()));
  root_=stock_function<void*(*)(void*)>(lv_obj_create)(parent);if(!root_)return open_failed("Filament dialog allocation failed.");
  if(!bind(root_,""))return open_failed("Filament dialog event binding failed.");
  stock_dialog_backdrop(root_);stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(root_,lv::theme::card,0);stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(root_,255,0);stock_object_place(root_,0,0,w,h);
  stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag)(root_,16);
  title_=label(root_,procedure_title(),12,2,w-(coordinated_?382:272),28);
  auto*body=stock_function<void*(*)(void*)>(lv_obj_create)(root_);if(!body)return open_failed("Filament dialog body allocation failed.");
  body_=body;stock_dialog_backdrop(body);stock_object_place(body,8,44,w-16,h-52);stock_function<void(*)(void*,int)>(lv_obj_set_scroll_dir)(body,12);stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(body,16);
  int y=8;
  if(!coordinated_&&!result_only&&source.empty()&&review_.sources().size()>1){
   std::vector<SlotCard::Model>cards;for(const auto&source:review_.sources())cards.push_back(source_card(data,source));
   sources_.created=[this](const std::string&id,void*card){
    if(!bind(card,"source:"+id))throw std::runtime_error("Procedure button binding failed");
    source_buttons_.push_back(card);
   };
   y=sources_.render(body,cards,8,y,w-48,66,6);
  }
  description_y_=y;
  for(int i=0;i<8;++i){auto*l=label(body,"",8,y+i*30,w-48,28);steps_.push_back(l);stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(l,1);}
  description_=label(body,"",8,y,w-48,-1);
  // Content height follows wrapping; long backend descriptions stay scrollable.
  stock_function<void(*)(void*,int)>(lv_label_set_long_mode)(description_,0);
  // The right action is 128 wide so STOPPING... fits on one line.
  close_=header("close",action=="unload"&&!coordinated_?"CANCEL":"CLOSE",w-(coordinated_?372:252),104);
  if(coordinated_)service_stop_=header("service-stop","STOP",w-260,112);
  begin_=header("begin",action=="load"?"LOAD":"UNLOAD",w-140,128);
  auto*rule=stock_function<void*(*)(void*)>(lv_obj_create)(root_);stock_dialog_backdrop(rule);stock_object_place(rule,12,34,w-24,1);stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(rule,lv::theme::rule,0);stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(rule,255,0);
  rule_=rule;layout(!result_only&&!coordinated_&&review_.source().is_object());
  update(data);return true;
 }catch(const std::exception&e){return open_failed(std::string("Filament dialog rendering failed: ")+e.what());}
 catch(...){return open_failed("Filament dialog rendering failed: unknown exception.");}
 void update(const Json&data){
  const bool same_data=rendered_&&data==latest_;
  latest_=data;
  if(active()&&coordinated_){update_service(data);return;}
  if(!submitted_)review_.refresh(data);
  // A dismissed result keeps its own receipt binding without reserving motion.
  const auto receipts=data.value("receipts",Json::object());
  if(submitted_&&data.value("fresh",false)&&!request_id_.empty()&&receipts.contains(request_id_))
   result_=receipts.at(request_id_);
  if(!active())return;
  const auto source=review_.source();
  const bool ace_unload=review_.action()=="unload"&&mode_of(review_context_).openace()&&
   source.is_object()&&ace_source(source);
  const bool needs_removal=review_.action()=="unload"&&!ace_unload;
  if(submitted_&&!needs_removal&&data.value("fresh",false)&&result_.value("state","")=="complete"){
   const auto operation=data.value(tool_recovery()?"toolhead_operation":"filament_operation",Json::object());
   const bool recovered=operation.value("id","")==request_id_&&operation.value("session","")==operation_session(data)&&
    operation.value("recovered",false);
   if(!recovered){
    submitted_=false;
    result_=Json();
    close();
    return;
   }
  }
  if(compact_&&submitted_)layout(false);
  const bool ready=!submitted_&&review_.ready(data);
  const bool centered=compact_&&!submitted_&&centered_confirmation();
  // A receipt, selection or callback capability can change without a new data
  // sync. Include those local inputs before skipping redundant LVGL writes.
  Json local={{"submitted",submitted_},{"result",result_},{"request",request_id_},
   {"ready",ready},{"cancel",can_cancel()},{"stopping",stopping()},{"held_stop",stop_now?openace_held_stop():std::string()},{"block",submitted_?std::string():review_.block_reason(data)},
   {"source",review_.source()},{"plan",review_.plan()},{"reason",review_.reason()}};
  const auto ace_view=submitted_&&!tool_recovery()?openace_filament_progress_view(
   data,request_id_,review_.physical_head(),review_.action()=="unload"):Json();
  Json ace_heat;
  if(ace_view.is_object()){
   for(const auto&step:ace_view.at("steps"))
    if(step.at("state")=="running"&&step.at("key")=="heat")
     ace_heat=filament_temperature_detail(data,review_.physical_head());
   local["ace_view"]=ace_view;
   local["ace_heat"]=ace_heat;
  }
  if((same_data||(rendered_&&ace_view.is_object()))&&local==rendered_local_)return;
  rendered_=false;
  // Apply the final state once. A live status refresh must not disable an
  // available STOP/DONE action while the user is pressing it.
  const auto result_state=submitted_?result_.value("state",std::string("unknown")):std::string();
  const bool finished=submitted_&&result_state!="pending";
  const bool held=!openace_held_stop().empty()&&bool(stop_now);
  const bool result_action=submitted_&&(finished||held||(can_cancel()&&!stopping()));
  header_enabled(begin_,ready||result_action);
  // STOPPING... stays on screen, disabled, until the result arrives.
  const bool actionable=!submitted_||result_action||stopping();
  stock_function<void(*)(void*,unsigned)>(actionable&&!compact_?lv_obj_clear_flag:lv_obj_add_flag)(begin_,1);
  const bool ace_running=submitted_&&result_state=="pending"&&data.contains("openace_progress")&&!tool_recovery();
  // A finished result has one exit, DONE.
  stock_function<void(*)(void*,unsigned)>((finished||ace_running||compact_)?lv_obj_add_flag:lv_obj_clear_flag)(close_,1);
  auto*close_caption=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(close_,0);
  stock_function<void(*)(void*,const char*)>(lv_label_set_text)(close_caption,!submitted_&&(compact_||review_.action()=="unload")?"CANCEL":"CLOSE");
  for(auto*step:steps_)stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(step,1);
  if(submitted_)stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(description_,reinterpret_cast<void*>(mode_of(data).standalone()?MyriadPro_Regular_22:MyriadPro_Regular_16),0);
  stock_function<void(*)(void*,int,int)>(lv_obj_set_pos)(description_,8,description_y_);
  Json progress_view;
  stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag)(description_,1);
  std::string text;
  if(submitted_){
   const auto state=result_.value("state","unknown");
   const bool unloading=review_.action()=="unload";
   const auto tool=data.value("toolhead_operation",Json::object());
   const bool checked=tool.value("id","")==request_id_&&tool.value("session","")==operation_session(data)&&tool.value("recovered",false);
   text=state=="complete"?(tool_recovery()?(checked?"Head check complete.":review_.action()=="take"?"Head mounted.":"Head docked."):unloading?"Filament unloaded. Remove it from "+head_title()+".":"Filament loaded."):
    state=="pending"?(tool_recovery()?(review_.action()=="take"?"Mounting head...":"Docking head..."):unloading?"Unloading filament...":"Loading filament..."):
    state=="refused"?"Could not start.":state=="failed"?"Operation stopped.":"The result was not confirmed.";
   const auto detail=result_.value("message","");
   if(state!="complete"&&!detail.empty())text=detail;
   // No recovery step: after an unconfirmed result the next press of Load,
   // Unload, Mount or Dock does the next sensible thing.
   if(state=="unknown"||state=="partial")text+=tool_recovery()?"\nCheck "+head_title()+", then press Mount or Dock again if needed.":"\nCheck "+head_title()+", then press Load or Unload again if needed.";
   {
    const bool held_stop=!openace_held_stop().empty()&&bool(stop_now);
    const std::string caption=state!="pending"?"DONE":held_stop?"STOP NOW":stopping()?"STOPPING...":"STOP";
    if(stopping())text="Stopping...";
    auto*child=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(begin_,0);
    stock_function<void(*)(void*,const char*)>(lv_label_set_text)(child,caption.c_str());
   }
   const auto operation=data.value(tool_recovery()?"toolhead_operation":"filament_operation",Json::object());
   if(operation.value("id","")==request_id_&&!request_id_.empty()&&
      operation.value("session","")==operation_session(data)&&operation.value("head","")==review_.physical_head()&&
      operation.contains("steps")&&operation["steps"].is_array()){
    const auto rows=operation["steps"];int active=-1;
    for(unsigned i=0;i<rows.size();++i)if(rows[i].value("phase","")==operation.value("phase",""))active=int(i);
    const bool complete=operation.value("state","")=="complete"||operation.value("recovered",false);
    if(state=="pending"&&!complete&&active>=0&&!steps_.empty()){
     const bool numbered=mode_of(data).standalone()||operation.value("physical_owner","")=="wm";
     if(numbered){
      progress_view=filament_progress_view(rows,active,tool_recovery(),unloading);
     }else{
      std::string line=rows[active].value("label","");
      if(rows[active].value("phase","")=="heating")
       for(const auto&head:data.value("heads",Json::array()))if(head.value("id","")==review_.physical_head())
        line+="  "+TempField::value(head.value("actual",0),head.value("target",0),TempField::Unit::degrees_c);
      stock_function<void(*)(void*,const char*)>(lv_label_set_text)(steps_[0],line.c_str());
      stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(steps_[0],reinterpret_cast<void*>(MyriadPro_Regular_16),0);
      stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(steps_[0],lv::theme::text,0);
      stock_function<void(*)(void*,int,int)>(lv_obj_set_pos)(steps_[0],8,description_y_);
      stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag)(steps_[0],1);
      stock_function<void(*)(void*,int,int)>(lv_obj_set_pos)(description_,8,description_y_+38);
     }
    }
    const auto guidance=operation.value("message","");
    if(state=="pending"&&!guidance.empty()&&!stopping())text=guidance;
   }
  }
  else{
   if(centered){
    const auto identity=source.value("identity",Json::object());
    const auto brand=identity_display_text(identity,"brand","");
    const auto material=identity_display_text(identity,"material","");
    if(ace_source(source)&&!brand.empty())text=brand;
    if(ace_source(source)&&!material.empty())text+=(text.empty()?"":" ")+material;
    if(!text.empty())text+=". ";
    text+="Keep hands out of the printer while it moves.";
   }else if(review_.action()=="unload"&&review_.source().is_object())text="Unload filament from "+head_title()+"?";
   // Only a live physical reason stops the action; it says what to do.
   if(!ready){
    const auto reason=review_.block_reason(data);
    if(!reason.empty())text+=(text.empty()?"":"\n")+reason;
   }
  }
  if(ace_view.is_object()){progress_view=ace_view;if(stopping())progress_view["instruction"]="Stopping...";}
  if(progress_view.is_object()){
   const auto op=data.value(tool_recovery()?"toolhead_operation":"filament_operation",Json::object());
   if(!ace_view.is_object()){
    const auto guidance=op.value("physical_owner","")=="wm"?op.value("message",""):std::string();
    const auto instruction=stopping()?std::string("Stopping..."):op.value("cancel_requested",false)?text:op.value("instruction",guidance);
    progress_view["instruction"]=instruction==progress_view.value("heading","")?std::string():instruction;
   }
   if(ace_heat.is_object()){
    for(auto it=ace_heat.begin();it!=ace_heat.end();++it)progress_view[it.key()]=it.value();
   }else if(!ace_view.is_object()&&(!tool_recovery()||op.value("phase","")=="heating")){
    const auto detail=filament_temperature_detail(data,review_.physical_head());
    for(auto it=detail.begin();it!=detail.end();++it)progress_view[it.key()]=it.value();
   }
   if(!progress_.attached())progress_.attach(body_,0,description_y_,stock_function<int(*)(void*)>(lv_obj_get_content_width)(body_),stock_function<int(*)(void*)>(lv_obj_get_content_height)(body_)-description_y_);
   if(progress_.attached()){progress_.show(true);progress_.update(progress_view);stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(description_,1);}
  }else progress_.show(false);
  if(compact_){
   confirm_.set_body(text);confirm_.set_primary_enabled(ready);text.clear();
  }
  stock_function<void(*)(void*,const char*)>(lv_label_set_text)(description_,text.c_str());
  rendered_local_=std::move(local);rendered_=true;
 }
 void result(const Json&value){if(submitted_){result_=value;update(latest_);}}
private:
 std::string head_title()const{
  const auto head=review_.physical_head();
  return "Head "+(head.size()==2?std::to_string(head[1]-'0'+1):"?");
 }
 std::string procedure_title()const{
  const auto action=review_.action();
  return (tool_recovery()?(action=="take"?"Mount head":"Dock head"):action=="load"?"Load filament":"Unload filament")
   +std::string(" - ")+head_title();
 }
 // Every Load/Unload with a chosen filament uses the plain centred confirm.
 bool centered_confirmation()const{return review_.source().is_object();}
 std::string confirmation_title()const{
  if(!centered_confirmation())return procedure_title();
  const bool unloading=review_.action()=="unload";
  const auto source=review_.source();
  const int index=source.value("slot",-1);
  const auto identity=source.value("identity",Json::object());
  const auto brand=identity_display_text(identity,"brand","");
  const auto material=identity_display_text(identity,"material","");
  const auto external_name=brand.empty()?material:material.empty()?brand:brand+" "+material;
  const auto slot=ace_source(source)
   ?(index>=0?ace_slot_title(source,index):identity_display_text(source,"label","filament"))
   :(external_name.empty()?"filament":external_name);
  auto title=(unloading?"Unload ":"Load ")+slot+(unloading?" from ":" into ")+head_title()+"?";
  // A Load on a head loaded from another ACE slot is a swap.
  if(!unloading&&ace_source(source)){
   for(const auto&h:review_context_.value("heads",Json::array()))if(h.value("id","")==review_.physical_head()){
    const auto loaded=h.value("loaded",Json::object());
    if(!ModePolicy::swap(loaded,source.value("id","")))break;
    std::string from=identity_display_text(loaded,"source_label","");
    for(const auto&other:review_context_.value("sources",Json::array()))
     if(from.empty()&&other.value("id","")==loaded.value("source",""))from=ace_slot_title(other,other.value("slot",-1));
    if(from.empty())from="the current filament";
    title="Swap "+head_title()+" from "+from+" to "+slot+"?";
   }
  }
  return title;
 }
 // Load from the confirmation. When the review is not ready the
 // confirmation comes back with the reason.
 void confirmed(){
  if(!active()||submitted_)return;
  if(review_.ready(latest_)&&submit){begin();return;}
  layout(true);update(latest_);
 }
 // Only preflight choices use the confirmation; running/result views use the
 // scrollable workspace with the same action objects and bindings. If the
 // confirmation cannot be built the workspace offers the same actions.
 void layout(bool compact){
  compact_=compact;rendered_=false;
  // LVGL defers set_size: resolve the newly created/resized backdrop before
  // measuring it.
  stock_function<void(*)(void*)>(lv_obj_update_layout)(root_);
  for(auto*object:{title_,rule_,body_,close_,begin_})stock_function<void(*)(void*,unsigned)>(compact?lv_obj_add_flag:lv_obj_clear_flag)(object,1);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(root_,compact?0:255,0);
  const bool unloading=review_.action()=="unload";
  if(compact){
   ConfirmDialog::Options options;
   options.title=confirmation_title();options.primary=unloading?"Unload":"Load";
   confirm_.confirmed=[this]{confirmed();};
   confirm_.dismissed=[this]{close();};
   if(confirm_.show(root_,options))return;
   layout(false);return;
  }
  confirm_.close();
  const int fw=stock_function<int(*)(void*)>(lv_obj_get_content_width)(root_);
  if(submitted_){description_y_=8;for(auto*b:source_buttons_)stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(b,1);}
  auto action=[&](void*b,int x,int w){if(!b)return;
   stock_object_place(b,x,0,w,34);
   auto*l=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(b,0);stock_object_place(l,4,2,w-8,26);
   stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(l,reinterpret_cast<void*>(MyriadPro_Bold_20),0);
   stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_text_align)(l,2,0);
   stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(b,0,0);
  };
  action(close_,fw-(coordinated_?372:252),104);action(service_stop_,fw-260,112);action(begin_,fw-140,128);
  auto*caption=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(begin_,0);
  stock_function<void(*)(void*,const char*)>(lv_label_set_text)(caption,unloading?"UNLOAD":"LOAD");
 }
 static bool running_service_phase(const std::string&phase){
  return !phase.empty()&&!service_review_phase(phase)&&phase!="complete"&&phase!="interrupted"&&phase!="refused";
 }
 static bool service_review_phase(const std::string&phase){
  return phase=="reviewing"||phase=="selection"||phase=="ready";
 }
 void update_service(const Json&data){
  auto view=service->state();auto phase=view.value("phase","");
  const bool fresh=data.value("fresh",false);
  if(start_after_review_){
   if(!fresh||phase!="reviewing"){
    start_after_review_=false;
    if(fresh&&phase=="ready"&&service->start()){
     if(wake_service)wake_service();
     view=service->state();phase=view.value("phase","");
    }
   }
  }
  if(fresh&&phase=="complete"){close();return;}
  const bool done=phase=="interrupted"||phase=="refused";
  const bool actionable=done||(fresh&&(phase=="ready"||phase=="waiting"));
  const bool stoppable=phase=="pending"||phase=="waiting";
  const auto visibility=stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag);
  const auto reveal=stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag);
  if(actionable){
   const char* caption=done?"DONE":phase=="waiting"?"CONTINUE":review_.action()=="load"?"LOAD":"UNLOAD";
   auto*child=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(begin_,0);
   stock_function<void(*)(void*,const char*)>(lv_label_set_text)(child,caption);
  }
  header_enabled(begin_,actionable);
  header_enabled(service_stop_,stoppable);
  (actionable?reveal:visibility)(begin_,1);
  (service_review_phase(phase)?reveal:visibility)(close_,1);
  (stoppable?reveal:visibility)(service_stop_,1);
  std::string text=view.value("message","");
  if(phase=="ready"){
   const auto plan=view.value("plan",Json::object());
   for(const auto&choice:plan.value("choices",Json::array()))if(choice.value("id",Json())==plan.value("selected_source",Json()))text="Source: "+choice.value("label","")+"\n";
   text+=review_.action()=="load"?"Prepare the head and load the selected filament.":"Prepare the head and unload its filament.";
  }
  if(!fresh)text="Waiting for fresh printer status.\n"+text;
  Json progress_view={{"instruction",text},{"steps",Json::array()}};
  const auto record=view.value("record",Json::object());
  const auto result=record.value("result",Json::object());
  const auto progress=result.value("progress",Json::object());
  const auto label=progress.value("phase","");
  if(!label.empty())progress_view["steps"].push_back({{"label",label},{"state",phase=="complete"?"complete":done?"failed":"running"}});
  if(!progress_.attached())progress_.attach(body_,0,description_y_,stock_function<int(*)(void*)>(lv_obj_get_content_width)(body_),stock_function<int(*)(void*)>(lv_obj_get_content_height)(body_)-description_y_);
  if(progress_.attached()){progress_.show(true);progress_.update(progress_view);stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(description_,1);}

  stock_function<void(*)(void*,const char*)>(lv_label_set_text)(description_,text.c_str());
 }
 static std::string operation_session(const Json&data){return data.value(mode_of(data).openace()?"print_helper_session":"session","");}
 static bool recovery_owner(const Json&data,bool tool){return mode_of(data).standalone()||(mode_of(data).openace()&&!operation_session(data).empty()&&data.value(tool?"toolhead_operation":"filament_operation",Json::object()).value("openace_recovery_supported",false));}
 bool tool_recovery()const{return review_.action()=="take"||review_.action()=="dock";}
 // STOP is available whenever this head's procedure is running; it stops the
 // current procedure whatever its id, session or status age.
 // A stop was pressed here, or live status shows one under way: the
 // dialog says "Stopping..." and Stop is not offered again.
 // openACE is finishing a pull-back before it stops; STOP NOW stops at once.
 std::string openace_held_stop()const{
  if(!submitted_||result_.value("state","")!="pending")return {};
  const auto progress=latest_.find("openace_progress");
  if(progress==latest_.end()||!progress->is_object())return {};
  const auto op=progress->value("operation",Json());
  if(!op.is_object()||op.value("stopping",Json())!=true||!op.value("result",Json(false)).is_null()||op.value("head","")!=review_.physical_head())return {};
  return op.value("id","");
 }
 bool stopping()const{
  if(!submitted_||result_.value("state","")!="pending")return false;
  // Bridge the moment between the press and the next status, which then
  // carries the stop itself.
  if(stop_pressed_&&latest_==stop_pressed_data_)return true;
  const auto operation=latest_.value(tool_recovery()?"toolhead_operation":"filament_operation",Json::object());
  if(operation.is_object()&&operation.value("cancel_requested",false)&&operation.value("head",review_.physical_head())==review_.physical_head())return true;
  const auto progress=latest_.find("openace_progress");
  if(progress!=latest_.end()&&progress->is_object()){
   const auto op=progress->value("operation",Json());
   if(op.is_object()&&op.value("id","")==request_id_&&op.value("stopping",Json())==true)return true;
  }
  return false;
 }
 bool can_cancel()const{
  if(!submitted_||!cancel||result_.value("state","")!="pending")return false;
  const auto operation=latest_.value(tool_recovery()?"toolhead_operation":"filament_operation",Json::object());
  const auto state=operation.value("state","");
  return (state=="running"||state=="pending")&&operation.value("head",review_.physical_head())==review_.physical_head();
 }
 static SlotCard::Model source_card(const Json&data,const Json&source){
  std::string title=source.value("name",source.value("id",""));
  if(ace_source(source)){
   const auto id=source.value("unit","");std::string name=id;
   for(const auto&unit:data.value("units",Json::array()))if(unit.value("id","")==id)name=ace_unit_title(unit,id);
   const auto label=identity_display_text(source,"label","");
   title=label.empty()?name+(name==id?"":" ("+id+")")+" - "+ace_slot_title(source,source.value("slot",-1)):label;
  }
  const auto identity=source.value("identity",Json::object());
  SlotCard::Model card;card.key=source.value("id","");card.title=title;card.identity=identity;
  if(!identity.empty())card.detail=identity_display_text(identity,"brand","Generic")+" "+identity.value("material","");
  return card;
 }
 void*label(void*p,const std::string&s,int x,int y,int w,int h){auto*l=stock_function<void*(*)(void*)>(lv_label_create)(p);if(!l)throw std::runtime_error("Procedure label allocation failed");stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(l,reinterpret_cast<void*>(MyriadPro_Regular_16),0);stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(l,lv::theme::text,0);stock_function<void(*)(void*,const char*)>(lv_label_set_text)(l,s.c_str());if(h<0){stock_function<void(*)(void*,int,int)>(lv_obj_set_pos)(l,x,y);stock_function<void(*)(void*,int)>(lv_obj_set_width)(l,w);}else stock_object_place(l,x,y,w,h);return l;}
 bool bind(void*object,const std::string&action){bindings_.push_back({this,object,root_,action});if(stock_function<void*(*)(void*,void(*)(void*),int,void*)>(lv_obj_add_event_cb)(object,&event,0,&bindings_.back()))return true;bindings_.pop_back();return false;}
 static void header_enabled(void*object,bool enabled){
  stock_function<void(*)(void*,unsigned)>(enabled?lv_obj_clear_state:lv_obj_add_state)(object,128);
  auto*caption=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(object,0);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(caption,enabled?lv::theme::text:lv::theme::muted,0);
 }
 void*header(const std::string&id,const std::string&text,int x,int w){
  auto*b=stock_header_action(root_,text,x,0,w,34,34);if(!b)throw std::runtime_error("Procedure action allocation failed");
  if(!bind(b,id))throw std::runtime_error("Procedure action binding failed");
  return b;
 }

 static void event(void*e)noexcept{try{
  auto*b=static_cast<Binding*>(stock_function<void*(*)(void*)>(lv_event_get_user_data)(e));if(!b)return;auto*o=b->owner;
  const int code=stock_function<int(*)(void*)>(lv_event_get_code)(e);
  if(code==33){if(b->object==o->root_)o->root_=o->description_=o->begin_=o->close_=nullptr;for(auto i=o->bindings_.begin();i!=o->bindings_.end();++i)if(&*i==b){o->bindings_.erase(i);break;}return;}
  if(code!=7||b->root!=o->root_||!o->active()||stock_function<void*(*)(void*)>(lv_event_get_target)(e)!=b->object)return;
  if(!lv::on_active_screen(o->root_,64))return;
  const auto action=b->action;
  if(action=="close"){
   if(!o->coordinated_||service_review_phase(o->service->state().value("phase","")))o->close();
   return;
  }
  if(o->coordinated_){
   const auto phase=o->service->state().value("phase","");
   if(action=="begin"&&(phase=="complete"||phase=="interrupted"||phase=="refused")){o->close();return;}
   // Stop never waits for fresh status.
   if(action=="service-stop")o->service->cancel();
   else if(!o->latest_.value("fresh",false))return;
   else if(action=="begin"){
    if(phase=="ready")o->service->start();
    else if(phase=="waiting")o->service->advance();
   }
   if(o->wake_service)o->wake_service();
   o->update(o->latest_);return;
  }
  if(o->submitted_){if(action=="begin"){
   if(o->result_.value("state","")!="pending"){o->close();return;}
   const auto held=o->openace_held_stop();
   if(!held.empty()&&o->stop_now){o->stop_now(held);o->update(o->latest_);return;}
   if(o->can_cancel()&&!o->stopping()&&o->cancel(o->request_id_)){o->stop_pressed_=true;o->stop_pressed_data_=o->latest_;o->result_["message"]="Stopping...";}
   o->update(o->latest_);
  }return;}
  if(action.compare(0,7,"source:")==0){if(o->review_.select(o->latest_,action.substr(7)))o->layout(true);o->update(o->latest_);return;}
  if(action=="begin"&&o->review_.ready(o->latest_)&&o->submit){
   o->submitted_=true;
   try{const auto result=o->submit(o->review_);o->request_id_=result.id;o->result_={{"state",result.state},{"message",result.message}};}
   catch(...){o->result_={{"state","unknown"},{"message","Load or unload may not have started."}};}
   o->update(o->latest_);
  }
 }catch(...){} }
};
}}
