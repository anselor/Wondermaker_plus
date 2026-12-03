// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../../openace-compat/screen1113/source/client/worker_bridge.hpp"
#include "../model.hpp"
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
namespace wmp_ui { namespace native {
// Print Stop on its own HTTP transport, so it never waits behind a service
// command. Every press sends plain CANCEL_PRINT; Klipper routes it to the
// managed cancel or to openACE's stop. While an openACE swap is running the
// swap is aborted first: a deferred abort lets the pull-back finish, and a
// second press (Stop Now) aborts it immediately before CANCEL_PRINT.
class PrintCancelWorker {
 using Clock=std::chrono::steady_clock;
 wmp_openace::HttpPort&http_;mutable std::mutex mutex_;std::condition_variable wake_;
 Json helper_=Json::object(),stats_=Json::object(),result_=Json::object();
 Clock::time_point intent_sent_at_{};bool fresh_=false,quit_=false,queued_=false,busy_=false;
 std::string running_select_,intent_select_;bool intent_active_=false;
 unsigned serial_=0;std::thread thread_;
 bool clear_queued_=false,clearing_=false,clear_complete_=false;std::string clear_message_;
 bool pullback_pending_=false,pullback_stopping_=false,abort_queued_=false,force_abort_queued_=false;
 std::string owner_()const{return helper_.value("afc_metadata",Json::object()).value("owner","");}
 // Clearing a cancelled job only needs the live print state.
 bool can_clear()const{
  return fresh_&&owner_()=="standalone"&&!queued_&&!busy_&&!clearing_&&
   stats_.value("state","")=="cancelled"&&
   helper_.value("print_submission",Json::object()).value("state","")!="pending";
 }
 static std::string active_select(const Json&progress,const Json&stats){
  const auto state=stats.value("state","");
  if((state!="printing"&&state!="paused")||!progress.is_object())return {};
  const auto op=progress.value("operation",Json());
  if(!op.is_object()||op.value("kind",Json())!="select"||!op.value("result",Json(false)).is_null())return {};
  const auto id=op.value("id",Json());
  if(!id.is_string())return {};
  const auto token=id.get<std::string>();
  if(token.size()>96||token.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)return {};
  return token;
 }
 void loop()noexcept{
  for(;;){bool clear=false,abort=false,force=false;
   {std::unique_lock<std::mutex>lock(mutex_);wake_.wait(lock,[this]{return quit_||queued_;});if(quit_)return;
    queued_=false;busy_=true;clear=clear_queued_;clear_queued_=false;abort=abort_queued_;abort_queued_=false;force=force_abort_queued_;force_abort_queued_=false;}
   if(clear){clear_file();continue;}
   if(!abort||!send_swap_abort(force))send_intent();
   std::lock_guard<std::mutex>lock(mutex_);busy_=false;
  }
 }
 void clear_file(){
  std::string message="Could not clear the cancelled job. Press DONE to try again.";
  bool complete=false;
  try{
   const auto reply=Json::parse(http_.post("/printer/wmp/print/clear_cancelled","{}"));
   if(!reply.contains("error")&&reply.value("result",Json::object()).value("state","")=="complete"){
    complete=true;message="Cancelled job cleared.";
   }
  }catch(...){}
  std::lock_guard<std::mutex>lock(mutex_);clear_complete_=complete;clear_message_=std::move(message);clearing_=busy_=false;
 }
 void observe_intent_result(const Json&stats,Clock::time_point received){
  if(!intent_active_||received<intent_sent_at_)return;
  const auto state=stats.value("state","");
  const auto file=stats.value("filename","");
  const auto selected=result_.value("file","");
  if((state=="cancelled"||state=="standby"||state=="complete")&&
     (selected.empty()||file.empty()||selected==file)){
   result_["state"]="complete";
   result_["message"]="The print has stopped.";
  }
 }
 bool send_swap_abort(bool force){
  {
   std::lock_guard<std::mutex>lock(mutex_);
   if(!same_intent_print()||running_select_!=intent_select_)return false;
  }
  bool deferred=false;
  try{
   Json body={{"id",intent_select_},{"reason","Stopped from the printer screen"}};
   if(!force)body["intent"]="stop";
   const auto reply=Json::parse(http_.post("/printer/openace/abort",body.dump())).at("result");
   deferred=reply.value("deferred",false);
  }catch(...){}
  std::lock_guard<std::mutex>lock(mutex_);
  if(deferred&&same_intent_print()&&running_select_==intent_select_){
   pullback_pending_=true;
   return true;
  }
  return false;
 }
 // The print the Stop was pressed for is still the live print.
 bool same_intent_print()const{
  const auto state=stats_.value("state","");
  return helper_.value("session_id","")==result_.value("session","")
   &&stats_.value("filename","")==result_.value("file","")&&(state=="printing"||state=="paused");
 }
 void send_intent(){
  {std::lock_guard<std::mutex>lock(mutex_);intent_sent_at_=Clock::now();}
  std::string message="Waiting for the printer to stop.";
  bool accepted=false;
  try{const auto reply=Json::parse(http_.post("/printer/gcode/script",Json{{"script","CANCEL_PRINT"}}.dump()));
   accepted=!reply.contains("error");
   if(!accepted)message="The printer did not accept Stop. Press Stop again.";
  }catch(...){message="Stop may not have reached the printer. Press Stop again.";}
  std::lock_guard<std::mutex>lock(mutex_);
  if(result_.value("state","")!="complete"){
   result_["state"]=accepted?"pending":"unknown";
   result_["message"]=message;
   if(fresh_)observe_intent_result(stats_,Clock::now());
  }
 }
public:
 explicit PrintCancelWorker(wmp_openace::HttpPort&http):http_(http),thread_([this]{loop();}){}
 ~PrintCancelWorker(){{std::lock_guard<std::mutex>lock(mutex_);quit_=true;}wake_.notify_all();thread_.join();}
 PrintCancelWorker(const PrintCancelWorker&)=delete;PrintCancelWorker&operator=(const PrintCancelWorker&)=delete;
 void observe_subscribed_print_state(const Json&stats,const std::string&session){
  std::lock_guard<std::mutex>lock(mutex_);
  if(result_.value("session","")!=session)return;
  observe_intent_result(stats,Clock::now());
 }
 void observe(const Json&helper,const Json&stats,bool fresh,bool unchanged=false,const Json&progress=Json()){
  std::lock_guard<std::mutex>lock(mutex_);
  if(!unchanged||helper_.empty()){helper_=helper;stats_=stats;running_select_=active_select(progress,stats);
   const auto op=progress.is_object()?progress.value("operation",Json()):Json();
   pullback_stopping_=!running_select_.empty()&&op.is_object()&&op.value("stopping",Json())==true;
  }
  fresh_=fresh;
  if(!fresh_||!intent_active_)return;
  observe_intent_result(stats_,Clock::now());
  if(!pullback_pending_)return;
  if(!same_intent_print()){
   pullback_pending_=false;
   if(result_.value("state","")=="pending"){
    result_["state"]="superseded";
    result_["message"]="The print changed before Stop finished. Press Stop again to stop this print.";
   }
  }else if(running_select_!=intent_select_){
   // The swap finished its pull-back; now cancel the print.
   pullback_pending_=false;
   queued_=true;
   wake_.notify_all();
  }
 }
 bool request_clear(){
  std::lock_guard<std::mutex>lock(mutex_);
  if(!can_clear())return false;
  clearing_=clear_queued_=queued_=true;
  clear_message_="Clearing cancelled job…";wake_.notify_all();return true;
 }
 // An idle printer may hold a saved cancellation result worth reopening.
 bool can_reopen_saved_result()const{
  std::lock_guard<std::mutex>lock(mutex_);
  const auto state=stats_.value("state","");
  const auto start=helper_.value("print_submission",Json::object()).value("state","");
  return fresh_&&!queued_&&!busy_&&!(intent_active_&&result_.value("state","")=="pending")&&start!="pending"&&
    (state=="standby"||state=="cancelled"||state=="complete"||state=="error");
 }
 bool stop_pullback_now(){
  std::lock_guard<std::mutex>lock(mutex_);
  if(!pullback_pending_||!pullback_stopping_||queued_||busy_||!same_intent_print()
     ||running_select_!=intent_select_)return false;
  pullback_pending_=false;
  force_abort_queued_=abort_queued_=queued_=true;
  wake_.notify_all();
  return true;
 }
 // Always acts: a press while a Stop is still being delivered, or while the
 // pull-back finishes, reopens that Stop; otherwise CANCEL_PRINT is sent.
 bool request(){
  std::lock_guard<std::mutex>lock(mutex_);
  if(queued_||busy_||pullback_pending_)return true;
  if(intent_active_&&result_.value("state","")=="pending"&&same_intent_print())return true;
  intent_select_=owner_()=="openace"?running_select_:std::string();
  result_={{"id","stop-"+std::to_string(++serial_)},
   {"file",stats_.value("filename","")},{"session",helper_.value("session_id","")},
   {"state","pending"},{"message","Stopping the print."}};
  abort_queued_=!intent_select_.empty();
  clear_complete_=false;clear_message_.clear();
  intent_sent_at_=Clock::time_point::max();
  intent_active_=true;queued_=true;wake_.notify_all();return true;
 }
 Json result()const{std::lock_guard<std::mutex>lock(mutex_);auto r=result_;r["delivery_pending"]=queued_||busy_;
  r["clearable"]=can_clear();r["clear_message"]=clear_message_;
  r["clear_pending"]=clearing_;r["clear_complete"]=clear_complete_;
  r["fresh"]=fresh_;
  if(pullback_pending_){
   r["waiting_for_pullback"]=true;
   r["message"]="Finishing filament pullback. Press Stop Now to stop immediately.";
   r["stop_pullback_now"]=pullback_stopping_&&same_intent_print()&&running_select_==intent_select_;
  }
  return r;}
};
}}
