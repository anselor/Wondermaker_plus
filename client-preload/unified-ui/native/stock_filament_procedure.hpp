// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "wmp_openace_labels.hpp"
#include "button_caption.hpp"
#include "ui/progress_panel.hpp"
#include "filament_progress_view.hpp"
#include "stock_api.hpp"
#include "stock_dialog_backdrop.hpp"
#include "confirm_dialog.hpp"
#include "filament_procedure_review.hpp"
#include "ui/slot_card.hpp"
#include "ui/form_page.hpp"
#include "../filament_service_client.hpp"
#include <list>
namespace wmp_ui { namespace native {
// Review and progress inside stock content; no new navigation shell. The page
// is a FormPage: title, rule, a scrollable body (source cards, step lines and
// the description) and the header actions CLOSE, STOP (filament service only)
// and LOAD/UNLOAD on its ActionBar, left to right.
class StockFilamentProcedure {
 struct Binding{StockFilamentProcedure*owner;void*object;void*root;std::string action;};
 StockProgressPanel progress_;
 std::vector<void*>steps_,source_buttons_;SlotList sources_;int description_y_=8;
 FormPage form_;
 // Header action state; the bar is redrawn from it.
 struct Header{std::string caption;bool enabled,shown;Header(std::string c="",bool s=true):caption(std::move(c)),enabled(true),shown(s){}};
 Header close_,begin_,service_stop_,retry_{"TRY AGAIN",false};
 void*body_=nullptr,*title_=nullptr,*rule_=nullptr;bool compact_=false;
 // The preflight confirmation; the workspace below it stays hidden until Load.
 ConfirmDialog confirm_;
 std::list<Binding>bindings_;void*root_=nullptr,*description_=nullptr;
 FilamentProcedureReview review_;Json latest_,result_;bool submitted_=false;std::string request_id_;
 Json review_context_;Json rendered_local_;bool rendered_=false,stop_pressed_=false;Json stop_pressed_data_;std::string open_failure_;
 bool open_failed(const std::string&reason){open_failure_=reason;close();return false;}
 bool coordinated_=false,start_after_review_=false;
 // Rightmost first: LOAD/UNLOAD (128), STOP (112), CLOSE (104).
 void render_actions(){
  std::vector<ActionBar::Action> actions{ActionBar::Action("begin",begin_.caption,begin_.enabled,begin_.shown,128)};
  if(coordinated_)actions.push_back(ActionBar::Action("service-stop",service_stop_.caption,service_stop_.enabled,service_stop_.shown,112));
  // Only on a finished result, whose CLOSE is hidden: no visible action moves.
  if(retry_.shown)actions.push_back(ActionBar::Action("retry",retry_.caption,retry_.enabled,true,144));
  actions.push_back(ActionBar::Action("close",close_.caption,close_.enabled,close_.shown,104));
  form_.actions(actions);
 }
public:
 FilamentServiceClient*service=nullptr;std::function<void()>wake_service;
 std::function<Receipt(FilamentProcedureReview&)>submit;
 std::function<bool(const std::string&)>cancel,stop_now;
 // Try again: the same Load again with a new ID (retry_offer()).
 std::function<Receipt(const Json&)>retry;
 // After a hand-fed Unload Klipper keeps the nozzle hot for 3 min
 // (unload_hold): LOAD starts a Load of the same head (the owner replaces
 // this dialog with its tracking), DONE ends the hold (heater off).
 std::function<void(const Json&)>load_after_unload;
 std::function<void()>end_unload_hold;
 // The hold Klipper keeps after this dialog's Unload, while it is active.
 Json unload_hold()const{
  if(coordinated_||!submitted_||review_.action()!="unload"||result_.value("state","")!="complete")return Json();
  const auto hold=latest_.value("unload_hold",Json::object());
  if(!hold.is_object()||hold.value("active",false)!=true||hold.value("head","")!=review_.physical_head())return Json();
  return hold;
 }
 // "2:50": whole seconds left, rounded up.
 static std::string hold_clock(double seconds){
  const int s=seconds<=0?0:int(seconds+.999);
  return std::to_string(s/60)+":"+(s%60<10?"0":"")+std::to_string(s%60);
 }
 // A hand-fed Load of this dialog that timed out waiting for filament:
 // Klipper's filament_operation names reason "insert_timeout" and the Load
 // to send again, {head, action: "load", source: null|string}. Null otherwise.
 Json retry_offer()const{
  if(coordinated_||!submitted_||result_.value("state","")!="failed"||request_id_.empty())return Json();
  const auto op=latest_.value("filament_operation",Json::object());
  if(!op.is_object()||op.value("id","")!=request_id_||op.value("reason","")!="insert_timeout")return Json();
  const auto offer=op.value("retry",Json());
  if(!offer.is_object()||offer.value("action","")!="load"||offer.value("head","")!=review_.physical_head())return Json();
  const auto source=offer.value("source",Json());
  if(!source.is_null()&&!source.is_string())return Json();
  return offer;
 }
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
 void close(){start_after_review_=false;retry_.shown=false;progress_.close();confirm_.close();rendered_=false;steps_.clear();source_buttons_.clear();sources_.clear();body_=title_=rule_=nullptr;compact_=false;root_=description_=nullptr;form_.close();}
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
  FormLayout page;page.background=lv::theme::card;
  page.title_x=12;page.title_y=2;page.title_reserve=coordinated_?370:260;page.title_h=30;
  page.rule_x=12;page.rule_y=34;page.rule_colour=lv::theme::rule;
  page.body=true;page.body_x=8;page.body_y=44;page.body_bottom=8;page.body_scrollable=true;
  page.bar_inset=12;page.bar_y=0;page.action_w=128;page.action_h=34;page.action_gap=8;page.action_caption_h=0;
  form_.action=[this](const std::string&id){if(active())act(id);};
  form_.deleted=[this]{root_=description_=nullptr;};
  if(!form_.open(parent,0,0,w,h,page))return open_failed("Filament dialog allocation or event binding failed.");
  form_.action_bar().caption_box(MyriadPro_Bold_20,4,2,4,26);
  root_=form_.root();title_=form_.title_label();rule_=form_.rule();body_=form_.rows_parent();
  form_.title(procedure_title());
  auto*body=body_;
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
  for(int i=0;i<8;++i){auto*l=label("step"+std::to_string(i),8,y+i*30,w-48,28);steps_.push_back(l);stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(l,1);}
  // Content height follows wrapping; long backend descriptions stay scrollable.
  description_=label("description",8,y,w-48,-1);
  // The right action is 128 wide so STOPPING and STOP NOW fit on one line.
  close_=Header{action=="unload"&&!coordinated_?"CANCEL":"CLOSE"};
  service_stop_=Header{"STOP"};
  begin_=Header{action=="load"?"LOAD":"UNLOAD"};
  layout(!result_only&&!coordinated_&&review_.source().is_object());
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
  begin_.enabled=ready||result_action;
  retry_.shown=retry_.enabled=finished&&bool(retry)&&retry_offer().is_object();
  retry_.caption="TRY AGAIN";
  const auto hold=unload_hold();
  if(finished&&!retry_.shown&&bool(load_after_unload)&&hold.is_object()&&hold.value("offer","")=="load"){retry_.shown=retry_.enabled=true;retry_.caption="LOAD";}
  // STOPPING stays on screen, disabled, until the result arrives.
  const bool actionable=!submitted_||result_action||stopping();
  begin_.shown=actionable&&!compact_;
  const bool ace_running=submitted_&&result_state=="pending"&&data.contains("openace_progress")&&!tool_recovery();
  // A finished result has one exit, DONE.
  close_.shown=!(finished||ace_running||compact_);
  close_.caption=!submitted_&&(compact_||review_.action()=="unload")?"CANCEL":"CLOSE";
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
   // Klipper's own words for a Load that timed out waiting for filament.
   if(retry_.shown&&retry_.caption!="LOAD"){const auto said=latest_.value("filament_operation",Json::object()).value("message","");if(!said.empty())text=said;}
   if(hold.is_object())text+="\nNozzle kept hot · "+hold_clock(hold.value("remaining_s",0.0));
   // No recovery step: after an unconfirmed result the next press of Load,
   // Unload, Mount or Dock does the next sensible thing.
   if(state=="unknown"||state=="partial")text+=tool_recovery()?"\nCheck "+head_title()+", then press Mount or Dock again if needed.":"\nCheck "+head_title()+", then press Load or Unload again if needed.";
   {
    const bool held_stop=!openace_held_stop().empty()&&bool(stop_now);
    const std::string caption=state!="pending"?"DONE":held_stop?"STOP NOW":stopping()?"STOPPING":"STOP";
    if(stopping())text="Stopping...";
    begin_.caption=caption;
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
  render_actions();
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
  for(auto*object:{title_,rule_,body_})stock_function<void(*)(void*,unsigned)>(compact?lv_obj_add_flag:lv_obj_clear_flag)(object,1);
  close_.shown=begin_.shown=!compact;
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(root_,compact?0:255,0);
  const bool unloading=review_.action()=="unload";
  if(!compact)begin_.caption=unloading?"UNLOAD":"LOAD";
  render_actions();
  if(compact){
   ConfirmDialog::Options options;
   options.title=confirmation_title();options.primary=unloading?"Unload":"Load";
   confirm_.confirmed=[this]{confirmed();};
   confirm_.dismissed=[this]{close();};
   if(confirm_.show(root_,options))return;
   layout(false);return;
  }
  confirm_.close();
  if(submitted_){description_y_=8;for(auto*b:source_buttons_)stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(b,1);}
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
  if(actionable)begin_.caption=done?"DONE":phase=="waiting"?"CONTINUE":review_.action()=="load"?"LOAD":"UNLOAD";
  begin_.enabled=begin_.shown=actionable;
  service_stop_.enabled=service_stop_.shown=stoppable;
  close_.shown=service_review_phase(phase);
  render_actions();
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
 // One tap: the Load goes again through the same submit path, new ID.
 void try_again(){
  const auto offer=retry_offer();if(!offer.is_object()||!retry)return;
  Receipt receipt;
  try{receipt=retry(offer);}catch(...){receipt={"","unknown","Load may not have started."};}
  request_id_=receipt.id;result_={{"state",receipt.state},{"message",receipt.message}};stop_pressed_=false;
  update(latest_);
 }
 static SlotCard::Model source_card(const Json&data,const Json&source){
  std::string title=source.value("name",source.value("id",""));
  if(ace_source(source)){
   // openACE's label, else the unit's display name and slot; never the unit id.
   auto name=ace_unit_name(data.value("units",Json::array()),source.value("unit",""));
   const auto label=identity_display_text(source,"label","");
   title=!label.empty()?label:(name.empty()?"":name+" - ")+ace_slot_title(source,source.value("slot",-1));
  }
  const auto identity=source.value("identity",Json::object());
  SlotCard::Model card;card.key=source.value("id","");card.title=title;card.identity=identity;
  if(!identity.empty())card.detail=identity_display_text(identity,"brand","Generic")+" "+identity.value("material","");
  return card;
 }
 // An empty body label; h<0: wrapped to w, its height follows the text.
 void*label(const std::string&id,int x,int y,int w,int h){
  auto row=FieldRow::note(id,"",x,y,w,h);if(h<0)row.wrapping();
  auto*l=form_.add(row);if(!l)throw std::runtime_error("Procedure label allocation failed");return l;
 }
 bool bind(void*object,const std::string&action){bindings_.push_back({this,object,root_,action});if(stock_function<void*(*)(void*,void(*)(void*),int,void*)>(lv_obj_add_event_cb)(object,&event,0,&bindings_.back()))return true;bindings_.pop_back();return false;}

 // Source cards: their clicks and deletion; the root's deletion is the
 // FormPage's.
 static void event(void*e)noexcept{try{
  auto*b=static_cast<Binding*>(stock_function<void*(*)(void*)>(lv_event_get_user_data)(e));if(!b)return;auto*o=b->owner;
  const int code=stock_function<int(*)(void*)>(lv_event_get_code)(e);
  if(code==33){for(auto i=o->bindings_.begin();i!=o->bindings_.end();++i)if(&*i==b){o->bindings_.erase(i);break;}return;}
  if(code!=7||b->root!=o->root_||!o->active()||stock_function<void*(*)(void*)>(lv_event_get_target)(e)!=b->object)return;
  if(!lv::on_active_screen(o->root_,64))return;
  o->act(b->action);
 }catch(...){} }
 // A header action (close, service-stop, begin) or a source card (source:<id>).
 void act(const std::string&action){
  auto*o=this;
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
  if(o->submitted_&&action=="retry"){
   const auto hold=o->unload_hold();
   if(hold.is_object()&&o->load_after_unload&&!o->retry_offer().is_object()){
    auto callback=o->load_after_unload;callback({{"head",o->review_.physical_head()},{"action","load"},{"source",nullptr}});return;
   }
   o->try_again();return;
  }
  if(o->submitted_){if(action=="begin"){
   if(o->result_.value("state","")!="pending"){
    if(o->unload_hold().is_object()&&o->end_unload_hold)o->end_unload_hold();
    o->close();return;
   }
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
 }
};
}}
