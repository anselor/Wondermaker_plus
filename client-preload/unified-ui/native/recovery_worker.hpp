// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../recovery_request.hpp"
#include "../../openace-compat/screen1113/source/client/worker_bridge.hpp"
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <set>
namespace wmp_ui { namespace native {
inline std::string recovery_display_state(const Json&receipt){
 const auto state=receipt.value("state","");
 if(state=="complete"){
  const auto next=receipt.value("continuation",Json::object()).value("state","");
  return next=="scheduled"?"pending":next=="started"?"printing":next=="checkpointed"?"reconciled":
   (next=="complete"||next=="paused"||next=="cancelled")?next:"unknown";
 }
 return (state=="pending"||state=="running"||state=="unknown"||state=="stopped"||state=="abandoned")?state:"unknown";
}
inline bool recovery_display_terminal(const std::string&state){
 return state=="complete"||state=="cancelled"||state=="abandoned"||state=="reconciled";
}
// Two independent bounded transports: command acknowledgement may wait through
// preparation, while STOP must remain deliverable. Neither thread accesses LVGL.
class RecoveryWorker {
 using Clock=std::chrono::steady_clock;
 wmp_openace::HttpPort&command_http_;wmp_openace::HttpPort&stop_http_;
 mutable std::mutex mutex_;std::condition_variable wake_;
 Json helper_=Json::object(),selection_=Json::object(),request_=Json::object(),result_=Json::object();
 Clock::time_point observed_{};bool fresh_=false,quit_=false,queued_=false,busy_=false,dispatched_=false;
 bool local_stop_=false;
 bool stop_queued_=false,stop_sent_=false,stop_busy_=false,matched_=false;std::set<std::string>seen_;
 std::thread command_thread_,stop_thread_;
 std::string selected_owner_;
 static bool supported_owner(const Json&helper,const std::string&owner){
  return owner=="standalone"||(owner=="openace"&&helper.value("openace_recovery_continue_protocol",0)==1);
 }
 std::string owner()const{return helper_.value("afc_metadata",Json::object()).value("owner","");}
 bool current()const{return fresh_&&Clock::now()-observed_<std::chrono::seconds(2)
  &&helper_.value("session_id","")==selection_.value("session","")
  &&owner()==selected_owner_&&supported_owner(helper_,selected_owner_);}
 std::string current_reason()const{
  if(!fresh_)return "Recovery status is not fresh.";
  const auto age=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-observed_).count();
  if(age>=2000)return "Recovery status expired: age_ms="+std::to_string(age)+", limit_ms=2000.";
  if(helper_.value("session_id","")!=selection_.value("session",""))return "Recovery selection session changed.";
  return "Recovery ownership changed; current="+rejection_value(owner())+".";
 }
 bool unresolved()const{
  const auto state=result_.value("state","");return busy_||queued_||state=="pending"||state=="running"||state=="printing"||state=="paused";
 }
 // A live request cannot survive a confirmed backend session change. Keep
 // its identity/history, but retire its local activity after transport returns.
 void retire_restarted_attempt(){
  if(!dispatched_||busy_||queued_||!fresh_||Clock::now()-observed_>=std::chrono::seconds(2)
     ||owner()!=selected_owner_
     ||helper_.value("session_id","").empty()||helper_.value("session_id","")==selection_.value("session",""))return;
  const auto state=result_.value("state","");
  if(state=="pending"||state=="running"||state=="printing"||state=="paused"){
   result_["state"]="unknown";
   result_["message"]="Printer restarted during recovery; the previous attempt is interrupted. Select recovery again to check the current printer state.";
  }
 }
 void cancel_undispatched(){
  result_["state"]="cancelled";result_["before_execution"]=true;
  result_["message"]="Recovery cancelled before preparation; nothing moved or heated.";
 }
 bool can_stop_locked()const{
  if(!current()||local_stop_||stop_queued_||stop_sent_)return false;
  if(!dispatched_)return queued_||busy_;
  const auto state=result_.value("receipt",Json::object()).value("state","");
  if(matched_)return state=="pending"||state=="running";
  return helper_.value("recovery_early_stop_protocol",0)==1
   &&result_.value("review",Json::object()).contains("ticket");
 }
 void command_loop()noexcept{
  for(;;){
   Json selected;std::string selected_owner;bool ticket_mode=false,checkpoint_mode=false;
   {std::unique_lock<std::mutex>lock(mutex_);wake_.wait(lock,[this]{return quit_||queued_;});if(quit_)return;
    queued_=false;if(local_stop_){cancel_undispatched();continue;}busy_=true;selected=selection_;selected_owner=selected_owner_;ticket_mode=helper_.value("recovery_ticket_protocol",0)==1;checkpoint_mode=selected.value("checkpoint_mode",false);}
   bool sent=false;std::string rejected;
   try{
    {std::lock_guard<std::mutex>lock(mutex_);if(!current()){rejected=current_reason();throw std::runtime_error("Selection is stale");}}
    std::string script;
    if(checkpoint_mode){
     const auto file=selected.at("file").get<std::string>();
     std::string encoded;
     encoded.reserve(file.size()*2);
     for(unsigned char byte:file){encoded+="0123456789abcdef"[byte>>4];encoded+="0123456789abcdef"[byte&15];}
     script="WMP_RECOVERY_CONTINUE ID="+selected.at("id").get<std::string>()+" FILE_HEX="+encoded;
     std::lock_guard<std::mutex> lock(mutex_);
     if(local_stop_){cancel_undispatched();busy_=false;continue;}
     if(!current())throw std::runtime_error("Recovery ownership changed before dispatch");
     request_={{"id",selected.at("id")},{"session",selected.at("session")}};
     result_["message"]="Checking saved print";
     dispatched_=true;sent=true;
    }else{
    auto args=selected;if(ticket_mode)args["ticket_protocol"]="1";
    const auto reply=Json::parse(command_http_.post("/printer/wmp/recovery/review",args.dump()));
    {std::lock_guard<std::mutex>lock(mutex_);if(local_stop_){cancel_undispatched();busy_=false;continue;}}
    if(reply.contains("error")){
     const auto error=reply.at("error");std::string reason="Recovery review refused; no preparation sent.";
     if(error.is_string())reason=error.get<std::string>();
     else if(error.is_object()&&error.contains("message")&&error.at("message").is_string())reason=error.at("message").get<std::string>();
     report_rejection("recovery review",reason+" Selection="+selected.dump());
     std::lock_guard<std::mutex>lock(mutex_);if(local_stop_)cancel_undispatched();
     else{result_["state"]="refused";result_["message"]=reason.substr(0,512);}
     busy_=false;continue;
    }
    const auto review=reply.at("result");if(ticket_mode&&!review.contains("ticket")){rejected="Advertised recovery ticket is missing from the review.";throw std::runtime_error(rejected);}
    try{script=recovery_continue_script(selected,review,selected_owner);}catch(const std::exception&error){rejected=error.what();throw;}
    {std::lock_guard<std::mutex>lock(mutex_);
     if(local_stop_){cancel_undispatched();busy_=false;continue;}
     if(!current()){rejected=current_reason();throw std::runtime_error("Ownership changed before dispatch");}
     request_=review.at("request");result_["review"]=review;result_["message"]="Preparing recovery";
     dispatched_=true;sent=true;}
    }
    const auto response=Json::parse(command_http_.post("/printer/gcode/script",Json{{"script",script}}.dump()));
    std::lock_guard<std::mutex>lock(mutex_);
    if(!matched_&&checkpoint_mode&&response.contains("error")){
     const auto error=response.at("error");
     result_["state"]="refused";
     result_["message"]=error.is_object()?error.value("message","Continue failed. Check the saved print."):
       error.is_string()?error.get<std::string>():"Continue failed. Check the saved print.";
    }else if(!matched_){result_["state"]="unknown";result_["message"]=response.contains("error")?
      "Recovery command returned an error; waiting for its recorded result.":"Waiting for the recorded recovery result.";}
   }catch(const std::exception&error){
    report_rejection("recovery review/delivery",std::string(error.what())+" Selection="+selected.dump());
    std::lock_guard<std::mutex>lock(mutex_);if(local_stop_&&!sent){cancel_undispatched();}else if(!matched_){
     result_["state"]=sent?"unknown":"refused";
     result_["message"]=std::string(error.what()).substr(0,512)+(sent?" Delivery outcome unknown; request will not be repeated.":" No preparation sent.");
    }
   }catch(...){std::lock_guard<std::mutex>lock(mutex_);if(local_stop_&&!sent){cancel_undispatched();}else if(!matched_){
    report_rejection("recovery review/delivery","Unknown exception. Selection="+selected.dump());
    result_["state"]=sent?"unknown":"refused";
    result_["message"]=sent?"Recovery delivery outcome unknown; request will not be repeated.":"Recovery review failed or changed; no preparation sent.";}}
   {std::lock_guard<std::mutex>lock(mutex_);if(!rejected.empty()){report_rejection("recovery dispatch",rejected);if(!matched_&&!local_stop_)result_["message"]=rejected+" No preparation sent.";}busy_=false;retire_restarted_attempt();}
  }
 }
 void stop_loop()noexcept{
  for(;;){
   {std::unique_lock<std::mutex>lock(mutex_);wake_.wait(lock,[this]{return quit_||stop_queued_;});if(quit_)return;
    stop_queued_=false;stop_sent_=true;
    if(!current()){result_["stop"]="unconfirmed";continue;}
    stop_busy_=true;}
   bool confirmed=false;
   try{auto reply=Json::parse(stop_http_.post("/printer/wmp/recovery/stop","{}"));
    // Klipper stops the recovery running now and echoes nothing; one Stop
    // is in flight at a time, so this reply answers it.
    confirmed=!reply.contains("error")&&reply.at("result").value("state","")=="requested";
   }catch(...){}
   std::lock_guard<std::mutex>lock(mutex_);stop_busy_=false;result_["stop"]=confirmed?"requested":"unconfirmed";
  }
 }
public:
 RecoveryWorker(wmp_openace::HttpPort&command,wmp_openace::HttpPort&stop):command_http_(command),stop_http_(stop),
  command_thread_([this]{command_loop();}),stop_thread_([this]{stop_loop();}){}
 ~RecoveryWorker(){ {std::lock_guard<std::mutex>lock(mutex_);quit_=true;}wake_.notify_all();command_thread_.join();stop_thread_.join();}
 RecoveryWorker(const RecoveryWorker&)=delete;RecoveryWorker&operator=(const RecoveryWorker&)=delete;
private:
 bool select_locked(const Json&selection){
  auto reject=[](const std::string&why){report_rejection("recovery start",why);return false;};
  if(unresolved())return reject("Previous recovery is unresolved: state="+rejection_value(result_.value("state",""))+", queued="+std::to_string(queued_)+", busy="+std::to_string(busy_)+".");
  if(stop_queued_||stop_busy_)return reject("Recovery STOP is pending: queued="+std::to_string(stop_queued_)+", busy="+std::to_string(stop_busy_)+".");
  if(helper_.value("recovery_ticket_protocol",0)!=0&&helper_.value("recovery_ticket_protocol",0)!=1)return reject("Unsupported recovery_ticket_protocol="+std::to_string(helper_.value("recovery_ticket_protocol",0))+".");
  if(helper_.value("recovery_ticket_protocol",0)!=1&&seen_.size()>=1024)return reject("Legacy recovery history is full. Update WM+ for bounded recovery tickets, or restart Klipper and the touchscreen.");
  try{if(native_recovery_selection(selection.at("id"),selection.at("session"),selection.at("file"),selection.at("checkpoint"),selection.at("checkpoint_hash"),selection.at("job_hash"))!=selection)return reject("Recovery selection has unexpected fields or changed canonical values.");}catch(...){return reject("Recovery selection is missing required fields or has malformed values.");}
  if(!fresh_)return reject("Recovery status is not fresh.");
  const auto age=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-observed_).count();
  if(age>=2000)return reject("Recovery status expired: age_ms="+std::to_string(age)+", limit_ms=2000.");
  if(helper_.value("session_id","")!=selection.at("session"))return reject("Recovery selection belongs to a different printer session.");
  const auto owner=helper_.value("afc_metadata",Json::object()).value("owner","");
  if(!supported_owner(helper_,owner))return reject("Recovery is unavailable for owner="+rejection_value(owner)+".");
  for(const auto*key:{"recovery_review_protocol","recovery_continue_protocol","recovery_stop_protocol"})if(helper_.value(key,0)!=1)return reject("Unsupported "+std::string(key)+"="+std::to_string(helper_.value(key,0))+"; expected=1.");
  if(helper_.value("recovery_ticket_protocol",0)!=1&&!seen_.insert(selection.at("id").get<std::string>()).second)return reject("Recovery request was already submitted; duplicate delivery prevented.");
  selection_=selection;selected_owner_=owner;request_=Json::object();local_stop_=false;matched_=dispatched_=stop_sent_=false;
  result_={{"id",selection.at("id")},{"state","pending"},{"message","Reviewing saved recovery"}};
  queued_=true;wake_.notify_all();return true;
 }
public:
 bool select(const Json&selection){std::lock_guard<std::mutex>lock(mutex_);return select_locked(selection);}
 // Native callbacks copy their immutable selection here; no HTTP or GUI calls.
 // A repeated click reopens the same result, never creates a second attempt.
 bool select_native(unsigned version,const std::string&file,const std::string&checkpoint,
                    const std::string&checkpoint_hash,const std::string&job_hash){
  std::lock_guard<std::mutex>lock(mutex_);
  if(version!=1&&version!=2)return false;
  try{
   const auto session=helper_.value("session_id","");
   const auto id="screen_"+std::to_string(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count());
   if(helper_.value("checkpoint_continue_protocol",0)==1){
    if(!fresh_||Clock::now()-observed_>=std::chrono::seconds(2)||session.empty()
       ||file.empty()||file.size()>4096||file.find('\0')!=std::string::npos||!supported_owner(helper_,owner()))return false;
    if(unresolved())return selection_.value("checkpoint_mode",false)&&selection_.value("file","")==file;
    if(stop_queued_||stop_busy_)return false;
    selection_={{"id",id},{"session",session},{"file",file},{"checkpoint_mode",true}};
    selected_owner_=owner();request_=Json::object();
    local_stop_=matched_=dispatched_=stop_sent_=false;
    result_={{"id",id},{"state","pending"},{"message","Checking saved print"}};
    queued_=true;wake_.notify_all();return true;
   }
   if(version!=1)return false;
   auto selection=native_recovery_selection(id,session,file,checkpoint,checkpoint_hash,job_hash);
   if(!selection_.empty()){
    bool same=true;for(const auto*key:{"session","file","checkpoint","checkpoint_hash","job_hash"})
     if(selection.at(key)!=selection_.at(key))same=false;
    if(same&&unresolved())return true;
   }
   return select_locked(selection);
  }catch(...){return false;}
 }
 void observe(const Json&helper,bool fresh,bool unchanged=false){
  std::lock_guard<std::mutex>lock(mutex_);
  if(fresh&&!helper.value("session_id","").empty()&&helper.value("session_id","")!=helper_.value("session_id",""))seen_.clear();
  if(!unchanged||helper_.empty())helper_=helper;
  fresh_=fresh;observed_=Clock::now();
  if(!dispatched_)return;
  retire_restarted_attempt();
  const auto receipt=helper.value("recovery_attempt",Json::object());
  const bool checkpoint_mode=selection_.value("checkpoint_mode",false);
  const Json expected=checkpoint_mode?request_:Json{{"id",request_.at("id")},{"session",request_.at("session")},{"file",request_.at("file")},{"execution_hash",request_.at("execution_hash")}};
  const auto matches=[&](const Json&record){
   const auto request=record.value("request",Json::object());
   return checkpoint_mode?(request.value("id","")==expected.at("id")&&request.value("session","")==expected.at("session")):request==expected;
  };
  if(!current()){
   // A new backend session cannot confirm old preparation. It can publish an
   // explicit durable resolution of that exact attempt, releasing the local hold.
   if(fresh_&&!busy_&&!queued_&&helper.value("afc_metadata",Json::object()).value("owner","")==selected_owner_
      &&helper.value("session_id","")!=selection_.value("session","")&&matches(receipt)){
    const auto state=receipt.value("state","");
    if(state=="abandoned"||(state=="complete"&&receipt.value("continuation",Json::object()).value("state","")=="checkpointed")){
     result_["state"]=state=="abandoned"?"abandoned":"reconciled";result_["receipt"]=receipt;
    }
   }
   return;
  }
  if(!matches(receipt)){
   const auto submission=helper.value("recovery_submission",Json::object());
   if(matches(submission)&&!matched_
      &&(submission.value("state","")=="refused"||(submission.value("state","")=="cancelled"&&submission.value("before_execution",false)))){
    matched_=true;result_["state"]=submission.at("state");result_["before_execution"]=submission.value("before_execution",false);result_["message"]=submission.value("message","Recovery refused before preparation.");
   }
   return;
  }
  // These are terminal outcomes of the whole attempt, not just preparation.
  // Paused, stopped and unknown remain eligible for later reconciliation.
  const auto previous=result_.value("state","");
  if(matched_&&recovery_display_terminal(previous))return;
  matched_=true;result_["receipt"]=receipt;result_["temperatures"]=helper.value("recovery_temperatures",Json::object());
  result_["state"]=recovery_display_state(receipt);
  result_["message"]=receipt.value("error","");
  if(result_.value("message","").empty())result_["message"]=receipt.value("continuation",Json::object()).value("error","");
 }
 bool stop(){std::lock_guard<std::mutex>lock(mutex_);
  auto reject=[](const std::string&why){report_rejection("recovery STOP",why);return false;};
  if(!fresh_||Clock::now()-observed_>=std::chrono::seconds(2))return reject("Recovery status is stale: fresh="+std::to_string(fresh_)+", age_ms="+std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-observed_).count())+", limit_ms=2000.");
  if(helper_.value("session_id","")!=selection_.value("session",""))return reject("Recovery session changed.");
  const auto owner=helper_.value("afc_metadata",Json::object()).value("owner","");
  if(owner!=selected_owner_||!supported_owner(helper_,owner))return reject("Recovery STOP owner changed; current="+rejection_value(owner)+".");
  if(!can_stop_locked())return reject("Recovery STOP is unavailable or already requested.");
  if(!dispatched_){local_stop_=true;result_["stop"]="queued";wake_.notify_all();return true;}
  stop_queued_=true;result_["stop"]="queued";wake_.notify_all();return true;
 }
 Json result()const{std::lock_guard<std::mutex>lock(mutex_);auto value=result_;value["can_stop"]=can_stop_locked();value["fresh"]=current();value["delivery_pending"]=busy_||queued_;return value;}
};
}}
