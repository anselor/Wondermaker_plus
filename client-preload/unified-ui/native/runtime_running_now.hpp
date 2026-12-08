// SPDX-License-Identifier: GPL-3.0-or-later
// Runtime running operations list and the yield to a stopped printer.
#pragma once
#include "runtime.hpp"
namespace wmp_ui { namespace native {
inline bool Runtime::printer_stopped(const Json&data){
 const auto state=data.value("printer_state","");
 return state=="shutdown"||state=="error"||state=="disconnected"||state=="startup";
}
inline void Runtime::yield_to_stopped_printer(){
 bool released=false;
 if(home_active_&&!platform_stall_panel_){
  home_status_.close();home_active_=home_terminal_=manual_raise_pending_=false;
  clearance_ticket_.clear();clearance_confirm_=clearance_confirm_home_=clearance_rehome_=false;released=true;
 }
 if(bed_level_running_||bed_level_panel_.open()){bed_level_running_=false;bed_level_panel_.dismiss();released=true;}
 // Home and bed level hold the calibration reservation without a vendor
 // worker; a running vendor worker keeps its own (it is not released here).
 if(released)stock_calibration_enqueue_failed();
 dock_rehome_notice_.close();
 openace_activity_.yield();
 running_now_view_.close_list();running_now_view_.close_dialog();
}
inline void Runtime::update_running_now(const Json&data){
 RunningNowFacts facts;
 facts.calibration=stock_calibration_reserved()?"running":
  *nozzle_scrub_vendor_data<const volatile std::uint32_t>(auto_checking_status)==14?"result":"";
 facts.calibration_shown=calibration_status_.result_shown();
 facts.scrub=scrub_.running_now(&facts.scrub_shown);
 running_scrub_=facts.scrub+(facts.scrub_shown?" shown":"");
 facts.openace_shown=openace_activity_.shown_result();
 facts.procedure_shown=filament_procedure_.shown_result();
 if(facts.openace_shown.empty())facts.openace_shown=facts.procedure_shown;
 facts.discarded=running_discarded_;
 // The openACE activity page registers through its ProcedureView.
 facts.views.push_back([this](RunningNow&r){
  const auto&p=openace_activity_.procedure();
  if(openace_activity_.operation().empty()||p.running_key!="openace:"+openace_activity_.operation())return;
  report_procedure(r,p,!openace_activity_.shown_result().empty());
 });
 // Auto-preload: its load, and the heads holding filament.
 facts.views.push_back([this](RunningNow&r){preload_.report(r);});
 running_preload_=preload_.signature();
 report_running_now(running_now_,data,facts);
}
inline void Runtime::open_running(const std::string&key){
 running_now_.viewed(key);
 if(key=="save-calibration"){
  if(!running_now_view_.show_save_dialog(calibration_discard_offered(*stock_snapshot())))navigation_refused("The save choice could not open. Try again.");
  return;
 }
 // A calibration run still out returns to its own page (e3ba166).
 if(key=="calibration"){if(calibration_run_open()&&stock_)stock_("auto_checking_page");return;}
 // The scrub is shown on the calibration page: opened when it is not open,
 // the next GUI tick builds the scrub there in its current stage.
 if(key=="nozzle-scrub"){if(calibration_run_open()&&stock_&&!calibration_status_.page())stock_("auto_checking_page");return;}
 // Auto-preload: the load's progress or result, else the held heads' pages.
 if(key=="preload"||key=="preload-heads"){open_preload("");return;}
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 const auto job=data.value("job",Json::object()).value("state","");
 if(key.compare(0,8,"openace:")==0){
  // During a print its card is on the print page, or the print preparation
  // list shows it as a step; otherwise the activity view opens over
  // Filaments once no other dialog holds it back.
  if(job=="printing"||job=="paused"){print_preparation_navigation("main_page");if(stock_)stock_("main_page");}
  else request(7);
  return;
 }
 const auto colon=key.find(':');if(colon==std::string::npos)return;
 const auto kind=key.substr(0,colon),id=key.substr(colon+1);
 const auto record=data.value(kind=="service"?"filament_service":kind=="toolhead"?"toolhead_operation":"filament_operation",Json::object());
 const auto head=record.is_object()&&record.value("id","")==id?record.value("head",""):std::string();
 if(head.size()!=2||head[0]!='h'||head[1]<'0'||head[1]>'3')return;
 pending_reopen_=key;request(1+(head[1]-'0'));
}
inline void Runtime::reopen_running(){
 const auto key=pending_reopen_;pending_reopen_.clear();
 const auto colon=key.find(':');if(colon==std::string::npos)return;
 const auto kind=key.substr(0,colon),id=key.substr(colon+1);
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 auto*content=stock_filament_.content();const auto head="h"+std::to_string(tool_head_);
 if(kind=="service")filament_procedure_.reopen_service(content,data,head);
 else if(filament_procedure_.has_result()&&filament_procedure_.request()==id)filament_procedure_.reopen_result(content,data);
 else{
  const auto record=data.value(kind=="toolhead"?"toolhead_operation":"filament_operation",Json::object());
  if(!record.is_object()||record.value("id","")!=id)return;
  const auto state=record.value("state","");
  filament_procedure_.open_tracking(content,data,head,record.value("action",""),
   {id,state=="running"||state=="pending"?"pending":state=="failed"?"failed":"unknown",record.value("message","")});
 }
 stock_filament_.interaction_blocked(filament_procedure_.active());
}
inline void Runtime::save_calibration(){
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 const auto job=data.value("job",Json::object()).value("state","");
 if(!data.value("fresh",false)||job=="printing"||job=="paused"||calibration_run_open()){
  navigation_refused("Save the calibration when the printer is idle.");return;
 }
 if(!calibration_sender_||!calibration_sender_("SAVE_CONFIG"))navigation_refused("The save was not sent. Try again.");
}
inline std::string Runtime::bed_mesh_discard_reply(const std::string&body){
 try{
  const auto store=Json::parse(body).at("result").at("gcode_store");
  for(auto it=store.rbegin();it!=store.rend();++it){
   auto text=it->value("message","");if(text.compare(0,3,"// ")==0)text.erase(0,3);
   for(const auto*prefix:{"Discarded the new bed mesh","There is no unsaved bed mesh","This mesh is already saved"})
    if(text.compare(0,std::strlen(prefix),prefix)==0)return text;
  }
 }catch(...){}
 return "";
}
inline bool Runtime::calibration_discard_offered(const Json&data){
 const auto sections=data.value("calibration_pending",Json::array());
 const bool mesh=std::find(sections.begin(),sections.end(),Json("bed_mesh default"))!=sections.end();
 return !mesh||data.value("bed_mesh_discard_available",false);
}
inline void Runtime::discard_calibration(){
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 const auto sections=data.value("calibration_pending",Json::array());
 for(const auto&s:sections)if(std::find(running_discarded_.begin(),running_discarded_.end(),s)==running_discarded_.end())running_discarded_.push_back(s);
 const bool mesh=std::find(sections.begin(),sections.end(),Json("bed_mesh default"))!=sections.end();
 if(!mesh||!data.value("bed_mesh_discard_available",false)||!command_worker_||!command_http_)return;
 if(!command_worker_->submit(1,[this]{
  std::string why;
  try{
   const auto reply=Json::parse(command_http_->post("/printer/gcode/script",Json{{"script","WMP_DISCARD_BED_MESH"}}.dump()));
   if(reply.contains("error"))why=reply.at("error").is_object()?reply.at("error").value("message",""):std::string("The new bed mesh was kept.");
   else why=bed_mesh_discard_reply(command_http_->get("/server/gcode_store?count=20"));
  }catch(...){why="The discard was not confirmed. Check the bed mesh before printing.";}
  const auto prefix=std::string("Error: ");if(why.compare(0,prefix.size(),prefix)==0)why.erase(0,prefix.size());
  if(!why.empty()){std::lock_guard<std::mutex>lock(mutex_);maintenance_refusal_=why;}
 }))navigation_refused("The discard was not sent. Try again.");
}
}}
