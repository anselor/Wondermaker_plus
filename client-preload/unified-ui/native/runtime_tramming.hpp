// SPDX-License-Identifier: GPL-3.0-or-later
// Runtime bed tramming: the Maintenance list row, START ahead of the stock
// selection, the cleaning stage, measuring, and CONTINUE to the stock run.
#pragma once
#include "runtime.hpp"
namespace wmp_ui { namespace native {
inline bool Runtime::tramming_available(const Json&data)const{
 return mode_of(data).controlled()&&data.value("bed_level",Json::object()).value("protocol",0)==1;
}
inline void Runtime::install_tramming_row(){
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 if(!tramming_available(data)){
  screen_log("WM+ tramming row not added: owner ",data.value("owner","").c_str()," protocol ",data.value("bed_level",Json::object()).value("protocol",Json(0)).dump().c_str());
  return;
 }
 bed_level_panel_.dispatch=[this](const std::string&action){
  if(action=="CLOSE"||action=="DONE"){if(!bed_level_running_)bed_level_panel_.dismiss();}
  // The stock START is sent again from the GUI tick, outside this click.
  else if(action=="CONTINUE"){if(!bed_level_running_)tramming_continue_=true;}
  else if(action=="STOP"){request_calibration_cancel();update_bed_level(*stock_snapshot());}
  else if(action=="MEASURE")start_bed_level("");
  else if(action=="HEAT")start_bed_level("clean");
 };
 if(!tramming_row_.install())screen_log("WM+ tramming row not added: Maintenance list not found");
}
// START with Bed Tramming selected opens tramming first. The stock START is
// held and sent again by CONTINUE, so the rest of the selection runs after.
inline bool Runtime::offer_tramming(void*start_button){
 if(tramming_continuing_||!tramming_row_.selected()||!stock_object_valid(start_button))return false;
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 if(!tramming_available(data)||bed_level_running_||!stock_maintenance_allowed())return false;
 const auto vendor=nozzle_scrub_vendor();
 bool others=false;for(int i=0;i<4;++i)others=others||vendor.selected[i]!=0;
 auto*layer=stock_function<void*(*)(void*)>(lv_disp_get_layer_sys)(nullptr);
 if(!bed_level_panel_.create(surface::tab_pane(layer)))return false;
 tramming_start_=start_button;tramming_continue_=false;
 bed_level_binding_=CalibrationBinding{};bed_level_delivery_.store(0);
 bed_level_panel_.sequence(others);
 update_bed_level(data);
 return true;
}
inline void Runtime::continue_tramming(){
 tramming_continue_=false;
 const bool others=bed_level_panel_.sequence();
 auto*start=tramming_start_;tramming_start_=nullptr;
 bed_level_panel_.dismiss();tramming_row_.clear();
 if(!others||!stock_object_valid(start))return;
 tramming_continuing_=true;
 try{stock_function<int(*)(void*,int,void*)>(lv_event_send)(start,7,nullptr);}catch(...){}
 tramming_continuing_=false;
}
inline void Runtime::start_bed_level(const std::string&stage){
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 if(bed_level_running_||!command_worker_||!command_http_||!calibration_cancel_worker_||!tramming_available(data))return;
 if(!begin_stock_calibration()){request_maintenance_refusal();return;}
 {
  std::lock_guard<std::mutex>lock(mutex_);
  bed_level_binding_=calibration_binding_;calibration_queued_=true;
 }
 const auto binding=bed_level_binding_;
 const auto script="_WMP_BED_LEVEL SESSION="+binding.session+" REQUEST="+binding.request+" SEQUENCE=0"+(stage.empty()?std::string():" STAGE="+stage);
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
 if(tramming_continue_&&!bed_level_running_){continue_tramming();return;}
 if(!bed_level_panel_.open()&&!bed_level_running_)return;
 const bool fresh=mode_of(data).live_controlled();
 auto result=data.value("bed_level",Json::object()).value("result",Json::object());
 const bool matched=fresh&&!bed_level_binding_.request.empty()
  &&result.value("session","")==bed_level_binding_.session
  &&result.value("request","")==bed_level_binding_.request;
 if(!matched)result=Json::object();
 const auto state=result.value("state","");
 const auto delivery=bed_level_delivery_.load();
 if(bed_level_running_){
  const bool restarted=fresh&&data.value("calibration_session","")!=bed_level_binding_.session;
  const bool finished=state=="complete"||state=="failed"||state=="stopped"||state=="cleaning"||state=="cooled";
  if(restarted||(delivery!=1&&matched&&finished)||(delivery==3&&!matched&&fresh)){
   stock_calibration_enqueue_failed();bed_level_running_=false;
   if(restarted)result["message"]="Klipper restarted. Measure again to get current readings.";
   else if(!matched)result["message"]="The printer refused the bed tramming request.";
  }else{
   bool cancel_requested=false;
   {std::lock_guard<std::mutex>lock(mutex_);cancel_requested=calibration_cancel_requested_;}
   if(cancel_requested)result["state"]="stopping";
   else if(state!="measuring"&&state!="heating")result["state"]="preparing";
   if(!fresh||delivery==4)result["message"]="Waiting for the printer to confirm the request.";
  }
 }
 if(result.contains("error")&&result.value("message","").empty())result["message"]=result["error"];
 result["fresh"]=fresh;
 bed_level_panel_.update(result);
}
}}
