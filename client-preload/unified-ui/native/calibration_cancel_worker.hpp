// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"
#include "../../openace-compat/screen1113/source/client/worker_bridge.hpp"
#include "helper_worker.hpp"
namespace wmp_ui { namespace native {
// Shared bounded connection for calibration and identification Cancel.
// No polling, G-code fallback, retry or extra worker thread.
class CalibrationCancelWorker {
 struct Outcome{bool acknowledged=false;std::string message;};
 using Worker=HelperWorker<Json,Outcome>;
 wmp_openace::HttpPort&http_;bool identification_=false;Json request_=Json::object();
 Worker worker_; // Declared last: its thread reads the fields above.
 // The binding names the run this Cancel was pressed for; it is kept here to
 // fold repeated presses and to word the reply. Only the calibration request
 // id is sent: it stops a run whose first stage has not arrived yet.
 static bool valid(const Json&r){
  if(!r.is_object()||r.size()!=2)return false;
  for(const auto*key:{"session","request"})if(!r.contains(key)||!r[key].is_string()||r[key].get<std::string>().size()!=32||r[key].get<std::string>().find_first_not_of("0123456789abcdef")!=std::string::npos)return false;
  return true;
 }
 void run(Worker::Lock&held,const Json&request){
   const bool identification=identification_;held.unlock();
   bool confirmed=false;std::string message;
   try{const auto body=identification?Json::object():Json{{"request",request.at("request")}};
    const auto reply=Json::parse(http_.post(identification?"/printer/wmp/identification/cancel":"/printer/wmp/calibration/cancel",body.dump()));
    // Klipper echoes nothing; one Cancel is in flight at a time, so this
    // reply answers it.
    const auto result=reply.value("result",Json::object());
    confirmed=!reply.contains("error")&&(result.value("state","")=="requested"||result.value("state","")=="noop");
    if(confirmed&&result.value("target_request",request.value("request",""))!=request.value("request",""))
     message=identification?"Stopping the head identification that is currently running.":"Stopping the calibration that is currently running.";
    const auto error=reply.value("error",Json());
    if(error.is_object())message=error.value("message",message);
    else if(error.is_string())message=error.get<std::string>();
   }catch(...){}
   held.lock();worker_.result().acknowledged=confirmed;
   worker_.result().message=!message.empty()?message:confirmed?"Cancellation requested. Waiting for the printer to stop.":"Cancellation delivery is unconfirmed. Press Cancel again to retry.";
 }
public:
 explicit CalibrationCancelWorker(wmp_openace::HttpPort&http)
  :http_(http),worker_("calibration cancel",[this](Worker::Lock&held,Json&request){run(held,request);}){}
 bool enqueue(const Json&r,bool identification){
  if(!valid(r))return false;
  std::lock_guard<std::mutex>lock(worker_.mutex());auto&out=worker_.result();
  if(r==request_&&identification==identification_&&(worker_.active()||out.acknowledged))return true;
  if(worker_.stopping()||worker_.active())return false;
  request_=r;identification_=identification;out.acknowledged=false;out.message="Requesting cancellation...";worker_.post(r);return true;
 }
 bool request(const Json&r){return enqueue(r,false);}
 bool request_identification(const Json&r){return enqueue(r,true);}
 Json result()const{std::lock_guard<std::mutex>lock(worker_.mutex());const auto&out=worker_.result();
  return {{"binding",request_},{"kind",identification_?"identification":"calibration"},{"delivery_pending",worker_.active()},{"acknowledged",out.acknowledged},{"message",out.message}};}
};
}}
