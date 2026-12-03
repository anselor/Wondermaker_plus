// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../recovery_request.hpp"
#include "../../openace-compat/screen1113/source/client/worker_bridge.hpp"
#include <chrono>
#include "helper_worker.hpp"
namespace wmp_ui { namespace native {
// Observe never enqueues work. Visible pages may request automatic readback;
// a lost acknowledgement can only cause another read, never another command.
class RecoveryRetirementWorker {
 using Clock=std::chrono::steady_clock;
 using Worker=HelperWorker<std::string,Json>;
 wmp_openace::HttpPort&http_;
 Json identity_=Json::object(),request_=Json::object();
 Clock::time_point automatic_read_at_{};
 bool sent_=false;
 static bool discard_evidence(const Json&receipt){
  const auto version=receipt.value("version",1);
  if(version==1||version==2)return receipt.contains("archive")&&recovery_hex(receipt.at("archive"),64);
  if(version!=3||receipt.contains("archive")||!receipt.contains("archive_warning")||!receipt.at("archive_warning").is_string())return false;
  const auto warning=receipt.at("archive_warning").get<std::string>();if(warning.empty()||warning.size()>512)return false;
  for(const auto*key:{"manifest","retired_manifest"}){
   if(!receipt.contains(key)||!receipt.at(key).is_object())return false;
   const auto&manifest=receipt.at(key);
   if(manifest.value("version",0)!=1||!manifest.contains("records")||!manifest.at("records").is_object())return false;
  }
  return true;
 }
 static std::string completed_message(const Json&receipt){
  if(receipt.value("kind","")=="checkpoint")return "Saved print discarded.";
  return receipt.value("version",0)==3?"Recovery discarded. Diagnostic archive was not saved: "+receipt.value("archive_warning",""):
   "Recovery discarded. Original records are archived.";
 }
 unsigned long revision_=0;
 Worker worker_; // Declared last: its thread reads the fields above.
 const Json&helper()const{return worker_.helper();}
 Json&outcome(){return worker_.result();}
 const Json&outcome()const{return worker_.result();}
 std::string current_reason()const{
  const auto stale=worker_.stale_reason();if(!stale.empty())return stale;
  const auto owner=helper().value("afc_metadata",Json::object()).value("owner","");
  if(owner!="standalone"&&owner!="openace")return "Recovery discard unavailable for owner="+rejection_value(owner)+".";
  if(helper().value("recovery_retirement_protocol",0)!=1)return "Unsupported recovery_retirement_protocol="+std::to_string(helper().value("recovery_retirement_protocol",0))+"; expected=1.";
  return {};
 }
 bool current()const{const auto owner=helper().value("afc_metadata",Json::object()).value("owner","");return worker_.fresh()
  &&(owner=="standalone"||owner=="openace")
  &&helper().value("recovery_retirement_protocol",0)==1;}
 bool bound()const{return current()&&helper().value("session_id","")==identity_.value("session","");}
 Json post(const std::string&path,const Json&args){
  const auto response=Json::parse(http_.post(path,args.dump()));
  if(response.contains("error")){
   const auto error=response.at("error");
   throw std::runtime_error(error.is_string()?error.get<std::string>():error.value("message","Recovery discard refused"));
  }
  return response.at("result");
 }
 std::string binding_reason()const{
  if(!current())return current_reason();
  if(helper().value("session_id","")!=identity_.value("session",""))return "The printer restarted.";
  return "Reviewed operation binding is unavailable.";
 }
 void run(Worker::Lock&held,const std::string&job){
   Json identity=identity_,request=request_;const unsigned long revision=revision_;held.unlock();
   try{
    {std::lock_guard<std::mutex>lock(worker_.mutex());
     if(!current()||(job!="readback"&&!bound()))throw std::runtime_error("Recovery discard context changed");
     if(job=="readback")identity["session"]=helper().at("session_id");}
    if(job=="review"){
     const auto review=post("/printer/wmp/recovery/retire_review",identity);request=review.at("request");
     (void)recovery_retirement_script(identity,request);
     std::lock_guard<std::mutex>lock(worker_.mutex());
     if(revision!=revision_||!bound())throw std::runtime_error("Recovery discard context changed");
     request_=request;outcome()["state"]="reviewed";outcome()["request"]=request;
     outcome()["file"]=review.contains("file")&&review.at("file").is_string()?review.at("file"):Json("Unknown");
     outcome()["message"]=request.at("version")==2?
       "Discard this saved print? It can no longer be resumed. The physical print remains.":
       "Discard saved print recovery? This saved print can no longer be resumed. Diagnostic records will be archived if storage permits. The physical print remains.";
    }else{
     if(job=="confirm"){
      const auto script=recovery_retirement_script(identity,request);
      {std::lock_guard<std::mutex>lock(worker_.mutex());if(!bound())throw std::runtime_error("Recovery discard context changed");sent_=true;}
      try{(void)post("/printer/gcode/script",Json{{"script",script}});}catch(...){}
     }
     const auto response=post("/printer/wmp/recovery/retire_result",identity);
     const auto receipt=response.at("result");
     if(response.at("session")!=identity.at("session")||receipt.at("id")!=identity.at("id"))
      throw std::runtime_error("Discard readback changed identity");
     const auto state=receipt.value("state","");
     if(state!="complete"&&state!="unknown"&&state!="superseded")throw std::runtime_error("Invalid discard result");
     if(state!="unknown"){
      if(request.value("version",0)==2){
       if(receipt.value("kind","")!="checkpoint"||receipt.at("session")!=request.at("session"))
        throw std::runtime_error("Discard result changed identity");
      }else if(!discard_evidence(receipt)||!recovery_hex(receipt.at("fingerprint"),64)
        ||receipt.at("fingerprint")!=request.at("evidence").at("fingerprint")||receipt.at("session")!=request.at("session"))
       throw std::runtime_error("Discard result lacks matching retirement evidence");
     }
     std::lock_guard<std::mutex>lock(worker_.mutex());
     if(!current()||helper().value("session_id","")!=identity.at("session"))throw std::runtime_error("Discard readback session changed");
     outcome()["state"]=state;outcome()["receipt"]=receipt;outcome()["restored"]=false;
     outcome()["message"]=state=="complete"?completed_message(receipt):state=="superseded"?
      "Recovery records have changed since this discard. Review the current saved print.":
      receipt.value("message","Discard outcome is not confirmed. Refresh to check; the command will not be repeated.");
    }
   }catch(const std::exception&error){std::lock_guard<std::mutex>lock(worker_.mutex());
    if(revision==revision_){outcome()["state"]=sent_?"unknown":"refused";outcome()["message"]=std::string(error.what()).substr(0,512);}
   }catch(...){std::lock_guard<std::mutex>lock(worker_.mutex());if(revision==revision_){outcome()["state"]=sent_?"unknown":"refused";outcome()["message"]="Recovery discard response unavailable";}}
   held.lock();
 }
public:
 explicit RecoveryRetirementWorker(wmp_openace::HttpPort&http)
  :http_(http),worker_("recovery discard",[this](Worker::Lock&held,std::string&job){run(held,job);},Json::object()){}
 void observe(const Json&snapshot,bool fresh,bool unchanged=false){
  std::lock_guard<std::mutex>lock(worker_.mutex());
  worker_.observe(snapshot,fresh,unchanged);
  if(!current()||worker_.active()||!identity_.empty())return;
  const auto receipt=snapshot.value("recovery_retirement",Json::object());
  const auto state=receipt.value("state","");
  if((state!="complete"&&state!="superseded")||!receipt.contains("version")
     ||!discard_evidence(receipt)||!receipt.contains("fingerprint")
     ||!recovery_hex(receipt.at("fingerprint"),64))return;
  for(const auto*key:{"id","session"}){
   if(!receipt.contains(key)||!receipt.at(key).is_string())return;
   const auto s=receipt.at(key).get<std::string>();
   if(s.empty()||s.size()>64||s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)return;
  }
  identity_={{"id",receipt.at("id")},{"session",receipt.at("session")}};
  request_=identity_;request_["evidence"]={{"fingerprint",receipt.at("fingerprint")}};
  sent_=true;outcome()={{"id",receipt.at("id")},{"state",state},{"receipt",receipt},{"restored",true},
    {"message",state=="complete"?completed_message(receipt)+" Refresh to verify the current evidence.":"Recorded recovery discard restored. Refresh to verify the current evidence."}};
 }
 // Only read operations are automatic; confirm() remains an explicit action.
 bool auto_read(){
  bool readback=false;
  {std::lock_guard<std::mutex>lock(worker_.mutex());
   if(!current()||worker_.active())return false;
   const auto state=outcome().value("state","");
   if(bound()&&(state=="reviewed"||(state=="complete"&&!outcome().value("restored",false))))return false;
   const auto now=Clock::now();
   if(automatic_read_at_!=Clock::time_point{}&&now-automatic_read_at_<std::chrono::seconds(5))return false;
   automatic_read_at_=now;
   readback=bound()&&sent_&&(state=="unknown"||outcome().value("restored",false));
  }
  return readback?refresh():review();
 }
 bool review(){std::lock_guard<std::mutex>lock(worker_.mutex());
  if(!current())return worker_.reject(current_reason());
  if(worker_.active())return worker_.reject("Discard delivery pending: busy="+std::to_string(worker_.busy())+", queued="+rejection_value(worker_.queued())+".");
  identity_={{"id","discard_"+std::to_string(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count())},
             {"session",helper().at("session_id")}};
  request_=Json::object();sent_=false;outcome()={{"id",identity_.at("id")},{"state","reviewing"},{"message","Reviewing saved recovery"}};
  worker_.post("review");return true;
 }
 bool confirm(const std::string&id){std::lock_guard<std::mutex>lock(worker_.mutex());
  if(!bound())return worker_.reject(binding_reason());
  if(worker_.active())return worker_.reject("Confirmation delivery pending: busy="+std::to_string(worker_.busy())+", queued="+rejection_value(worker_.queued())+".");
  if(sent_)return worker_.reject("Confirmation was already sent; duplicate prevented.");
  if(outcome().value("state","")!="reviewed")return worker_.reject("Confirmation requires reviewed state; current="+rejection_value(outcome().value("state",""))+".");
  if(identity_.value("id","")!=id)return worker_.reject("Confirmation identity differs from the reviewed operation.");
  outcome()["state"]="pending";worker_.post("confirm");return true;
 }
 bool refresh(){std::lock_guard<std::mutex>lock(worker_.mutex());
  if(!current())return worker_.reject(current_reason());
  if(worker_.active())return worker_.reject("Discard delivery pending: busy="+std::to_string(worker_.busy())+", queued="+rejection_value(worker_.queued())+".");
  if(!sent_)return worker_.reject("No discard has been sent for readback.");
  worker_.post("readback");return true;
 }
 void cancel_review(){std::lock_guard<std::mutex>lock(worker_.mutex());
  if(sent_||worker_.queued()=="confirm")return;
  // A late HTTP response belongs to the dismissed view, including errors.
  ++revision_;identity_=request_=outcome()=Json::object();worker_.drop();automatic_read_at_=Clock::time_point{};
 }
 Json result()const{std::lock_guard<std::mutex>lock(worker_.mutex());auto out=outcome();
  out["available"]=current();out["fresh"]=bound();out["delivery_pending"]=worker_.active();
  out["session"]=helper().value("session_id","");out["restore_error"]=operation_display_text(helper(),"recovery_restore_error","");return out;}
};
}}
