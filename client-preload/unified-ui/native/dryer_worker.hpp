// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../../openace-compat/screen1113/source/client/worker_bridge.hpp"
#include "../model.hpp"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
namespace wmp_ui { namespace native {
class DryerWorker {
 using Clock=std::chrono::steady_clock;
 wmp_openace::HttpPort&http_;mutable std::mutex mutex_;std::condition_variable wake_;
 Json snapshot_=Json::object(),results_=Json::object();std::deque<Json>queue_;
 Clock::time_point observed_{};bool quit_=false;unsigned serial_=0;std::thread thread_;
 bool current()const{return mode_of(snapshot_).live_openace()
  &&snapshot_.value("dryer_protocol",0)==1&&!snapshot_.value("dryer_session","").empty()
  &&Clock::now()-observed_<std::chrono::seconds(2);}
 bool matches(const Json&r)const{
  if(!current()||snapshot_.value("dryer_session","")!=r.value("session",""))return false;
  const auto status=snapshot_.value("dryers",Json::object()).value(r.value("unit",""),Json::object());
  return status.value("supported",false)&&status.value("connected",false)&&status.value("session",Json())==r.value("unit_session",Json());
 }
 void record(const Json&r){
  const auto unit=r.value("unit","");auto old=results_.value(unit,Json::object());
  if(old.empty()||r.value("id","")!=old.value("id","")||r.value("session","")!=old.value("session","")
   ||r.value("unit_session",Json())!=old.value("unit_session",Json()))return;
  const auto state=r.value("result",Json::object()).value("state","");
  if(state!="pending"&&state!="acknowledged"&&state!="refused"&&state!="unknown")return;
  const auto previous=old.value("result",Json::object()).value("state","");
  if((previous=="acknowledged"||previous=="refused")&&state!=previous)return;
  results_[unit]=r;
 }
 void loop()noexcept{
  for(;;){Json request;
   {std::unique_lock<std::mutex>lock(mutex_);wake_.wait(lock,[this]{return quit_||!queue_.empty();});if(quit_)return;
    request=queue_.front();queue_.pop_front();
    if(!matches(request)){auto r=request;r["result"]={{"state","refused"},{"reason","Dryer changed before dispatch; reopen controls."}};record(r);continue;}}
   try{
    auto payload=request;const auto action=payload.at("action").get<std::string>();payload.erase("action");
    if(request.value("native_openace",false)){
     auto command=std::string(action=="start"?"OPENACE_DRY":"OPENACE_DRY_STOP")+" UNIT="+request.at("unit").get<std::string>();
     if(action=="start")command+=(request.contains("material")?
      " MATERIAL="+request.at("material").get<std::string>():
      " TEMP="+std::to_string(request.at("temperature_c").get<int>()))+
      " MINUTES="+std::to_string(request.at("duration_minutes").get<int>());
     command+=" ID="+request.at("id").get<std::string>();
     const auto reply=Json::parse(http_.post("/printer/gcode/script",Json{{"script",command}}.dump()));
     auto result=request;
     if(reply.contains("error"))result["result"]={{"state","refused"},{"reason",reply.at("error").value("message","Dryer command refused.")}};
     else if(reply.contains("result"))result["result"]={{"state","acknowledged"},{"reason",""}};
     else throw std::runtime_error("Missing dryer response");
     std::lock_guard<std::mutex>lock(mutex_);record(result);continue;
    }
    auto reply=Json::parse(http_.post("/printer/wmp/dryer/"+action,payload.dump()));
    if(reply.contains("error"))throw std::runtime_error(reply["error"].dump());
    auto result=reply.at("result");
    for(const auto*key:{"id","session","unit","unit_session","action"})if(result.at(key)!=request.at(key))throw std::runtime_error("Dryer response changed");
    std::lock_guard<std::mutex>lock(mutex_);record(result);
   }catch(...){std::lock_guard<std::mutex>lock(mutex_);auto r=request;
    r["result"]={{"state","unknown"},{"reason","Delivery outcome unknown. Inspect status; Stop remains available."}};record(r);}
  }
 }
public:
 explicit DryerWorker(wmp_openace::HttpPort&http):http_(http),thread_([this]{loop();}){}
 ~DryerWorker(){{std::lock_guard<std::mutex>lock(mutex_);quit_=true;}wake_.notify_all();thread_.join();}
 void observe(const Json&snapshot){std::lock_guard<std::mutex>lock(mutex_);
  if(snapshot_.value("dryer_session","")!=snapshot.value("dryer_session","")){results_=Json::object();queue_.clear();}
  for(const auto*key:{"owner","fresh","dryer_protocol","dryer_session","dryers"}){
   const auto value=snapshot.find(key);
   if(value==snapshot.end())snapshot_.erase(key);
   else if(!snapshot_.contains(key)||snapshot_.at(key)!=*value)snapshot_[key]=*value;
  }
  observed_=Clock::now();
  for(auto it=results_.begin();it!=results_.end();){
   const auto device=snapshot_.value("dryers",Json::object()).value(it.key(),Json::object());
   if(device.contains("session")&&device["session"]!=it.value().value("unit_session",Json()))it=results_.erase(it);else ++it;
  }
  for(const auto&r:snapshot.value("dryer_operations",Json::object())){
   if(!matches(r))continue;
   const auto unit=r.value("unit","");if(!results_.contains(unit))results_[unit]=r;
   record(r);
  }
 }
 bool submit(const std::string&unit,bool start,int temperature,int minutes,const std::string&material={}){
  std::lock_guard<std::mutex>lock(mutex_);if(!current()||queue_.size()>=16)return false;
  const auto state=snapshot_.value("dryers",Json::object()).value(unit,Json::object());
  Json request={{"session",snapshot_.at("dryer_session")},{"unit",unit},{"unit_session",state.value("session",Json())},{"action",start?"start":"stop"}};
  if(!matches(request))return false;
  const bool native=state.value("native_openace",false);
  if(native){
   if(unit.empty()||unit.size()>64||unit.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)return false;
   request["native_openace"]=true;
  }
  const auto previous=results_.value(unit,Json::object()).value("result",Json::object()).value("state","");
  if(start){
   if(previous=="pending"||previous=="unknown")return false;
   const auto limits=state.value("limits",Json::object());
   if(minutes<1||minutes>limits.value("maximum_minutes",0))return false;
   if(!material.empty()){
    if(!native||material.size()>16||material.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ")!=std::string::npos)return false;
    const auto policy=state.value("policy",Json());
    if(!policy.is_object())return false;
    const auto options=policy.value("choices",Json());
    if(!options.is_array()||std::none_of(options.begin(),options.end(),[&](const Json&option){
      return option.is_object()&&option.value("material",Json())==Json(material);
    }))return false;
    request["material"]=material;
   }else if((native&&state.contains("policy"))||temperature<limits.value("minimum_c",1)||temperature>limits.value("maximum_c",0))return false;
   const auto phase=state.value("state","unknown");if(phase!="stop"&&(native||phase!="unknown"))return false;
   request["temperature_c"]=temperature;request["duration_minutes"]=minutes;
  }else{
   // Remove an unsent Start; already-dispatched requests precede Stop on this
   // dedicated worker. It never waits behind filament movement or G-code.
   if(previous=="pending"&&results_[unit].value("action","")=="stop")return true;
   for(auto it=queue_.begin();it!=queue_.end();)if(it->value("unit","")==unit)it=queue_.erase(it);else ++it;
  }
  request["id"]="dryer-"+std::to_string(Clock::now().time_since_epoch().count())+"-"+std::to_string(++serial_);
  auto result=request;result["result"]={{"state","pending"},{"reason","Sending dryer request"}};results_[unit]=result;
  queue_.push_back(request);wake_.notify_all();return true;
 }
 Json result(const std::string&unit)const{std::lock_guard<std::mutex>lock(mutex_);return results_.value(unit,Json::object());}
};
}}
