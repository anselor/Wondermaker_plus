// SPDX-License-Identifier: GPL-3.0-or-later
// Runtime print pause, resume, cancel, completion and recovery holds.
#pragma once
#include "runtime.hpp"
#include "resume_command.hpp"
namespace wmp_ui { namespace native {
inline std::string Runtime::resume_command(){
 const auto snapshot_view=stock_snapshot();const auto&snapshot=*snapshot_view;
 const auto command=resume_command_for(snapshot);
 if(command.empty())navigation_refused("Waiting for printer status. Press Resume again when connected.");
 return command;
}
inline std::string Runtime::main_resume_hold(){
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 const auto operation=filament_pause_context(data);
 resume_pause_displayed_=operation;
 if(!operation.is_null()&&filament_pause_stopping(data))return "PAUSE NOW";
 if(!operation.is_null()&&operation==resume_pause_requested_&&!filament_pause_refused(operation))return "PAUSING";
 if(resume_pause_worker_&&!operation.is_null()&&data.value("openace_resuming","")=="filament")return "PAUSE";
 return openace_resume_hold(data);
}
inline bool Runtime::pause_filament_change(){
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 const bool recovering=data.value("openace_resuming","")=="filament";
 const auto operation=filament_pause_context(data);
 // No change is running: the stock Pause pauses the print, even when Home
 // still shows the caption drawn during a change that just finished.
 if(operation.is_null())return recovering;
 const bool stopping=filament_pause_stopping(data);
 if(!resume_pause_worker_||(operation==resume_pause_requested_&&!stopping&&!filament_pause_refused(operation)))return true;
 // A press pauses the change running now, even when the caption was drawn
 // for the one before it; it is rechecked against live status before dispatch.
 {
  std::lock_guard<std::mutex>lock(mutex_);
  resume_pause_notice_operation_=Json();
  resume_pause_refused_=false;
 }
 if(resume_pause_worker_->submit(0,[this,operation,stopping]{
  const auto current_view=stock_snapshot();const auto&current=*current_view;
  if(filament_pause_context(current)!=operation||(stopping&&!filament_pause_stopping(current)))return;
  try{
   const auto body=Json{{"id",operation.at("id")},{"reason","Paused during filament change"},{"intent","pause"}};
   const auto reply=Json::parse(off_http_->post("/printer/openace/abort",body.dump())).at("result");
   const auto accepted=reply.value("aborting",reply.value("accepted",false));
   if(!accepted)set_resume_pause_notice(operation,"Pause was refused. The filament change is still running.",true);
  }catch(...){
   set_resume_pause_notice(operation,"Waiting for confirmation that the filament change paused.");
  }
 }))resume_pause_requested_=operation;
 else set_resume_pause_notice(operation,"Pause was not sent. Try again.",true);
 return true;
}
inline bool Runtime::send_resume(){
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 const bool ace=mode_of(data).live_openace()&&
   data.value("job",Json::object()).value("state","")=="paused";
 const auto hold=openace_resume_hold(data);
 if(!hold.empty()){
  navigation_refused(hold=="RESUMING"?"The print is already resuming.":"Reconnect the ACE unit to resume.");
  return false;
 }
 const auto command=resume_command();
 if(command.empty()||!calibration_sender_||!calibration_sender_(command))return false;
 if(ace){
  std::lock_guard<std::mutex>lock(mutex_);
  resume_request_session_=data.value("session","");
  resume_request_job_=data.value("job",Json::object()).value("id","");
  resume_request_until_=ui_.now_ms()+3000;
 }
 return true;
}
inline std::string Runtime::openace_warning_caption(){
 std::lock_guard<std::mutex> lock(mutex_);
 const auto now=ui_.now_ms();
 return status_.current(now)?stock_openace_warning_caption(status_.data()):std::string();
}
inline bool Runtime::openace_command_error(const char*text){
 const auto message=openace_command_error_text(text);
 if(message.empty()||!openace_command_error_owned(*stock_snapshot()))return false;
 std::lock_guard<std::mutex>lock(mutex_);openace_refusal_=message;
 return true;
}
inline bool Runtime::stock_runout_warning_obsolete(const char*text){
 const int head=stock_runout_head(text);
 if(head<0)return false;
 std::lock_guard<std::mutex>lock(mutex_);
 return status_.received()>=0&&stock_runout_notice_obsolete(head,status_.data());
}
inline bool Runtime::backend_runout_owned(){
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 return openace_runout_transition(data)||(mode_of(data).live_standalone()
  &&data.value("filament_runout_protocol",0)==1);
}
inline bool Runtime::standalone_mapping_owned(){
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 return mode_of(data).live_standalone();
}
inline Json Runtime::retired_openace_warnings(){
 std::lock_guard<std::mutex>lock(mutex_);
 const auto now=ui_.now_ms();
 if(!status_.fresh(now)
    ||!mode_of(status_.data()).openace())return Json::array();
 return status_.data().value("retired_warnings",Json::array());
}
inline void Runtime::note_stock_pause_request(){
 std::lock_guard<std::mutex>lock(mutex_);
 const auto now=ui_.now_ms();
 if(!status_.current(now))return;
 const auto job=paused_swap_job(status_.data());
 if(!job.empty()){
  pause_swap_job_=job;
  pause_swap_notice_.store(true);
 }
}
inline std::string Runtime::home_activity_caption(){
 std::lock_guard<std::mutex>lock(mutex_);
 const auto now=ui_.now_ms();
 if(!status_.fresh(now))return {};
 if(pause_waiting_for_swap())return "Pausing after the filament change...";
 const auto pause=filament_pause_context(status_.data());
 if(!pause.is_null()&&filament_pause_stopping(status_.data()))
  return "Finishing pullback…";
 if(!pause.is_null()&&pause==resume_pause_notice_operation_&&now<resume_pause_notice_until_)
  return resume_pause_notice_;
 if(!pause.is_null()&&pause==resume_pause_requested_&&
    !(pause==resume_pause_notice_operation_&&resume_pause_refused_))return "Pausing...";
 const auto caption=openace_home_operation_caption(status_.data());
 if(!caption.empty())return caption;
 const auto job=status_.data().value("job",Json::object());
 if(now<resume_request_until_&&mode_of(status_.data()).openace()&&
    status_.data().value("session","")==resume_request_session_&&job.value("state","")=="paused"&&
    job.value("id","")==resume_request_job_)return "Requesting resume...";
 return {};
}
inline bool Runtime::route_print_cancel(){
 if(!cancel_worker_){
  if(calibration_sender_)calibration_sender_("CANCEL_PRINT");
  show_cancel_.store(true);return true;
 }
 if(cancel_resolution_worker_&&cancel_worker_->can_reopen_saved_result()){
  const auto resolution=cancel_resolution_worker_->result();
  if(resolution.value("available",false)&&
     resolution.value("cancel",Json::object()).value("state","")=="unknown"){
   show_cancel_.store(true);
   return true;
  }
 }
 cancel_worker_->request();
 show_cancel_.store(true);return true;
}
inline Json Runtime::completed_print_summary(){
 std::lock_guard<std::mutex> lock(mutex_);
 const auto now=ui_.now_ms();
 if(!status_.fresh(now))return Json();
 return status_.data().value("completed_print",Json());
}
inline bool Runtime::request_completed_thumbnail(const std::string&file,std::uint64_t generation,const Json&revision){
 if(!preview_worker_||!preview_http_||!preview_path(file))return false;
 return preview_worker_->submit(1,[this,file,generation,revision]{
  const auto reply=preview_http_->get(metadata_query(file));
  if(!wmp_openace::ScreenModel::acceptable_payload(reply))return;
  const auto metadata=Json::parse(reply).at("result");
  const auto roots=Json::parse(preview_http_->get("/server/files/roots")).at("result");
  if(!roots.is_array()||roots.size()>=32)return;
  for(const auto&entry:roots)if(entry.value("name","")=="gcodes"){
   const auto root=entry.at("path").get<std::string>();
   if(!completed_file_matches(root,file,metadata,revision))return;
   auto thumbnail=thumbnails_.load(root,file,metadata);
   if(!completed_file_matches(root,file,metadata,revision))return;
   std::lock_guard<std::mutex> lock(mutex_);
   completed_thumbnail_=std::move(thumbnail);
   completed_thumbnail_generation_=generation;
   break;
  }
 });
}
inline Json Runtime::completed_thumbnail(std::uint64_t generation){
 std::lock_guard<std::mutex> lock(mutex_);
 return generation==completed_thumbnail_generation_?completed_thumbnail_:Json();
}
inline std::string Runtime::stopped_job_file(){
 const auto data_view=stock_snapshot();const auto&data=*data_view;const auto job=data.value("job",Json::object());
 const auto path=job.value("id","");
 // Stock cancellation clears its browser filename before creating the
 // stopped popup. Only fresh terminal job evidence can replace that filename.
 if(!data.value("fresh",false)||job.value("state","")!="idle"||!preview_path(path))return {};
 return path;
}
inline void Runtime::native_continue_started(std::function<void()>done){
 native_continue_previous_id_=recovery_worker_?recovery_worker_->result().value("id",""):"";
 native_continue_done_=std::move(done);
}
inline void Runtime::finish_native_continue(const Json&result,const std::string&owned_id){
 const auto receipt=result.value("receipt",Json::object());
 const auto continuation=receipt.value("continuation",Json::object()).value("state","");
 if(native_continue_done_&&result.value("fresh",false)&&!result.value("id","").empty()
    &&result.value("id","")==owned_id&&result.value("id","")!=native_continue_previous_id_&&receipt.value("state","")=="complete"
    &&(continuation=="started"||continuation=="paused"||continuation=="complete")){
  auto done=std::move(native_continue_done_);native_continue_done_=nullptr;done();
 }
}
inline bool Runtime::select_recovery(unsigned version,const std::string&file,const std::string&checkpoint,
                     const std::string&checkpoint_hash,const std::string&job_hash){
 if(version!=1&&version!=2)return false;
 if(!recovery_worker_||!recovery_worker_->select_native(version,file,checkpoint,checkpoint_hash,job_hash))return false;
 blocked_recovery_reason_.store(0);
 show_recovery_.store(true);return true;
}
inline void Runtime::finish_native_discard(const Json&r){
 if(native_discard_done_&&retirement_view_id_==recovery_display_id_&&!retirement_view_id_.empty()
    &&r.value("state","")=="complete"&&r.value("fresh",false)&&!r.value("restored",false)){
  auto done=std::move(native_discard_done_);native_discard_done_=nullptr;done();
 }
}
inline bool Runtime::native_discard_blocks_prompt(){
 // An external LVGL teardown is not DISCARD. Once its presentation is gone,
 // a fresh explicit prompt action must not be trapped by that old UI owner.
 if(native_discard_done_&&!show_recovery_.load()&&!recovery_progress_.active()){
  retirement_worker_->cancel_review();native_discard_done_=nullptr;
  blocked_recovery_reason_.store(0);retirement_view_id_.clear();
 }
 return native_discard_active();
}
inline bool Runtime::request_native_discard(std::function<void()>done){
 if(native_discard_done_)return true;
 if(!retirement_worker_)return false;
 retirement_view_id_.clear();native_discard_done_=std::move(done);
 blocked_recovery_reason_.store(3);show_recovery_.store(true);return true;
}
inline bool Runtime::request_recovery_review(unsigned reason){
 if((reason!=1&&reason!=2)||!retirement_worker_||!retirement_worker_->result().value("available",false))return false;
 blocked_recovery_reason_.store(reason);show_recovery_.store(true);return true;
}
inline bool Runtime::filament_pause_refused(const Json&operation){
 std::lock_guard<std::mutex>lock(mutex_);
 return resume_pause_refused_&&resume_pause_notice_operation_==operation;
}
inline void Runtime::set_resume_pause_notice(const Json&operation,const std::string&message,bool refused){
 std::lock_guard<std::mutex>lock(mutex_);
 resume_pause_notice_operation_=operation;
 resume_pause_notice_=message;
 resume_pause_refused_=refused;
 resume_pause_notice_until_=ui_.now_ms()+5000;
}
inline bool Runtime::filament_pause_stopping(const Json&data){
 const auto operation=data.value("openace_progress",Json::object()).value("operation",Json());
 return operation.is_object()&&operation.value("stopping",Json())==true;
}
inline Json Runtime::filament_pause_context(const Json&data){
 if(!data.value("fresh",false)||!mode_of(data).openace())return Json();
 const auto job=data.value("job",Json::object()),progress=data.value("openace_progress",Json::object());
 const auto state=job.value("state","");
 const bool recovering=state=="paused"&&data.value("openace_resuming","")=="filament";
 const auto preparation=data.value("print_preparation",Json::object());
 if(!recovering&&(state!="printing"||preparation.value("active",false)))return Json();
 const auto session=data.value("session",""),job_id=job.value("id","");
 if(session.empty()||job_id.empty()||progress.value("session","")!=session)return Json();
 const auto op=progress.value("operation",Json());
 if(!op.is_object()||op.value("kind","")!="select"||!op.value("result",Json(false)).is_null())return Json();
 const auto id=op.value("id","");
 if(id.empty()||id.size()>96||id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)
  return Json();
 return {{"session",session},{"job",job_id},{"id",id}};
}
inline std::string Runtime::openace_resume_hold(const Json&data){
 if(!mode_of(data).openace()||data.value("job",Json::object()).value("state","")!="paused")return {};
 if(!data.value("openace_resuming","").empty()||resume_request_waiting(data))return "RESUMING";
 return openace_resume_disconnected(data.value("openace_pause_attention",Json()))?"RESUME":"";
}
inline bool Runtime::resume_request_waiting(const Json&data){
 std::lock_guard<std::mutex>lock(mutex_);
 if(!resume_request_until_)return false;
 const auto job=data.value("job",Json::object());
 if(ui_.now_ms()>=resume_request_until_||!data.value("fresh",false)||
    !mode_of(data).openace()||data.value("session","")!=resume_request_session_||
    job.value("state","")!="paused"||job.value("id","")!=resume_request_job_||
    !data.value("openace_resuming","").empty())resume_request_until_=0;
 return resume_request_until_!=0;
}
}}
