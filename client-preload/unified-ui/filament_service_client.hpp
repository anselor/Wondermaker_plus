// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "model.hpp"
#include "../openace-compat/screen1113/source/client/worker_bridge.hpp"
#include <mutex>
#include <random>
#include <chrono>
namespace wmp_ui {
// Native caller of the WM review/receipt endpoints. Network work stays on the
// command/control workers; source IDs come only from public owner plans.
class FilamentServiceClient {
 mutable std::mutex mutex_;
 Json view_=Json::object(),request_,hint_,command_;
 std::string endpoint_,prefix_,continuing_;unsigned serial_=0;
 std::chrono::steady_clock::time_point observed_{};
 bool in_flight_=false,submitted_=false,stop_=false;
 std::string observed_session_;
 void observe_session(const Json&data){
  observed_session_=data.value("fresh",false)&&data.value("filament_service_protocol",0)==1?
   data.value("filament_service_session",std::string()):std::string();
  observed_=std::chrono::steady_clock::now();
 }
 bool fresh()const{return !observed_session_.empty()&&std::chrono::steady_clock::now()-observed_<=std::chrono::seconds(2)&&observed_session_==request_.value("session","");}
 std::string next(){return prefix_+std::to_string(++serial_);}
 void review(const Json&source){
  request_["id"]=next();request_["source"]=source;
  command_=request_;endpoint_="review";
  view_["phase"]="reviewing";view_["message"]="Reviewing filament procedure...";
 }
 void accept_record(const Json&record){
  for(const auto*key:{"session","id","head","action"})if(record.value(key,"")!=request_.value(key,""))throw std::runtime_error("Filament receipt changed");
  const auto revision=record.value("receipt_revision",Json(0));
  if(!revision.is_number_integer()||revision.get<long long>()<0)throw std::runtime_error("Invalid filament receipt revision");
  const auto previous=view_.value("record",Json::object());
  if(revision.get<long long>()<previous.value("receipt_revision",0LL))return;
  view_["record"]=record;const auto state=record.value("state","unknown");
  view_["phase"]=state=="running"?"pending":state;
  view_["message"]=record.value("reason","");
  if(record.value("cancel_requested",false)||state=="complete"||state=="refused"||state=="interrupted")stop_=false;
  const auto result=record.value("result",Json());
  if(!continuing_.empty()){
   const auto ack=result.is_object()?result.value("last_continuation",Json()):Json();
   if((ack.is_object()&&ack.value("request_id","")==continuing_)||state=="complete"||state=="refused"||state=="interrupted")continuing_.clear();
   else if(state=="waiting"){view_["phase"]="pending";view_["message"]="Confirming continuation...";return;}
  }
  if((stop_||record.value("cancel_requested",false))&&(state=="running"||state=="waiting")){
   view_["phase"]="pending";view_["message"]="Stopping filament service...";
  }else if(state=="waiting"&&result.is_object())view_["message"]=result.value("waiting",Json::object()).value("instruction","Follow the filament prompt.");
  else if(view_["message"]=="")view_["message"]=state=="complete"?"Filament procedure completed.":state=="running"?"Filament procedure in progress.":"Inspect the filament result.";
 }
public:
 FilamentServiceClient():prefix_("fil-"+std::to_string(std::random_device{}())+"-"){}
 Json state()const{std::lock_guard<std::mutex>lock(mutex_);return view_;}
 bool open(const Json&data,const std::string&head,const std::string&action,const Json&source=Json()){
  std::lock_guard<std::mutex>lock(mutex_);
  // A request whose record is no longer running in live status is history;
  // a new Load/Unload replaces it.
  const auto live=data.value("filament_service",Json::object()).value("state","");
  const bool live_running=live=="pending"||live=="running"||live=="waiting";
  const auto phase=view_.value("phase","");
  if(submitted_&&(phase=="pending"||phase=="waiting"||(phase=="unknown"&&live_running)))return view_.value("head","")==head&&view_.value("action","")==action;
  if(in_flight_||(!endpoint_.empty()&&endpoint_!="review"))return false;
  if(!data.value("fresh",false)||data.value("filament_service_protocol",0)!=1||data.value("filament_service_session","").empty()||(action!="load"&&action!="unload"))return false;
  observe_session(data);submitted_=false;stop_=false;hint_=source;continuing_.clear();
  request_={{"session",data.at("filament_service_session")},{"head",head},{"action",action}};
  view_={{"head",head},{"action",action}};review(Json());return true;
 }
 void observe(const Json&data){
  std::lock_guard<std::mutex>lock(mutex_);observe_session(data);
  if(!submitted_||!fresh())return;
  const auto record=data.value("filament_service",Json::object());
  if(record.value("id","")==request_.value("id","")&&record.value("session","")==request_.value("session",""))try{accept_record(record);}catch(...){view_["phase"]="unknown";}
  const auto phase=view_.value("phase","");
  if(!in_flight_&&endpoint_.empty()&&(phase=="pending"||phase=="waiting")){
   command_={{"session",request_.at("session")},{"id",request_.at("id")},{"head",request_.at("head")}};endpoint_="refresh";
  }
 }
 bool select(const std::string&id){
  std::lock_guard<std::mutex>lock(mutex_);if(submitted_||in_flight_||!endpoint_.empty()||!fresh())return false;
  for(const auto&choice:view_.value("plan",Json::object()).value("choices",Json::array()))if(choice.value("id","")==id){hint_=Json();review(id);return true;}
  return false;
 }
 bool start(){
  std::lock_guard<std::mutex>lock(mutex_);if(view_.value("phase","")!="ready"||!fresh()||in_flight_||!endpoint_.empty())return false;
  command_=request_;command_.erase("source");command_["token"]=view_.at("token");endpoint_="submit";
  submitted_=true;view_["phase"]="pending";view_["message"]="Starting filament procedure...";return true;
 }
 // Stop never waits for fresh status.
 bool cancel(){
  std::lock_guard<std::mutex>lock(mutex_);if(!submitted_)return false;
  const auto phase=view_.value("phase","");
  if(phase=="complete"||phase=="refused"||phase=="interrupted")return false;
  if(!in_flight_&&endpoint_=="submit"){
   endpoint_.clear();command_=Json();submitted_=false;
   view_["phase"]="refused";view_["message"]="Cancelled before the filament procedure started.";return true;
  }
  if(!in_flight_&&endpoint_=="continue"){endpoint_.clear();command_=Json();continuing_.clear();}
  // Retain Stop until the helper acknowledges this request. The command may
  // still be entering the helper when the independent Stop connection arrives.
  stop_=true;view_["phase"]="pending";view_["message"]="Stopping filament service...";return true;
 }
 bool advance(){
  std::lock_guard<std::mutex>lock(mutex_);if(!submitted_||!fresh()||in_flight_||view_.value("phase","")!="waiting")return false;
  const auto offer=view_.at("record").at("result").at("waiting");
  continuing_=next();
  command_={{"session",request_.at("session")},{"id",request_.at("id")},{"head",request_.at("head")},
   {"continuation_id",continuing_},{"continuation",offer.at("continuation")},{"context",offer.at("context")}};
  endpoint_="continue";view_["phase"]="pending";view_["message"]="Continuing filament procedure...";return true;
 }
 void deliver(wmp_openace::HttpPort&http,bool control=false){
  Json payload;std::string endpoint;
  {std::lock_guard<std::mutex>lock(mutex_);
   if(control){if(!stop_||request_.value("session","").empty())return;endpoint="cancel";payload={{"session",request_.at("session")},{"id",request_.at("id")},{"head",request_.at("head")}};}
   else {if(in_flight_||endpoint_.empty()||!fresh())return;in_flight_=true;endpoint=endpoint_;payload=command_;endpoint_.clear();}
  }
  Json reply;std::string error;
  try{reply=Json::parse(http.post("/printer/wmp/filament_service/"+endpoint,payload.dump()));
   if(reply.contains("error")||!reply.contains("result")||!reply["result"].is_object())throw std::runtime_error(reply.contains("error")?reply["error"].dump():"Filament response unavailable");
   reply=reply["result"];
  }catch(const std::exception&e){error=e.what();}catch(...){error="Filament response unavailable";}
  std::lock_guard<std::mutex>lock(mutex_);if(!control)in_flight_=false;
  if(payload.value("id","")!=request_.value("id","")||payload.value("session","")!=request_.value("session",""))return;
  try{
   if(!error.empty())throw std::runtime_error(error);
   if(endpoint!="review"){accept_record(reply);return;}
   const auto plan=reply.at("plan");const auto echo=plan.at("request");
   for(const auto*key:{"head","action","source"})if(echo.at(key)!=request_.at(key))throw std::runtime_error("Filament review changed");
   if(echo.at("client_session")!=request_.at("session")||echo.at("request_id")!=request_.at("id"))throw std::runtime_error("Filament review identity changed");
   view_["plan"]=plan;view_["token"]=reply.at("token");
   if(hint_.is_object()){
    Json chosen;unsigned matches=0;
    for(const auto&choice:plan.at("choices")){
     const bool ace=ace_source(hint_);
     if(choice.value("head","")==request_.value("head","")&&(ace?
        ace_source(choice)&&choice.value("unit",Json())==hint_.value("unit",Json())&&choice.value("slot",Json())==hint_.value("slot",Json()):choice.value("kind","")=="direct")){chosen=choice.at("id");++matches;}
    }
    hint_=Json();if(matches!=1){
     const auto reason=plan.value("reason","");
     throw std::runtime_error(matches==0&&!reason.empty()?reason:"Selected filament source is not available in this plan");
    }
    if(plan.value("selected_source",Json())!=chosen||!plan.value("allowed",false)){review(chosen);return;}
   }
   view_["phase"]=plan.value("supported",false)&&plan.value("allowed",false)?"ready":"selection";
   view_["message"]=plan.value("reason","");
  }catch(const std::exception&e){
   if(control&&stop_){view_["phase"]="pending";view_["message"]="Stop not yet confirmed; waiting for the printer.";}
   else {view_["phase"]=endpoint=="review"?"refused":"unknown";view_["message"]=e.what();}
  }
 }
};
}
