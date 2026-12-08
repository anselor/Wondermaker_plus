// SPDX-License-Identifier: GPL-3.0-or-later
// Runtime Home actions, clearance, bed raise, platform stall, dock rehome and the Home mini panel.
#pragma once
#include "runtime.hpp"
namespace wmp_ui { namespace native {
inline bool Runtime::confirmed_cancel_warning(const std::string&text){
 const auto data_view=stock_snapshot();const auto&data=*data_view;CalibrationBinding binding;
 {std::lock_guard<std::mutex>lock(mutex_);binding=calibration_binding_;}
 return confirmed_calibration_cancel_notice(data,binding.session,binding.request,text);
}
inline bool Runtime::begin_home(unsigned action){
 auto refuse=[this](const std::string&reason){report_rejection("HOME",reason);std::lock_guard<std::mutex>lock(mutex_);maintenance_refusal_=reason;return false;};
 if(action<10||action>14)return false;
 if(home_active_)return refuse("Finish the current homing screen before another request.");
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 if(!command_worker_||!command_http_||!calibration_cancel_worker_||!mode_of(data).standalone()
    ||data.value("homing_operation_protocol",0)!=1||data.value("calibration_cancel_protocol",0)!=2)return refuse("Cancellable homing is unavailable. Check the WM+ backend and connection.");
 if(!begin_stock_calibration()){request_maintenance_refusal();return false;}
 auto*layer=stock_function<void*(*)(void*)>(lv_disp_get_layer_sys)(nullptr);
 if(!home_status_.show(surface::tab_pane(layer))){stock_calibration_enqueue_failed();return refuse("Homing progress could not open. Nothing was sent.");}
 const char*axes[]={"X","Y","X/Y","Z","X/Y/Z"};
 const char*commands[]={"G28 X","G28 Y","G28 X Y","G28 Z","G28"};
 const std::string command=commands[action-10];home_axes_=axes[action-10];home_active_=true;home_terminal_=false;
 CalibrationBinding binding;
 {std::lock_guard<std::mutex>lock(mutex_);binding=calibration_binding_;home_delivery_finished_=false;home_error_.clear();calibration_queued_=true;}
 std::string encoded;constexpr char hex[]="0123456789abcdef";for(unsigned char c:command){encoded+=hex[c>>4];encoded+=hex[c&15];}
 const auto script="_WMP_HOME_COMMAND HEX="+encoded+" SESSION="+binding.session+" REQUEST="+binding.request+" SEQUENCE=0"
   +((action>=13&&data.value("bed_clearance_protocol",0)==1)?" CLEARANCE_RECOVERY=1":"");
 const bool queued=command_worker_->submit(1,[this,binding,script]{
  std::string error;
  try{auto reply=Json::parse(command_http_->post("/printer/gcode/script",Json{{"script",script}}.dump()));
   if(reply.contains("error"))error="Homing command returned an error. Waiting for its bound result.";
  }catch(...){error="Homing delivery is unconfirmed. Waiting for printer status; no retry was sent.";}
  std::lock_guard<std::mutex>lock(mutex_);if(binding.request==calibration_binding_.request){home_delivery_finished_=true;home_error_=error;}
 });
 if(!queued){home_status_.close();home_active_=false;stock_calibration_enqueue_failed();return refuse("Homing was not queued. Nothing was sent.");}
 update_home();return true;
}
inline std::string Runtime::home_control_filament_type(int extruder){
 std::lock_guard<std::mutex>lock(mutex_);
 const auto now=ui_.now_ms();
 if(!status_.display_fresh(now))return "Unknown";
 return native::home_control_filament_type(status_.data(),extruder);
}
inline void Runtime::update_home(const Json&data){
 if(update_platform_stall(data))return;
 const auto attempt=data.value("calibration_attempt",Json::object());
 const bool observed_home=calibration_cancel_worker_&&mode_of(data).live_standalone()
   &&data.value("homing_raw_protocol",0)==1&&data.value("calibration_cancel_protocol",0)==2
   &&attempt.value("operation","")=="home"&&attempt.value("state","")=="pending";
 if(observed_home){
  // Observation sends no G-code. A newly published pending Home replaces an
  // old Home result or lost-response wait. Klipper publishes each run once,
  // so a pending request seen before is an older record and is not adopted.
  const auto session=attempt.value("session",""),request=attempt.value("request","");
  if(session!=data.value("calibration_session","")||session.size()!=32||request.size()!=32
     ||session.find_first_not_of("0123456789abcdef")!=std::string::npos||request.find_first_not_of("0123456789abcdef")!=std::string::npos)return;
  CalibrationBinding previous;{std::lock_guard<std::mutex>lock(mutex_);previous=calibration_binding_;}
  const bool same=session==previous.session&&request==previous.request;
  const bool older=!same&&std::find(home_seen_requests_.begin(),home_seen_requests_.end(),request)!=home_seen_requests_.end();
  const auto seen=[this,&request]{
   if(std::find(home_seen_requests_.begin(),home_seen_requests_.end(),request)!=home_seen_requests_.end())return;
   home_seen_requests_.push_back(request);if(home_seen_requests_.size()>16)home_seen_requests_.pop_front();
  };
  if(same)seen();
  const bool adopt=!older&&(!home_active_||!same)&&!(same&&home_terminal_);
  if(adopt){
   if(!home_active_&&stock_calibration_reserved())return; // Preserve a non-Home worker.
   auto*layer=stock_function<void*(*)(void*)>(lv_disp_get_layer_sys)(nullptr);
   if(!home_status_.show(surface::tab_pane(layer)))return;
   {std::lock_guard<std::mutex>lock(mutex_);
    calibration_binding_={this,session,request};calibration_binding_.sequenced=true;
    calibration_reserved_=true;calibration_queued_=calibration_running_=calibration_save_sent_=calibration_cancel_requested_=false;
    home_delivery_finished_=true;home_error_.clear();}
   home_active_=true;home_terminal_=false;home_axes_=attempt.value("home_axes","X/Y/Z");seen();
  }
 }
 if(!home_active_)return;
 if(home_terminal_){
  if(manual_raise_pending_)update_manual_raise(data);
  else if(!clearance_ticket_.empty())update_clearance(data);
  return;
 }
 CalibrationBinding binding;bool delivered=false,cancel_requested=false,cancel_available=false;std::string error,cancel_message;
 {std::lock_guard<std::mutex>lock(mutex_);binding=calibration_binding_;delivered=home_delivery_finished_;error=home_error_;
  cancel_requested=calibration_cancel_requested_;cancel_available=calibration_cancel_available_locked(data);
  if(cancel_requested&&calibration_cancel_worker_)cancel_message=calibration_cancel_worker_->result().value("message","");}
 const bool fresh=data.value("fresh",false);
 const bool matches=fresh&&attempt.value("session","")==binding.session&&attempt.value("request","")==binding.request
   &&attempt.value("operation","")=="home";
 const bool restarted=fresh&&data.value("calibration_session","")!=binding.session;
 const auto state=matches?attempt.value("state",""):std::string();
 const auto cleanup=attempt.value("cancel_cleanup",Json::object());
 const bool stopped=matches&&(state=="complete"||state=="refused"||(state=="failed"&&(!attempt.value("cancel_requested",false)
   ||cleanup.value("state","")=="complete"||cleanup.value("state","")=="incomplete")));
 if(delivered&&(stopped||restarted)){
  std::lock_guard<std::mutex>lock(mutex_);calibration_reserved_=calibration_queued_=calibration_running_=false;home_terminal_=true;
 }
 const auto recovery=data.value("bed_clearance",Json::object());
 if(home_terminal_&&matches&&state=="failed"&&recovery.value("request","")==binding.request
    &&recovery.value("state","")=="blocked"&&clearance_token(recovery.value("ticket",""))){
  clearance_ticket_=recovery.value("ticket","");
  clearance_confirm_=clearance_rehome_=clearance_confirm_home_=false;
  clearance_delivery_.store(0);
  // The bed-lowering fault is an alert: from the homing pane to the full screen.
  home_status_.show(surface::full_screen(stock_function<void*(*)(void*)>(lv_disp_get_layer_sys)(nullptr)));
  update_clearance(data);
  return;
 }
 if(delivered&&matches&&state=="complete"&&!cancel_requested){
  home_status_.close();home_active_=false;return;
 }
 std::string message="Homing in progress. Cancel stops at the next safe boundary.";
 if(!fresh)message="Printer status is unavailable. Waiting for confirmation; no retry was sent.";
 else if(restarted)message="Klipper restarted. The homing result could not be confirmed. Home again before moving.";
 else if(matches&&state=="complete")message="Homing complete.";
 else if(matches&&(state=="failed"||state=="refused")){
  message=klipper_error_text(attempt.value("error",""));
  if(attempt.value("cancel_requested",false)){
   message+="\n";message+=cleanup.value("state","")=="complete"?"Stopped; position held. No automatic docking was attempted.":"Stop completion is unconfirmed. Inspect the printer before another move.";
  }
 }else if(cancel_requested)message=cancel_message.empty()?"Cancellation requested. Waiting for the printer to stop.":cancel_message;
 else if(!error.empty())message=error;
 home_status_.update("Home "+home_axes_,message,home_terminal_,cancel_available);
}
inline bool Runtime::update_platform_stall(const Json&data){
 if(data.value("bed_clearance_protocol",0)!=1)return false;
 const auto session=data.value("calibration_session","");
 if(data.value("printer_state","")=="shutdown"&&data.value("platform_stall_recovery_pending",false)
    &&clearance_token(session)){
  if(!platform_stall_panel_&&platform_stall_seen_session_!=session){
   if(!home_status_.show(surface::full_screen(stock_function<void*(*)(void*)>(lv_disp_get_layer_sys)(nullptr))))return false;
   platform_stall_panel_=true;platform_stall_seen_session_=session;
   home_active_=home_terminal_=true;clearance_ticket_.clear();platform_restart_delivery_.store(0);
  }
  if(!platform_stall_panel_)return false;
  const auto restart_delivery=platform_restart_delivery_.load();
  const bool waiting=restart_delivery==1||restart_delivery==2;
  const auto restart=[this,session]{
   const auto latest_view=stock_snapshot();const auto&latest=*latest_view;
   if(latest.value("printer_state","")!="shutdown"||!latest.value("platform_stall_recovery_pending",false)
      ||latest.value("calibration_session","")!=session||!command_worker_||!command_http_
      ||platform_restart_delivery_.exchange(1)==1)return;
   if(!command_worker_->submit(1,[this]{
    try{
     const auto reply=Json::parse(command_http_->post("/printer/gcode/script",Json{{"script","FIRMWARE_RESTART"}}.dump()));
     platform_restart_delivery_.store(reply.contains("error")?3:2);
    }catch(...){platform_restart_delivery_.store(4);}
   }))platform_restart_delivery_.store(3);
  };
  const auto close=[this]{home_status_.close();home_active_=platform_stall_panel_=false;};
  home_status_.prompt("Platform lowering error",waiting?"Restarting Klipper …":
   restart_delivery==4?"Restart delivery is unconfirmed. Check the printer before retrying.":
   "Bed lowering stopped. Restart Klipper to review a guarded lift.",
   waiting?"":"RESTART",waiting?std::function<void()>{}:restart,"CLOSE",close);
  return true;
 }
 if(!data.value("fresh",false))return platform_stall_panel_;
 const auto record=data.value("bed_clearance",Json::object());
 const auto ticket=record.value("ticket","");
 if(record.value("origin","")=="platform_stall"&&record.value("state","")=="blocked"
    &&clearance_token(ticket)&&ticket!=clearance_seen_ticket_){
  if(!home_status_.show(surface::full_screen(stock_function<void*(*)(void*)>(lv_disp_get_layer_sys)(nullptr))))return false;
  {
   std::lock_guard<std::mutex>lock(mutex_);
   if(calibration_binding_.session!=session)
    calibration_reserved_=calibration_queued_=calibration_running_=false;
  }
  platform_stall_panel_=false;home_active_=home_terminal_=true;
  clearance_ticket_=clearance_seen_ticket_=ticket;
  clearance_confirm_=clearance_rehome_=clearance_confirm_home_=false;
  clearance_delivery_.store(0);
  update_clearance(data);
  return true;
 }
 if(platform_stall_panel_){
  platform_stall_panel_=false;
  if(data.value("bed_raise_available",false)){
   home_status_.prompt("Platform lowering error","Klipper is ready. Raise the bed 25 mm to clear what jammed it.",
    "Raise bed 25 mm",[this]{begin_manual_raise();},"CLOSE",[this]{home_status_.close();home_active_=false;});
   return true;
  }
  home_status_.prompt("Platform lowering error","Klipper is ready. A guarded lift could not be offered.",
   "CLOSE",[this]{home_status_.close();home_active_=false;});
  return true;
 }
 return false;
}
inline void Runtime::begin_manual_raise(){
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 if(manual_raise_pending_||clearance_delivery_.load()==1||!command_worker_||!command_http_)return;
 if(!data.value("fresh",false)||!data.value("bed_raise_available",false)){
  std::lock_guard<std::mutex>lock(mutex_);maintenance_refusal_="Raise bed is offered only after the bed fails to lower.";return;
 }
 if(!home_active_&&!home_status_.show(surface::full_screen(lv::fn<void*(*)(void*)>(lv_disp_get_layer_sys)(nullptr))))return;
 home_active_=home_terminal_=true;platform_stall_panel_=false;
 clearance_ticket_.clear();clearance_confirm_=clearance_rehome_=clearance_confirm_home_=false;clearance_delivery_.store(0);
 manual_raise_pending_=true;manual_raise_error_.clear();manual_raise_seen_=clearance_mark(data.value("bed_clearance",Json::object()));
 manual_raise_delivery_.store(1);
 if(!command_worker_->submit(1,[this]{
  try{
   const auto reply=Json::parse(command_http_->post("/printer/gcode/script",Json{{"script","_WMP_RAISE_BED_CLEARANCE CLEAR_MM=25"}}.dump()));
   if(reply.contains("error")){
    std::lock_guard<std::mutex>lock(mutex_);
    manual_raise_error_=reply.at("error").is_object()?reply.at("error").value("message",""):std::string();
    manual_raise_delivery_.store(3);
   }else manual_raise_delivery_.store(2);
  }catch(...){manual_raise_delivery_.store(4);}
 }))manual_raise_delivery_.store(3);
 update_manual_raise(data);
}
inline void Runtime::update_manual_raise(const Json&data){
 const std::string title="Raise bed for clearance";
 const auto close=[this]{home_status_.close();home_active_=manual_raise_pending_=false;};
 const auto record=data.value("bed_clearance",Json::object());
 const auto ticket=record.value("ticket","");
 // The fault offer's record moved on (the lift took it): follow it like any clearance.
 const auto origin=record.value("origin","");
 if(data.value("fresh",false)&&(origin=="platform_stall"||origin=="bottom_switch")
    &&clearance_token(ticket)&&clearance_mark(record)!=manual_raise_seen_){
  manual_raise_pending_=false;clearance_ticket_=clearance_seen_ticket_=ticket;
  update_clearance(data);return;
 }
 const auto delivery=manual_raise_delivery_.load();
 if(delivery==3){
  std::string why;{std::lock_guard<std::mutex>lock(mutex_);why=manual_raise_error_;}
  const auto prefix=std::string("Error: ");if(why.compare(0,prefix.size(),prefix)==0)why.erase(0,prefix.size());
  home_status_.prompt(title,why.empty()?"The printer did not raise the bed. Check that it is idle and a head is mounted.":why,"CLOSE",close);
  return;
 }
 if(delivery==4){home_status_.prompt(title,"The raise request was not confirmed. Check the printer before trying again.","CLOSE",close);return;}
 home_status_.prompt(title,"Starting the lift.","");
}
inline std::string Runtime::clearance_mark(const Json&record){
 const auto sequence=record.value("sequence",Json());
 return record.value("ticket","")+"#"+(sequence.is_number_integer()?std::to_string(sequence.get<long long>()):std::string());
}
inline bool Runtime::clearance_token(const std::string&ticket){
 return ticket.size()==32&&ticket.find_first_not_of("0123456789abcdef")==std::string::npos;
}
inline double Runtime::clearance_lift_distance(const Json&record){
 const auto raised=record.value("raised_mm",0.0);
 const auto origin=record.value("origin","");
 if((origin=="platform_stall"||origin=="bottom_switch")&&raised<25.)return 25.-raised;
 return raised<150.?150.-raised:25.;
}
inline void Runtime::submit_clearance(const Json&record,bool home){
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 if(!data.value("fresh",false)
    ||data.value("bed_clearance",Json::object())!=record||clearance_delivery_.load()==1)return;
 const auto ticket=record.value("ticket","");
 if(ticket!=clearance_ticket_||!clearance_token(ticket))return;
 const auto remaining=clearance_lift_distance(record);
 const auto sequence=" SEQUENCE="+std::to_string(record.value("sequence",0));
 const auto script=home?"_WMP_HOME_Z_BOTTOM RECOVERY_TICKET="+ticket+" CONFIRM=1"+sequence:
   "_WMP_RAISE_BED_CLEARANCE TICKET="+ticket+" CONFIRM=1 CLEAR_MM="+std::to_string(remaining)+sequence;
 clearance_before_=record;clearance_rehome_=home;clearance_confirm_=clearance_confirm_home_=false;
 clearance_delivery_.store(1);
 if(!command_worker_||!command_http_||!command_worker_->submit(1,[this,script]{
  try{
   const auto reply=Json::parse(command_http_->post("/printer/gcode/script",Json{{"script",script}}.dump()));
   clearance_delivery_.store(reply.contains("error")?3:2);
  }catch(...){clearance_delivery_.store(4);}
 }))clearance_delivery_.store(3);
 update_clearance(data);
}
inline void Runtime::stop_clearance(){
 if(!off_worker_||!off_http_||!clearance_token(clearance_ticket_)||clearance_stop_delivery_.exchange(true))return;
 // Klipper stops the lift running now; the body names nothing.
 if(!off_worker_->submit(0,[this]{
  try{off_http_->post("/printer/wmp/bed_clearance/stop","{}");}catch(...){}
  clearance_stop_delivery_.store(false);
 }))clearance_stop_delivery_.store(false);
}
inline void Runtime::update_clearance(const Json&data){
 const std::string title="Raise bed for clearance";
 const auto close=[this]{home_status_.close();home_active_=false;clearance_ticket_.clear();};
 const auto record=data.value("bed_clearance",Json::object());
 const bool fresh=data.value("fresh",false);
 const auto delivery=clearance_delivery_.load();
 if(!fresh){
  home_status_.prompt(title,"Waiting for printer status.",
                      "STOP",[this]{stop_clearance();},{},{},true);
  return;
 }
 if(record.value("ticket","")!=clearance_ticket_){
  if(clearance_rehome_&&delivery==1)
   home_status_.prompt(title,"Homing the bed at the bottom switch.","");
  else
   home_status_.prompt(title,"The recovery request ended. Check the printer before moving.","CLOSE",close);
  return;
 }
 const auto state=record.value("state","");
 const bool active=state=="raising"||state=="stopping";
 if(active){
  const auto message="Raising bed for clearance\n"+std::to_string(int(record.value("raised_mm",0.0)))+
    " of "+std::to_string(int(record.value("target_mm",0.0)))+" mm";
  if(state=="stopping")home_status_.prompt(title,"Stopping after the current lift segment.","");
  else home_status_.prompt(title,message,"STOP",[this]{stop_clearance();},{},{},true);
  return;
 }
 if(state=="homed"&&clearance_rehome_&&data.value("z_reference_valid",false)){
  home_status_.prompt(title,"Z homing complete.","DONE",close);
  return;
 }
 if(state=="homing"||delivery==1||(delivery==2&&record==clearance_before_)){
  home_status_.prompt(title,clearance_rehome_?"Homing the bed at the bottom switch.":"Waiting for the guarded lift to start.","");
  return;
 }
 if(delivery==4&&record==clearance_before_){
  home_status_.prompt(title,"Delivery is unconfirmed. Check printer status before retrying.","CLOSE",close);
  return;
 }
 if(clearance_confirm_home_){
  home_status_.prompt(title,"Confirm the debris and your hands are clear before lowering the bed.",
   "HOME Z",[this,record]{submit_clearance(record,true);},"BACK",[this]{clearance_confirm_home_=false;update_clearance(*stock_snapshot());});
  return;
 }
 if(clearance_confirm_){
  const auto amount=int(std::ceil(clearance_lift_distance(record)));
  home_status_.prompt(title,"Warning: Z is unhomed. The printer may home X/Y before raising the bed.\n"
   "Confirm "+std::to_string(amount)+" mm of clear upward travel and a clear carriage path. "
   "Keep hands clear, watch the bed throughout, and be ready to tap STOP.",
   "START LIFT",[this,record]{submit_clearance(record,false);},"BACK",[this]{clearance_confirm_=false;update_clearance(*stock_snapshot());});
  return;
 }
 const auto confirm=[this]{clearance_confirm_=true;update_clearance(*stock_snapshot());};
 const auto confirm_home=[this]{clearance_confirm_home_=true;update_clearance(*stock_snapshot());};
 if(state=="blocked")
  home_status_.prompt(title,delivery==3?"The lift was refused. Check the carriage position and mounted head.":
   record.value("origin","")=="platform_stall"?
     "Klipper restarted after the platform lowering error. Check clearance before raising the bed.":
     "The bed could not reach the bottom switch. Something may be blocking it.","RAISE BED",confirm,"CLOSE",close);
 else if(state=="clear"){
  // A lift that reached its target says how far; a STOP says it stopped.
  const auto raised=int(record.value("raised_mm",0.0)+0.5);
  const bool reached=record.value("result","")!="stopped"&&record.value("target_mm",0.0)>0&&
   record.value("raised_mm",0.0)+0.05>=record.value("target_mm",0.0);
  home_status_.prompt(title,delivery==3?"The requested move was refused. Check the printer.":
   reached?"Bed raised "+std::to_string(raised)+" mm. Clear the debris below the bed.":
   "Bed stopped. Clear the debris below the bed.","HOME Z",confirm_home,"RAISE MORE",confirm);
 }
 else if(state=="probe_already_triggered")
  home_status_.prompt(title,"The nozzle probe was already triggered before the next lift segment. Check the nozzle and plate before retrying.",
   "RETRY LIFT",confirm,"CLOSE",close);
 else if(state=="probe_unsettled")
  home_status_.prompt(title,"The bed sensor would not settle. Restart and try again, or raise the bed from Fluidd.",
   "RETRY LIFT",confirm,"CLOSE",close);
 else if(state=="contact")
  home_status_.prompt(title,"The nozzle probe triggered. Inspect the plate and clear the debris before homing.",
   "HOME Z",confirm_home,"CLOSE",close);
 else
  home_status_.prompt(title,"Bed recovery stopped because of a motion fault.","CLOSE",close);
}
inline Json Runtime::dock_rehome_offer(const Json&data){
 if(!data.value("fresh",false)||!mode_of(data).standalone()||
    data.value("job",Json::object()).value("state","")!="paused")return Json();
 const auto offer=data.value("toolchange_pause",Json::object()).value("dock_rehome",Json::object());
 if(!offer.is_object()||offer.value("state","")!="needs_clearance")return Json();
 const auto head=offer.value("head","");
 if(head.size()!=2||head[0]!='h'||head[1]<'0'||head[1]>'3')return Json();
 return offer;
}
inline void Runtime::update_dock_rehome(const Json&data,bool allow){
 // The offer and its result are keyed on the fault Klipper holds and on the
 // result state, never on request ids (Klipper part 2 drops them).
 const auto offer=dock_rehome_offer(data);
 std::string request;
 if(offer.is_object()){auto fault=offer;fault.erase("request");request=fault.dump();}
 if(!allow){dock_rehome_notice_.close();dock_rehome_prompt_.clear();return;}
 if(!dock_rehome_prompt_.empty()&&dock_rehome_prompt_!=request){
  dock_rehome_notice_.close();dock_rehome_prompt_.clear();
 }
 if(!offer.is_object()&&!dock_rehome_notice_.active())dock_rehome_shown_.clear(); // A later fault prompts again.
 auto*layer=stock_function<void*(*)(void*)>(lv_disp_get_layer_sys)(nullptr);
 std::string message;
 {std::lock_guard<std::mutex>lock(mutex_);message.swap(dock_rehome_message_);}
 if(dock_rehome_waiting_.empty())message.clear();
 if(!dock_rehome_waiting_.empty()&&data.value("fresh",false)){
  const auto pause=data.value("toolchange_pause",Json::object());
  const auto result=pause.value("dock_rehome_result",Json::object());
  const auto state=result.value("state","");
  // A result that appeared after the press (dock_rehome_waiting_ holds the
  // result seen at the press), or the fault was cleared with a final result.
  if((state=="complete"||state=="failed")&&(result.dump()!=dock_rehome_waiting_||!offer.is_object())){
   message=state=="complete"?"X and Y rehomed. Use Resume to retry the tool change.":
     "XY rehoming failed. The print remains paused.";
   dock_rehome_waiting_.clear();
  }else if(pause.empty()||data.value("job",Json::object()).value("state","")!="paused")
   dock_rehome_waiting_.clear();
  // Seen running (or any other change): the next final state is this run's,
  // even when it equals the result shown before the press.
  else if(result.is_object()&&!result.empty())dock_rehome_waiting_=result.dump();
 }
 if(!message.empty()){
  if(!request.empty())dock_rehome_shown_=request;
  dock_rehome_prompt_.clear();dock_rehome_notice_.show(surface::full_screen(layer),message);
  return;
 }
 if(request.empty()||dock_rehome_pending_.load()||request==dock_rehome_shown_||dock_rehome_notice_.active())return;
 if(!command_worker_||!command_http_)return;
 const auto head=offer["head"].get<std::string>();
 dock_rehome_notice_.confirmed=[this,offer,request]{
  dock_rehome_prompt_.clear();
  if(dock_rehome_offer(*stock_snapshot())!=offer)return;
  // Klipper rehomes for the paused dock fault it holds now; the offer
  // check above keeps this press tied to the fault the prompt showed.
  const auto script=std::string("_WMP_DOCK_REHOME_XY");
  dock_rehome_waiting_=stock_snapshot()->value("toolchange_pause",Json::object()).value("dock_rehome_result",Json::object()).dump();
  dock_rehome_pending_.store(true);
  if(!command_worker_->submit(1,[this,offer,script]{
   std::string message="The paused dock fault changed. No movement was sent.";
   if(dock_rehome_offer(*stock_snapshot())==offer)try{
    const auto reply=Json::parse(command_http_->post("/printer/gcode/script",Json{{"script",script}}.dump()));
    message=reply.contains("error")?"XY rehoming was refused or failed. The print remains paused.":"";
   }catch(...){
    // The synchronous RPC can time out while XY homing is still running.
    // Its bound backend result remains authoritative.
    message.clear();
   }
   {std::lock_guard<std::mutex>lock(mutex_);dock_rehome_message_=message;}
   dock_rehome_pending_.store(false);
  })){
   std::lock_guard<std::mutex>lock(mutex_);
   dock_rehome_message_="XY rehoming could not be queued. No movement was sent.";
   dock_rehome_pending_.store(false);
  }
 };
 dock_rehome_notice_.dismissed=[this]{dock_rehome_prompt_.clear();};
 if(dock_rehome_notice_.show(surface::full_screen(layer),
    "Confirm "+head_label(head)+" is clear of the dock and the X/Y travel path is clear. "
    "Stay with the printer while it rehomes. The print will remain paused.","REHOME X/Y")){
  dock_rehome_shown_=dock_rehome_prompt_=request;
 }
}
inline void Runtime::update_home(const Json&data,bool data_changed){
#if defined(__aarch64__)
 if(!verified_||!data.is_object()){mini_.clear();return;}
 mini_.update(data,*reinterpret_cast<void*volatile*>(0x386cec0),*reinterpret_cast<void*volatile*>(0x386cfa8),data_changed);
#else
 (void)data;(void)data_changed;
#endif
}
}}
