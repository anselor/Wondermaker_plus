// SPDX-License-Identifier: GPL-3.0-or-later
// Runtime calibration: vendor worker binding, cancel, guided setup, nozzle scrub, bed level and probe editor.
#pragma once
#include "runtime.hpp"
namespace wmp_ui { namespace native {
inline bool Runtime::begin_stock_calibration(){
 if(!stock_maintenance_allowed())return false;
 const auto data_view=stock_snapshot();const auto&data=*data_view;const auto session=data.value("calibration_session","");
 std::random_device random;std::string request;constexpr char hex[]="0123456789abcdef";
 for(unsigned i=0;i<16;++i){const auto value=random()&255;request+=hex[value>>4];request+=hex[value&15];}
 {std::lock_guard<std::mutex>lock(mutex_);if(calibration_reserved_){report_rejection("calibration START","Calibration is already starting.");return false;}
  scrub_.bind_admitted_locked(request);
  calibration_binding_={this,session,request};calibration_binding_.sequenced=data.value("calibration_attempt_protocol",0)==1;calibration_reserved_=true;calibration_queued_=calibration_running_=calibration_save_sent_=calibration_cancel_requested_=false;}
 if(mode_of(data).standalone())calibration_flow_=StockCalibrationFlow{};
 guide_calibration_=false;calibration_status_.begin(session,request);return true;
}
inline bool Runtime::begin_guide_calibration(void*start_button){
 onboarding_=true;
 const auto selection=GuideCalibrationSelection::read();
 auto refuse=[this](const std::string&reason){report_rejection("setup calibration START",reason);std::lock_guard<std::mutex>lock(mutex_);maintenance_refusal_=reason;return false;};
 if(!stock_)return refuse("Calibration navigation is unavailable. Nothing started.");
 const auto reason=stock_maintenance_reason();if(!reason.empty())return refuse(reason);
 if(!selection.valid()||!selection.initial_status())return refuse("Select at least one calibration, or use Skip to continue setup.");
 const auto heads=*nozzle_scrub_vendor().heads;if(heads<1||heads>4)return refuse("Printer head count is unavailable. Nothing started.");
 selection.copy_selection();
 // The same Prepare choice replays this guide START click. Its ordinary
 // admission path binds the chosen brush flow to the shared worker request.
 if(!scrub_.decided()&&offer_nozzle_scrub(start_button,true))return true;
 if(!begin_stock_calibration()){request_maintenance_refusal();return false;}
 calibration_flow_=StockCalibrationFlow{};guide_calibration_status_.created(nullptr);
 guide_calibration_=true;selection.start();
 try{stock_("auto_checking_page");}catch(...){stock_calibration_enqueue_failed();}
 finish_stock_calibration_start();
 if(!stock_calibration_reserved()){guide_calibration_=false;return refuse("Calibration worker was not queued. Nothing will be retried automatically.");}
 return true;
}
inline bool Runtime::refuse_unbound_guide_calibration_send(std::uintptr_t caller){
 if(!stock_guide_calibration_sender(caller))return false;
 // These retired guide workers are never part of the shared run. A stale
 // worker cannot dispatch motion, saves or a restart without an admission.
 report_rejection("setup calibration command","Retired unbound guide worker; command withheld.");return true;
}
inline bool Runtime::request_calibration_cancel(){
 // Cancel on a request Klipper can no longer answer closes its panel.
 if(printer_stopped(*stock_snapshot())){yield_to_stopped_printer();return false;}
 Json identity;
 {std::lock_guard<std::mutex>lock(mutex_);
  const auto mode=mode_of(status_.data());
  if(!calibration_cancel_worker_||!calibration_reserved_||calibration_save_sent_
     ||!mode.controlled())return false;
  identity={{"session",calibration_binding_.session},{"request",calibration_binding_.request}};
  if(!calibration_cancel_worker_->request(identity))return false;
  calibration_cancel_requested_=true;
 }
 return true;
}
inline bool Runtime::suppress_cancelled_calibration_send(std::uintptr_t caller){
 const auto*b=calibration_invocation();if(!b||b->owner!=this||b->sequence==0)return false;
 bool calibration=false;for(auto address:calibration_senders)if(caller==address){calibration=true;break;}
 if(!calibration)return false;
 std::lock_guard<std::mutex>lock(mutex_);
 if(!calibration_cancel_requested_||b->request!=calibration_binding_.request)return false;
 if(caller==0x4b869c){
  const auto attempt=status_.data().value("calibration_attempt",Json::object());
  const auto cleanup=attempt.value("cancel_cleanup",Json::object());
  // Preserve the existing one early save only after the backend has proved
  // both completed earlier results and complete cleanup. Never a normal save
  // after an unconfirmed cancellation request.
  return !(early_save_available_locked(*b)&&attempt.value("cancel_requested",false)&&cleanup.value("state","")=="complete");
 }
 // Future motion/stage sends are withheld. At the reviewed park boundary,
 // avoid the vendor's quick-stop branch; backend fault/cleanup evidence stays.
 if(caller==offset_park)*nozzle_scrub_vendor().failed=0;
 return true;
}
inline void Runtime::run_stock_calibration_worker(const std::function<void()>&work){
 CalibrationBinding binding;
 {std::lock_guard<std::mutex>lock(mutex_);if(calibration_reserved_&&calibration_queued_&&!calibration_running_){binding=calibration_binding_;calibration_running_=true;}}
 if(binding.owner!=this)return; // No admitted invocation; never execute a duplicate/unbound task.
 const auto*previous=calibration_invocation();calibration_invocation()=&binding;
 auto finish=[&]{calibration_invocation()=previous;std::lock_guard<std::mutex>lock(mutex_);
  if(binding.owner==this&&binding.request==calibration_binding_.request)calibration_reserved_=calibration_queued_=calibration_running_=false;};
 try{work();}catch(...){finish();throw;}finish();
}
inline std::string Runtime::stock_calibration_command_for_worker(std::uintptr_t caller,const std::string&command){
 const auto*b=calibration_invocation();
 // A Maintenance run measures the mesh at the bed temperature chosen on its page.
 const bool bed=caller==bed_level_send&&command=="G29"&&b&&b->owner==this&&b->bed_temperature>0;
 auto wrapped=stock_calibration_command(caller,bed?StockBedTemperature::command(b->bed_temperature):command);
 const bool maintenance=caller>=0x4b7558&&caller<=0x4b869c;
 const bool bound=b&&b->owner==this&&!b->request.empty();
 if(maintenance&&bound&&b->sequenced&&wrapped.find("_WMP_CALIBRATION_COMMAND HEX=")==0)
  wrapped+=" SESSION="+b->session+" REQUEST="+b->request+" SEQUENCE="+std::to_string(b->sequence++);
 if(caller==0x4b869c&&command=="SAVE_CONFIG"&&b&&b->owner==this&&!b->request.empty()){
  if(!b->sequenced)wrapped+=" SESSION="+b->session+" REQUEST="+b->request;
  std::lock_guard<std::mutex>lock(mutex_);if(b->request==calibration_binding_.request)calibration_save_sent_=true;
 }
 return wrapped;
}
inline void Runtime::nozzle_scrub_at_offset_stage(const std::function<void(const std::string&inner)>&send){
 const auto*b=calibration_invocation();if(b&&b->owner==this)scrub_.at_offset_stage(b->request,send);
}
inline bool Runtime::withhold_offset_send(std::uintptr_t caller,const std::function<void(const std::string&inner)>&send){
 const auto*b=calibration_invocation();
 return b&&b->owner==this&&scrub_.withhold_offset_send(caller,b->request,[this,b]{return early_save_available_locked(*b);},send);
}
inline void Runtime::update_stock_calibration(const Json&snapshot){
 auto data=snapshot;
 {std::lock_guard<std::mutex>lock(mutex_);data["maintenance_save_requested"]=calibration_save_sent_;
  decorate_calibration_cancel_locked(data);
  data["maintenance_worker_returned"]=!calibration_reserved_;data["maintenance_scrub_heads"]=scrub_.result_heads_locked();
  data["maintenance_flagged_heads"]=scrub_.result_flagged_heads_locked();data["maintenance_saved_anyway"]=scrub_.result_saved_anyway_locked();
  data["maintenance_recheck_cancelled"]=scrub_.result_cancelled_locked();data["maintenance_restore_failed"]=scrub_.result_restore_failed_locked();}
 calibration_status_.update(data);
}
inline void Runtime::leave_stock_calibration(){
 // Match the verified vendor result-OK cleanup only after its worker returned.
 // Clearing an active status would strand the worker's status switch loop.
 if(!stock_calibration_reserved()){
  auto*status=reinterpret_cast<std::uint32_t*>(0x385fc18);
#ifndef WMP_NATIVE_TEST
  if(*status==14)*status=0;
#else
  (void)status;
#endif
 }
 calibration_status_.created(nullptr);
 const bool guide=guide_calibration_;guide_calibration_=false;
 // DONE closes to this flow's own selection page. It never marks setup
 // complete; Skip continues to the existing explicit filament Finish flow.
 if(stock_)stock_(guide?"guide_calibration_page":"auto_check_prepare_page");
 // stock_ calls the vendor page_to directly, so unified_page_to's
 // auto_check_prepare_page additions are made here.
 if(!guide){install_bed_level_entry();install_bed_temperature();}
}
inline std::string Runtime::calibration_cancel_hold(const Json&data,bool allow_incomplete_retry){
 if(!data.value("maintenance_cancel_requested",false)
    ||(data.value("fresh",false)&&data.value("calibration_session","")!=data.value("maintenance_cancel_session","")))return {};
 const auto attempt=data.value("calibration_attempt",Json::object());const auto cleanup=attempt.value("cancel_cleanup",Json::object());
 if(!data.value("fresh",false)||attempt.value("request","")!=data.value("maintenance_cancel_request","")
    ||(cleanup.value("state","")!="complete"&&cleanup.value("state","")!="incomplete"))return "Waiting for calibration cancellation to be confirmed.";
 if(cleanup.value("state","")=="incomplete"&&!allow_incomplete_retry)return "Calibration cleanup is incomplete. Inspect the printer before continuing setup.";
 return {};
}
inline void Runtime::install_bed_level_entry(){
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 if(!mode_of(data).standalone()||data.value("bed_level",Json::object()).value("protocol",0)!=1)return;
 bed_level_panel_.dispatch=[this](const std::string&action){
  if(action=="OPEN"){
   auto*layer=stock_function<void*(*)(void*)>(lv_disp_get_layer_sys)(nullptr);
   if(bed_level_panel_.create(surface::tab_pane(layer)))update_bed_level(*stock_snapshot());
  }else if(action=="CLOSE"){if(!bed_level_running_)bed_level_panel_.dismiss();}
  else if(action=="STOP"){request_calibration_cancel();update_bed_level(*stock_snapshot());}
  else if(action=="MEASURE")start_bed_level();
 };
 bed_level_panel_.install_entry(stock_function<void*(*)(void*)>(lv_disp_get_scr_act)(nullptr));
}
inline void Runtime::install_bed_temperature(){bed_temperature_.attach(*stock_snapshot());}
inline void Runtime::refresh_bed_temperature(){bed_temperature_.refresh(*stock_snapshot());}
// After a Maintenance START admission, before the vendor queues its worker.
// The gate is read again here: without a published bed limit G29 stays bare.
inline void Runtime::bind_bed_temperature(){
 const int value=bed_temperature_.start_value(*stock_snapshot());
 std::lock_guard<std::mutex>lock(mutex_);
 calibration_binding_.bed_temperature=value;
}
inline void Runtime::start_bed_level(){
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 if(bed_level_running_||!command_worker_||!command_http_||!calibration_cancel_worker_
    ||!mode_of(data).standalone()
    ||data.value("bed_level",Json::object()).value("protocol",0)!=1)return;
 if(!begin_stock_calibration()){request_maintenance_refusal();return;}
 {
  std::lock_guard<std::mutex>lock(mutex_);
  bed_level_binding_=calibration_binding_;calibration_queued_=true;
 }
 const auto binding=bed_level_binding_;
 const auto script="_WMP_BED_LEVEL SESSION="+binding.session+" REQUEST="+binding.request+" SEQUENCE=0";
 bed_level_delivery_.store(1);bed_level_running_=true;
 if(!command_worker_->submit(1,[this,script]{
  try{
   const auto reply=Json::parse(command_http_->post("/printer/gcode/script",Json{{"script",script}}.dump()));
   bed_level_delivery_.store(reply.contains("error")?3:2);
  }catch(...){bed_level_delivery_.store(4);}
 })){
  stock_calibration_enqueue_failed();bed_level_delivery_.store(3);bed_level_running_=false;
 }
 update_bed_level(data);
}
inline void Runtime::update_bed_level(const Json&data){
 if(!bed_level_panel_.open()&&!bed_level_running_)return;
 const bool fresh=mode_of(data).live_standalone();
 auto result=data.value("bed_level",Json::object()).value("result",Json::object());
 const bool matched=fresh&&!bed_level_binding_.request.empty()
  &&result.value("session","")==bed_level_binding_.session
  &&result.value("request","")==bed_level_binding_.request;
 if(!matched)result=Json::object();
 const auto state=result.value("state","");
 const auto delivery=bed_level_delivery_.load();
 if(bed_level_running_){
  const bool restarted=fresh&&data.value("calibration_session","")!=bed_level_binding_.session;
  if(restarted||(delivery!=1&&matched&&(state=="complete"||state=="failed"||state=="stopped"))
     ||(delivery==3&&!matched&&fresh)){
   stock_calibration_enqueue_failed();bed_level_running_=false;
   if(restarted)result["message"]="Klipper restarted. Measure again to get current readings.";
   else if(!matched)result["message"]="The printer refused the bed-leveling request.";
  }else{
   bool cancel_requested=false;
   {std::lock_guard<std::mutex>lock(mutex_);cancel_requested=calibration_cancel_requested_;}
   if(cancel_requested)result["state"]="stopping";
   else if(state!="measuring")result["state"]="preparing";
   if(!fresh||delivery==4)result["message"]="Waiting for the printer to confirm the measurement.";
  }
 }
 if(result.contains("error")&&result.value("message","").empty())result["message"]=result["error"];
 result["fresh"]=fresh;
 bed_level_panel_.update(result);
}
inline void Runtime::open_probe_editor(){
 auto*page=stock_function<void*(*)(void*)>(lv_disp_get_scr_act)(nullptr);
 probe_editor_created(page,[this]{probe_editor_panel_.dismiss();});
}
inline void Runtime::probe_editor_created(void*page,std::function<void()> close){
 probe_editor_panel_.close=std::move(close);
 probe_editor_panel_.submit=[this](const std::string&action,const std::string&step){
  probe_editor_action(action,step);probe_editor_panel_.update(probe_editor_delivery());
 };
 probe_editor_panel_.created(page);probe_editor_panel_.update(probe_editor_delivery());
}
inline bool Runtime::begin_probe_editor(const std::string&request){
 return probe_editor_worker_&&probe_editor_worker_->begin(request,stock_maintenance_allowed());
}
inline bool Runtime::probe_editor_action(const std::string&action,const std::string&step){
 if(action=="START"){
  if(!step.empty())return false;
  std::random_device random;std::string request;const char*hex="0123456789abcdef";
  for(unsigned i=0;i<16;++i){const auto value=random()&255;request+=hex[value>>4];request+=hex[value&15];}
  return begin_probe_editor(request);
 }
 return probe_editor_worker_&&(action=="STOP"?probe_editor_worker_->stop():probe_editor_worker_->act(action,step));
}
inline Json Runtime::probe_editor_delivery(const Json&data){
 auto view=probe_editor_worker_?probe_editor_worker_->result():Json{{"invalidated",true},{"message","Probe editor transport unavailable."}};
 if(view.contains("actions")&&view["actions"].value("START",false)){
  const auto reason=stock_maintenance_reason(data);view["actions"]["START"]=reason.empty();
  if(!reason.empty())view["message"]=reason;
 }
 return view;
}
inline bool Runtime::early_save_available_locked(const CalibrationBinding&b)const{
 const auto now=ui_.now_ms();
 if(!status_.fresh(now))return false;
 const auto attempt=status_.data().value("calibration_attempt",Json::object());
 if(!attempt.is_object()||!attempt.contains("early_save_available")||!attempt["early_save_available"].is_boolean())return false;
 return attempt["early_save_available"].get<bool>()&&attempt.value("session","")==b.session&&attempt.value("request","")==b.request;
}
inline bool Runtime::calibration_cancel_available_locked(const Json&data)const{
 const auto attempt=data.value("calibration_attempt",Json::object());
 const bool stopped=attempt.value("request","")==calibration_binding_.request&&attempt.value("state","")!="pending";
 const auto mode=mode_of(data);
 const auto delivery=calibration_cancel_worker_?calibration_cancel_worker_->result():Json::object();
 const auto binding=delivery.value("binding",Json::object());
 const bool retry=calibration_cancel_requested_&&binding.value("request","")==calibration_binding_.request
   &&!delivery.value("delivery_pending",false)&&!delivery.value("acknowledged",false)
   &&!attempt.value("cancel_requested",false);
 return calibration_cancel_worker_&&calibration_reserved_&&!calibration_save_sent_&&(!calibration_cancel_requested_||retry)&&!stopped
   &&mode.controlled();
}
inline Json Runtime::calibration_cancel_fields_locked(const Json&data){
 Json fields={{"maintenance_cancel_requested",calibration_cancel_requested_},{"maintenance_cancel_request",calibration_binding_.request},
  {"maintenance_cancel_session",calibration_binding_.session},{"maintenance_cancel_available",calibration_cancel_available_locked(data)}};
 if(calibration_cancel_worker_)fields["maintenance_cancel_message"]=calibration_cancel_worker_->result().value("message","");
 return fields;
}
inline void Runtime::decorate_calibration_cancel_locked(Json&data){
 const auto fields=calibration_cancel_fields_locked(data);
 for(auto it=fields.begin();it!=fields.end();++it)data[it.key()]=it.value();
}
}}
