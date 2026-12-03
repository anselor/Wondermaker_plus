// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../recovery_request.hpp"
#include "../../openace-compat/screen1113/source/client/worker_bridge.hpp"
#include <chrono>
#include "helper_worker.hpp"
namespace wmp_ui { namespace native {
inline std::string print_cancel_resolution_script(const Json&identity,const Json&request){
 if(!request.is_object()||request.size()!=6)throw std::runtime_error("Invalid cancellation review");
 for(const auto*key:{"id","session","cancel_id"}){
  if(request.at(key)!=identity.at(key))throw std::runtime_error("Cancellation review changed identity");
  const auto value=request.at(key).get<std::string>();
  if(value.empty()||value.size()>96||value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)
   throw std::runtime_error("Invalid cancellation identity");
 }
 const auto action=request.at("action").get<std::string>();
 if((action!="finish_cleanup"&&action!="finish_idle_cleanup"&&action!="discard_saved_job"&&action!="acknowledge_complete")
    ||!recovery_hex(request.at("token"),32)||!request.at("job_id").is_string()
    ||request.dump().size()>4096)throw std::runtime_error("Invalid cancellation resolution action");
 std::string hex;const char*digits="0123456789abcdef";
 for(unsigned char c:request.dump()){hex+=digits[c>>4];hex+=digits[c&15];}
 return "WMP_RESOLVE_PRINT_CANCEL REQUEST="+hex;
}
// Review never submits cleanup. Only confirm() can schedule the one-use command.
// Receipt matching remains valid when cleanup changes the original cancel state.
class PrintCancelResolutionWorker {
 using Clock=std::chrono::steady_clock;
 using Worker=HelperWorker<std::string,Json>;
 wmp_openace::HttpPort&http_;
 Json identity_=Json::object(),request_=Json::object(),record_=Json::object();
 Clock::time_point reviewed_{},last_auto_review_{};bool sent_=false,matched_=false;
 unsigned serial_=0;
 Worker worker_; // Declared last: its thread reads the fields above.
 const Json&helper()const{return worker_.helper();}
 Json&outcome(){return worker_.result();}
 const Json&outcome()const{return worker_.result();}
 std::string current_reason()const{
  const auto stale=worker_.stale_reason();if(!stale.empty())return stale;
  const auto owner=helper().value("afc_metadata",Json::object()).value("owner","");
  if(owner!="standalone")return "Standalone ownership required; current="+rejection_value(owner)+".";
  if(helper().value("print_cancel_resolution_protocol",0)!=1)return "Unsupported print_cancel_resolution_protocol="+std::to_string(helper().value("print_cancel_resolution_protocol",0))+"; expected=1.";
  return {};
 }
 bool current()const{return worker_.fresh()
  &&helper().value("afc_metadata",Json::object()).value("owner","")=="standalone"
  &&helper().value("print_cancel_resolution_protocol",0)==1;}
 bool bound()const{
  if(!current()||identity_.empty()||helper().value("session_id","")!=identity_.value("session",""))return false;
  const auto record=helper().value("print_cancel",Json::object());
  for(const auto*key:{"id","session","file"})if(record.value(key,"")!=record_.value(key,""))return false;
  return true;
 }
 bool review_current()const{return bound()&&helper().value("print_cancel",Json::object())==record_;}
 std::string binding_reason()const{
  if(!current())return current_reason();
  if(identity_.empty())return "No cancellation resolution has been reviewed.";
  if(helper().value("session_id","")!=identity_.value("session",""))return "The printer restarted.";
  const auto record=helper().value("print_cancel",Json::object());
  for(const auto*key:{"id","session","file"})if(record.value(key,"")!=record_.value(key,""))return "Reviewed cancellation "+std::string(key)+" changed.";
  if(record!=record_)return "Reviewed cancellation result changed.";
  return "Reviewed operation binding is unavailable.";
 }
 void run(Worker::Lock&held,const std::string&job){
   Json identity=identity_,request=request_;held.unlock();
   bool dispatched=false;std::string rejected;
   try{
    {std::lock_guard<std::mutex>lock(worker_.mutex());if(!review_current()){rejected=binding_reason();throw std::runtime_error("Cancellation context changed");}}
    if(job=="review"){
     const auto response=Json::parse(http_.post("/printer/wmp/print/cancel_resolve_review",identity.dump())).at("result");
     request=response.at("request");(void)print_cancel_resolution_script(identity,request);
     std::lock_guard<std::mutex>lock(worker_.mutex());
     if(!review_current()){rejected=binding_reason();throw std::runtime_error("Cancellation review changed");}
     if(response.at("file")!=record_.at("file")){rejected="Cancellation review returned a different file identity.";throw std::runtime_error("Cancellation review changed");}
     request_=request;reviewed_=Clock::now();outcome()["state"]="reviewed";outcome()["request"]=request;
     outcome()["message"]=response.at("message").get<std::string>().substr(0,512);
    }else{
     const auto script=print_cancel_resolution_script(identity,request);
     {std::lock_guard<std::mutex>lock(worker_.mutex());
      if(!review_current()){rejected=binding_reason();throw std::runtime_error("Cancellation review changed");}
      if(Clock::now()-reviewed_>=std::chrono::seconds(60)){rejected="Cancellation review expired: maximum age_ms=60000.";throw std::runtime_error("Cancellation review expired");}
      sent_=true;dispatched=true;}
     (void)http_.post("/printer/gcode/script",Json{{"script",script}}.dump());
     std::lock_guard<std::mutex>lock(worker_.mutex());if(!matched_){outcome()["state"]="unknown";outcome()["message"]="Waiting for recorded cancellation resolution; request will not be repeated.";}
    }
   }catch(...){std::lock_guard<std::mutex>lock(worker_.mutex());if(!matched_){
    outcome()["state"]=dispatched?"unknown":"refused";
    outcome()["message"]=dispatched?"Resolution outcome unknown; request will not be repeated.":"Cancellation status check did not finish. Checking again automatically; no cleanup action was sent.";}}
   held.lock();if(!rejected.empty()){report_rejection("review dispatch",rejected);if(!matched_)outcome()["message"]=rejected+" No new action sent.";}
 }
public:
 explicit PrintCancelResolutionWorker(wmp_openace::HttpPort&http)
  :http_(http),worker_("cancellation resolution",[this](Worker::Lock&held,std::string&job){run(held,job);},Json::object()){}
 PrintCancelResolutionWorker(const PrintCancelResolutionWorker&)=delete;
 PrintCancelResolutionWorker&operator=(const PrintCancelResolutionWorker&)=delete;
 void observe(const Json&snapshot,bool fresh,bool unchanged=false){
  std::lock_guard<std::mutex>lock(worker_.mutex());
  worker_.observe(snapshot,fresh,unchanged);
  if(current()&&!worker_.busy()&&!worker_.pending()&&!identity_.empty()&&helper().value("session_id","")!=identity_.value("session","")){
   identity_=request_=record_=outcome()=Json::object();sent_=matched_=false;
  }
  if(!sent_||!bound())return;
  const auto receipt=snapshot.value("print_cancel_resolution",Json::object());
  for(auto it=request_.begin();it!=request_.end();++it)if(!receipt.contains(it.key())||receipt.at(it.key())!=it.value())return;
  const auto state=receipt.value("state","");
  if(state!="pending"&&state!="complete"&&state!="unknown"&&state!="refused")return;
  if(matched_&&outcome().value("state","")!="pending")return;
  matched_=true;outcome()["state"]=state;outcome()["message"]=receipt.value("message","");
 }
 bool review(){
  std::lock_guard<std::mutex>lock(worker_.mutex());
  if(!current())return worker_.reject(current_reason());
  if(worker_.active())return worker_.reject("Request delivery pending: busy="+std::to_string(worker_.busy())+", queued="+rejection_value(worker_.queued())+".");
  const auto record=helper().value("print_cancel",Json::object());
  if(record.value("state","")!="unknown")return worker_.reject("Cancellation resolution requires unknown state; current="+rejection_value(record.value("state",""))+".");
  if(record.value("id","").empty())return worker_.reject("Cancellation record identifier is missing.");
  if(record.value("file","").empty())return worker_.reject("Cancellation record filename is missing.");
  identity_={{"id","cancel_resolve_"+std::to_string(Clock::now().time_since_epoch().count())+"_"+std::to_string(++serial_)},
   {"cancel_id",record.at("id")},{"session",helper().value("session_id","")}};
  record_=record;request_=Json::object();sent_=matched_=false;
  outcome()={{"id",identity_.at("id")},{"state","reviewing"},{"message","Reviewing interrupted cancellation"}};
  worker_.post("review");return true;
 }
 // Called only while the result is visible. Read-only checks never dispatch
 // cleanup, overlap an outstanding request, or replace an uncertain command.
 bool auto_review(){
  {
   std::lock_guard<std::mutex>lock(worker_.mutex());
   const auto record=helper().value("print_cancel",Json::object());
   if(!current()||worker_.active()||record.value("state","")!="unknown")return false;
   if(sent_&&bound())return false;
   if(review_current()&&outcome().value("state","")=="reviewed"&&Clock::now()-reviewed_<std::chrono::seconds(55))return false;
   if(Clock::now()-last_auto_review_<std::chrono::seconds(5))return false;
   last_auto_review_=Clock::now();
  }
  return review();
 }
 bool confirm(const std::string&id){
  std::lock_guard<std::mutex>lock(worker_.mutex());
  if(!review_current())return worker_.reject(binding_reason());
  if(worker_.active())return worker_.reject("Confirmation delivery pending: busy="+std::to_string(worker_.busy())+", queued="+rejection_value(worker_.queued())+".");
  if(outcome().value("state","")!="reviewed")return worker_.reject("Confirmation requires reviewed state; current="+rejection_value(outcome().value("state",""))+".");
  if(identity_.value("id","")!=id)return worker_.reject("Confirmation identity differs from the reviewed operation.");
  if(Clock::now()-reviewed_>=std::chrono::seconds(60))return worker_.reject("Cancellation review expired: maximum age_ms=60000.");
  outcome()["state"]="pending";worker_.post("confirm");return true;
 }
 Json result()const{
  std::lock_guard<std::mutex>lock(worker_.mutex());auto result=outcome();result["recorded"]=matched_;result["available"]=current();
  result["fresh"]=review_current()&&Clock::now()-reviewed_<std::chrono::seconds(60);
  result["session"]=helper().value("session_id","");result["cancel"]=helper().value("print_cancel",Json::object());
  result["delivery_pending"]=worker_.active();return result;
 }
};
}}
