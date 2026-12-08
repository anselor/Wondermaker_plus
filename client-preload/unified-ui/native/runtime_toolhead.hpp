// SPDX-License-Identifier: GPL-3.0-or-later
// Runtime toolhead controllers: heaters, jogs, tool actions and the tool view.
#pragma once
#include "runtime.hpp"
namespace wmp_ui { namespace native {
inline bool Runtime::send_heater_target(unsigned head,int value){
 if(head>=4)return reject_action("heater","Physical head must be Head 1 through Head 4.");
 if(!off_worker_)return reject_action("heater","Heater transport is unavailable.");
 const auto label=head_label(unsigned(head));
 {
  const auto data_view=stock_snapshot();const auto hold=data_view->value("openace_hold",Json());
  if(hold.is_object()){
   const auto why=send_hold_run(hold,off_worker_.get(),head,"SET_HEATER_TEMPERATURE",
    {{"HEATER",head?"extruder"+std::to_string(head):"extruder"},{"TARGET",std::to_string(value)}},
    label+" heater change",label+" heater change could not be confirmed. Check its temperature.",true);
   return why.empty()||reject_action("heater",why);
  }
 }
 off_worker_->submit(head,[this,head,value,label]{
  const auto heater=head?"extruder"+std::to_string(head):"extruder";
  // Success shows as live heating status; only a failure is a message.
  std::string message;
  try{const auto reply=Json::parse(off_http_->post("/printer/gcode/script",Json{{"script","SET_HEATER_TEMPERATURE HEATER="+heater+" TARGET="+std::to_string(value)}}.dump()));
   if(reply.contains("error"))message=label+" heater change was refused: "+reply["error"].value("message","check the temperature.");
  }catch(...){message=label+" heater change could not be confirmed. Check its temperature.";}
  std::lock_guard<std::mutex>lock(mutex_);off_message_=message;
 });
 return true;
}
inline bool Runtime::apply_tool_temperature(const Json&,unsigned head,int value){
 if(value<0)value=0;
 return send_heater_target(head,value);
}
inline Json Runtime::jog_context(const Json&data){
 return Json::array({data.value("owner",Json()),data.value("job",Json()),data.value("attachment",Json())});
}
inline bool Runtime::machine_busy(const Json&data)const{
 if(standalone_.machine_request_pending())return true;
 for(const auto*key:{"filament_operation","toolhead_operation","extruder_service"}){
  const auto state=data.value(key,Json::object()).value("state","");
  if(state=="pending"||state=="running")return true;
 }
 return filament_service_blocked(data);
}
inline bool Runtime::jog_running(const Json&data,const std::string&head)const{
 if(tool_jog_queue_active_&&tool_busy_head_==head&&!tool_receipt_.empty())return true;
 const auto movement=data.find("extruder_service");
 return movement!=data.end()&&movement->is_object()&&movement->value("head","")==head&&
  (movement->value("state","")=="running"||movement->value("state","")=="pending");
}
inline void Runtime::submit_jog(const Request&request){
 const auto receipt=standalone_.submit(request);
 if(receipt.id.empty()){
  jog_queue_.clear();tool_jog_queue_active_=false;
  const auto mounting=StockToolheadView::mounting_for(*stock_snapshot(),tool_head_);
  const bool docked=mounting=="Not mounted"||mounting=="No head mounted";
  stock_filament_.message(docked?head_label(unsigned(tool_head_))+" is in its dock. Press Mount to pick it up.":receipt.message);return;
 }
 tool_receipt_=receipt.id;
 tool_busy_head_=request.arguments.at("head");
 tool_busy_action_=request.arguments.at("mm").get<int>()<0?"retract":"extrude";
 tool_jog_queue_active_=true;
 if(manual_worker_)manual_worker_->notify();
}
inline void Runtime::tool_action(const std::string&action){
 auto reject=[this,&action](const std::string&why){stock_filament_.message(why);report_rejection(("toolhead "+rejection_value(action)).c_str(),why);};
 if(!tool_mode_active_){reject("Toolhead controls are no longer active.");return;}
 if(filament_procedure_.active()){reject("A filament procedure dialog is active; close it before using toolhead controls.");return;}
 if(nozzle_editor_.active()){reject("The nozzle editor is active; close it before using toolhead controls.");return;}
 if(!stock_filament_.visible()){reject("Toolhead page is no longer visible.");return;}
 if(action=="off"){send_physical_off(tool_head_);return;}
 // Stop acts on the movement live status shows on this head.
 if(action=="stop-jog"){
  jog_queue_.clear();
  const auto movement=stock_snapshot()->value("extruder_service",Json::object());
  const bool live=movement.is_object()&&movement.value("head","")=="h"+std::to_string(tool_head_)&&standalone_.stop_live_step(movement);
  const bool own=!tool_receipt_.empty()&&standalone_.cancel_filament(tool_receipt_);
  if((live||own)&&manual_worker_)manual_worker_->notify();
  return;
 }
 auto held_reason=[this](){return settings_block_machine()?"Wait for the filament settings to finish saving.":"Wait for the current operation to finish.";};
 auto held=[this](const Json&data){return machine_busy(data)||settings_block_machine();};
 update_tool_view();update_stock_edit();
 // Progress reopens the view of an operation that is running right now.
 if(action=="view-operation"){
  const auto data_view=stock_snapshot();const auto&data=*data_view;
  if(tool_receipt_.empty()&&!filament_procedure_.has_result()&&
     filament_procedure_.has_service_result("h"+std::to_string(tool_head_))){
   filament_procedure_.reopen_service(stock_filament_.content(),data,"h"+std::to_string(tool_head_));
  }else if(data.value("toolhead_operation",Json::object()).value("state","")=="running"&&
           data["toolhead_operation"].value("id","")==tool_receipt_&&!tool_receipt_.empty()){
   const auto tool=data.at("toolhead_operation");
   filament_procedure_.open_tracking(stock_filament_.content(),data,tool.at("head"),tool.at("action"),
    {tool.at("id"),"pending",tool.value("message","Changing toolhead")});
  }else if(!tool_receipt_.empty()&&filament_procedure_.has_result())filament_procedure_.reopen_result(stock_filament_.content(),data);
  if(!filament_procedure_.active())return;
  stock_filament_.interaction_blocked(filament_procedure_.active());
  return;
 }
 // Extrude/Retract taps during a movement on this head wait their turn,
 // like XYZ jogs; Stop is its own control.
 if(action=="extrude"||action=="retract"){
  const auto data_view=stock_snapshot();const auto&data=*data_view;
  const auto head="h"+std::to_string(tool_head_);
  if(!data.value("fresh",false)){reject("Waiting for the printer...");return;}
  const auto hold=data.value("openace_hold",Json());
  if(hold.is_object()){
   // Only the held head jogs, through openACE's lend; queued jogs do not apply.
   if(hold_head(hold)!=head){reject(hold_refusal(hold));return;}
   const int mm=action=="retract"?-tool_step_:tool_step_;
   const auto what=head_label(unsigned(tool_head_))+" "+action;
   const auto why=send_hold_run(hold,resume_pause_worker_.get(),1,"OPENACE_JOG",{{"HEAD",head},{"MM",std::to_string(mm)}},
    what,what+" could not be confirmed. Check the head.",true);
   if(!why.empty())reject(why);
   return;
  }
  Request request{"step",data.value("revision",""),data.value("owner",""),{{"head",head},{"mm",action=="retract"?-tool_step_:tool_step_}}};
  if(jog_running(data,head)){
   if(jog_queue_.size()>=16){reject("16 moves are already waiting. Wait for them to finish.");return;}
   jog_queue_.push_back({request,jog_context(data)});return;
  }
  if(held(data)){reject(held_reason());return;}
  submit_jog(request);return;
 }
 if(action=="take-dock"){
  const auto data_view=stock_snapshot();const auto&data=*data_view;
  if(data.value("openace_hold",Json()).is_object()){reject(hold_refusal(data.at("openace_hold")));return;}
  if(held(data)){reject(held_reason());return;}
  const auto mounting=StockToolheadView::mounting_for(data,tool_head_);
  if(mounting=="Attachment unknown"){reject("Could not tell which head is mounted. Check the toolhead and docks.");return;}
  const auto attachment=data.value("attachment",Json::object());
  const auto command=mounting=="Mounted"?"dock":"take";
  Json args={{"head","h"+std::to_string(tool_head_)},{"attached",attachment.value("state","")=="empty"?"none":attachment.value("head","")}};
  const auto receipt=standalone_.submit({command,data.value("revision",""),data.value("owner",""),args});
  tool_receipt_=receipt.id;tool_busy_action_=command;tool_busy_head_=args.at("head").get<std::string>();if(receipt.state=="refused")stock_filament_.message(receipt.message);
  filament_procedure_.open_tracking(stock_filament_.content(),data,tool_busy_head_,command,receipt);
  stock_filament_.interaction_blocked(filament_procedure_.active());return;
 }
 if(action=="filaments"){request(7);return;}
 if(action=="nozzle"){
  {const auto hold=stock_snapshot()->value("openace_hold",Json());if(hold.is_object()){reject(hold_refusal(hold));return;}}
  if(!mode_of(*stock_snapshot()).standalone()&&held(*stock_snapshot())){reject(held_reason());return;}
  nozzle_editor_.update(*stock_snapshot());nozzle_editor_.show(stock_filament_.content(),tool_head_,true);
  stock_filament_.interaction_blocked(nozzle_editor_.active());return;
 }
 if(action=="edit-filament"){request(9+int(tool_head_));return;}
 if(action.compare(0,5,"step:")==0){
  auto value=action.substr(5);if(value=="1"||value=="5"||value=="10"||value=="25"||value=="50")tool_step_=std::stoi(value);return;
 }
 if(action=="target"){
  const auto captured_view=stock_snapshot();const auto&captured=*captured_view;const auto head=tool_head_;
  int current_target=0;for(const auto&h:captured.value("heads",Json::array()))if(h.value("id","")=="h"+std::to_string(head))current_target=h.value("target",0);
  if(!temperature_keypad_.open(stock_filament_.page(),current_target,[this,captured,head](int value){
   return apply_tool_temperature(captured,head,value);
  }))stock_filament_.message("Temperature keypad could not be opened.");
  return;
 }
 if(action=="load"||action=="unload"){
  const auto data_view=stock_snapshot();const auto&data=*data_view;const auto head="h"+std::to_string(tool_head_);
  if(data.value("openace_hold",Json()).is_object()){reject(hold_refusal(data.at("openace_hold")));return;}
  if(held(data)){reject(held_reason());return;}
  const bool paused_direct=paused_direct_filament_for(data,head,action);
  if(action=="load"&&!paused_direct&&!StockToolheadView::ace_managed(data,head)){pending_external_load_=head;request(9+int(tool_head_));return;}
  // ACE slots are chosen on the Filament page.
  if(action=="load"&&StockToolheadView::ace_managed(data,head)){request(7);return;}
  std::string source=(action=="load"||paused_direct)?"external:"+head:"";
  if(action=="unload"&&!paused_direct)for(const auto&item:data.value("heads",Json::array()))
   if(item.value("id","")==head)source=item.value("loaded",Json::object()).value("unload_review_source","");
  if(!filament_procedure_.open(stock_filament_.content(),data,head,action,false,source)){
   const auto&why=filament_procedure_.open_failure();
   reject(why.empty()?"Check the head's filament state and try again.":why);
  }
  stock_filament_.interaction_blocked(filament_procedure_.active());return;
 }
}
inline void Runtime::update_tool_view(const Json&snapshot,bool prepare_filament){
 // Hidden dialogs still own submitted receipts. A running backend movement
 // may also need to bind its receipt after a screen restart.
 auto&ace_controls=stock_filament_.ace_controls();
 if(!prepare_filament&&tool_receipt_.empty()&&!filament_procedure_.active()&&
    !filament_procedure_.has_result()&&!nozzle_editor_.active()&&
    !ace_controls.adoption_operation().is_object()&&
    snapshot.value("extruder_service",Json::object()).value("state","")!="running"&&
    snapshot.value("toolhead_operation",Json::object()).value("state","")!="running"){
  ace_controls.observe_adoption(snapshot);
  return;
 }
 auto data=snapshot;reconcile_operation(data,channel_.latest(),stock_filament_.ace_controls().adoption_operation());stock_filament_.ace_controls().observe_adoption(data);
 const auto movement=data.value("extruder_service",Json::object());
 const bool movement_active=movement.value("state","")=="pending"||movement.value("state","")=="running";
 if(tool_receipt_.empty()&&data.value("fresh",false)&&movement.value("state","")=="running"&&standalone_.resume_step(movement.value("id",""))){
  tool_receipt_=movement.at("id");tool_busy_head_=movement.at("head");tool_busy_action_=movement.value("requested_mm",0.)<0?"retract":"extrude";
 }
 const auto head_change=data.value("toolhead_operation",Json::object());
 const bool head_running=head_change.value("state","")=="running";
 if(tool_receipt_.empty()&&head_running&&standalone_.resume_running_toolhead(head_change.value("id",""))){
  tool_receipt_=head_change.at("id");tool_busy_head_=head_change.at("head");tool_busy_action_=head_change.at("action");
 }
 if(!jog_queue_.empty()&&(!tool_mode_active_||!stock_filament_.visible()||!data.value("fresh",false)||
     filament_procedure_.active()||nozzle_editor_.active()||settings_block_machine()||
     jog_queue_.front().request.arguments.at("head")!="h"+std::to_string(tool_head_)||
     jog_queue_.front().context!=jog_context(data)))jog_queue_.clear();
 data["tool_ui_busy"]={{"queue_jog",jog_running(data,"h"+std::to_string(tool_head_))},{"pending",machine_busy(data)||movement_active},{"action",tool_busy_action_},{"head",tool_busy_head_},{"can_stop_step",manual_worker_&&standalone_.can_stop_step(tool_receipt_)},{"reviewable",head_running||filament_procedure_.has_service_result("h"+std::to_string(tool_head_))}};
 if(filament_procedure_.active()||filament_procedure_.has_result())filament_procedure_.update(data);
 if(nozzle_editor_.active())nozzle_editor_.update(data);
 stock_filament_.interaction_blocked(filament_procedure_.active()||nozzle_editor_.active());
 if(prepare_filament)stock_filament_.tool_data(data,tool_step_,tool_targets_[tool_head_]);
 // Queued jogs left after a movement this screen did not start run next.
 if(tool_receipt_.empty()&&!jog_queue_.empty()&&data.value("fresh",false)&&!machine_busy(data)){
  auto next=std::move(jog_queue_.front());jog_queue_.pop_front();submit_jog(next.request);
 }
 if(tool_receipt_.empty()||!data.value("fresh",false))return;
 auto receipts=data.value("receipts",Json::object());
 // A request whose result never shows up (printer restart, a newer
 // request) stops tracking once nothing is running.
 if(!receipts.contains(tool_receipt_)){
  if(!machine_busy(data)){tool_receipt_.clear();tool_jog_queue_active_=false;}
  return;
 }
 auto result=receipts.at(tool_receipt_);
 // Progress comes from live status; a result is shown only when it failed.
 const auto result_state=result.value("state","");
 if(tool_mode_active_&&(result_state=="refused"||result_state=="failed"||result_state=="unknown"))stock_filament_.message(result.value("message",""));
 if(tool_busy_action_=="load"||tool_busy_action_=="unload"||((tool_busy_action_=="take"||tool_busy_action_=="dock")&&filament_procedure_.has_tool_result()))filament_procedure_.result(result);
 const auto state=result.value("state","");
 if(state=="complete"||state=="refused"||state=="failed"||state=="unknown"){
  tool_receipt_.clear();tool_jog_queue_active_=false;
  if(state!="complete")jog_queue_.clear();
  if(!jog_queue_.empty()){
   auto next=std::move(jog_queue_.front());jog_queue_.pop_front();
   submit_jog(next.request);
  }
 }
}
}}
