// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "openace_backend.hpp"
#include <mutex>
#include <chrono>
#include <functional>
#include <random>
#include <limits>
#include "print_request.hpp"
namespace wmp_ui {
// One-shot native standalone requests and shared physical heater controls.
// Network I/O runs only on the worker.
// A successful RPC is not completion: the subsequent heater target must match.
inline std::string filament_head_label_text(const std::string&head){return head_label(head,"this head");}
class StandaloneBackend : public Backend {
 // Plain progress text for the request being sent, naming the head.
 std::string progress_text()const{
  const auto head=filament_head_label_text(arguments_.value("head",""));
  if(action_=="take")return "Mounting "+head+"...";
  if(action_=="dock")return "Docking "+head+"...";
  if(action_=="load")return "Loading filament into "+head+"...";
  if(action_=="unload")return "Unloading filament from "+head+"...";
  if(action_=="step")return "Moving filament...";
  if(action_=="start_print")return "Starting the print...";
  if(action_=="temperature")return "Setting "+head+" temperature...";
  return "Saving...";
 }
 long long print_sequence_=0;std::string sequence_session_;
public:
 // Must stage the stock per-print context before dispatch. A false result must
 // mean no context was changed; an exception is an uncertain outcome.
 void print_context(std::function<bool(const Json&)> prepare,std::function<void(const std::string&)> settle={}){std::lock_guard<std::mutex>lock(mutex_);prepare_print_=std::move(prepare);settle_print_=std::move(settle);}
 std::string unavailable(const std::string&action)const override {
  std::lock_guard<std::mutex> lock(mutex_);return reason(action);
 }
 // A non-empty answer refuses the request before anything is staged.
 std::function<std::string(const Request&)> refusal;
 Receipt submit(const Request&incoming)override {
  if(refusal){const auto why=refusal(incoming);if(!why.empty())return {"","refused",why};}
  std::lock_guard<std::mutex> lock(mutex_);
  auto r=incoming;
  if(r.action=="save_identity"&&r.arguments.is_object()&&r.arguments.contains("draft")&&r.arguments["draft"].is_object()
     &&r.arguments["draft"].contains("identity"))filament_write_identity(r.arguments["draft"]["identity"]);
  bool staging=false;
  try {
  auto why=reason(r.action);if(!why.empty())return {"","refused",why};
  auto validation=validate(r.action,r.arguments);if(!validation.empty())return {"","refused",validation};
  if(delivery_inflight_||queued_||delivering_||waiting_)return {"","refused","Wait for the current operation to finish."};
  // Only a new explicit request retires the previous print reservation.
  if(action_=="start_print"&&print_prepared_&&receipt_.value("state","")=="unknown"&&settle_print_)settle_print_("retired");
  staging=true;
  cancel_queued_=cancel_sent_=false;recover_queued_=recover_sent_=false;print_prepared_=false;print_ace_revision_=snapshot_.value("ace_config_revision",Json());print_pairs_=Json::array();print_helper_session_=snapshot_.value(r.action=="step"?"extruder_service_session":"print_helper_session","");
  if(r.action=="start_print"&&r.owner=="openace")print_pairs_=openace_helper_print_request(snapshot_,r.arguments,"preparation").at("pairs");
  nozzle_session_=snapshot_.value("nozzle_session",r.owner=="standalone"?snapshot_.value("session",""):"");
  step_helper_session_=snapshot_.value("extruder_service_session","");refresh_queued_=refresh_sent_=false;
  arguments_=r.arguments;action_=r.action;id_=prefix_+std::to_string(++serial_);session_=snapshot_.value("session","");owner_=r.owner;revision_=r.revision;
  if(action_=="start_print"&&owner_=="standalone"&&snapshot_.value("print_sequence_protocol",0)==1){
   if(sequence_session_!=session_){sequence_session_=session_;print_sequence_=0;}
   print_sequence_=std::max(print_sequence_,snapshot_.value("print_request_sequence",0LL))+1;
   id_="print_"+std::to_string(print_sequence_);
  }
  print_request_=Json();
  if(action_=="start_print")print_request_=owner_=="openace"?openace_helper_print_request(snapshot_,arguments_,id_):standalone_print_request(snapshot_,arguments_,id_);
  receipt_={{"owner",owner_},{"session",session_},{"action",action_},{"state","pending"},{"message",progress_text()}};
  queued_=true;return {id_,"pending",action_=="start_print"?"Submitting print.":action_=="confirm_filament"?"Recording filament check.":(action_=="load"||action_=="unload"||action_=="take"||action_=="dock")?progress_text():action_=="step"?"Moving filament.":action_=="save_identity"?"Saving filament settings.":action_=="profile_import"?"Reading filament profiles.":action_=="save_nozzle"?"Saving nozzle settings.":"Setting heater target."};
  }catch(...){
   // Submission only stages work under this lock; no transport can run until
   // it returns. Roll back a new queue, but never clear an older active one.
   if(staging){queued_=false;waiting_=false;receipt_=Json::object();}
   return {"","refused","Request could not be prepared; nothing sent."};
  }
 }
 std::string unresolved_request_id()const{
  std::lock_guard<std::mutex> lock(mutex_);
  return queued_||waiting_||receipt_.value("state","")=="unknown"?id_:"";
 }
 bool machine_request_pending()const{
  std::lock_guard<std::mutex> lock(mutex_);
  const bool retained=action_=="start_print"||action_=="load"||action_=="unload"||action_=="take"||action_=="dock";
  const bool physical=retained||action_=="step"||action_=="temperature";
  return physical&&(delivery_inflight_||queued_||delivering_||waiting_);
 }
 void observe(Json&normalized,std::chrono::steady_clock::time_point received=std::chrono::steady_clock::now(),bool unchanged=false) {
  std::lock_guard<std::mutex> lock(mutex_);
  if(!unchanged||!snapshot_.is_object()||!snapshot_.value("fresh",false))snapshot_=normalized;
  else{
   // A heat-only subscription update with identical displayed heat retains
   // the command evidence. Local receipts can change between worker ticks.
   const auto incoming=normalized.find("receipts");
   if(incoming==normalized.end())snapshot_.erase("receipts");
   else if(!snapshot_.contains("receipts")||snapshot_.at("receipts")!=*incoming)snapshot_["receipts"]=*incoming;
  }
  observed_at_=received;
  if(waiting_||((action_=="start_print"||action_=="step"||action_=="load"||action_=="unload"||action_=="take"||action_=="dock")&&receipt_.value("state","")=="unknown")){
   if(snapshot_.value("owner","")!=owner_||snapshot_.value("session","")!=session_)finish("unknown","Printer ownership changed after dispatch.");
   else if(action_=="save_nozzle"&&snapshot_.value("nozzle_session",owner_=="standalone"?session_:"")!=nozzle_session_)finish("unknown","The printer restarted. Check the nozzle settings.");
   else if(action_=="start_print"&&owner_=="openace") {
    const auto result=snapshot_.value("print_submission",Json::object());const auto job=snapshot_.at("job");const auto ace_job=snapshot_.value("ace_job",Json());
    bool matched=result.value("id","")==id_&&result.value("session","")==print_helper_session_&&result.value("file","")==arguments_.value("file","");
    auto state=job.value("state","");
    if(matched&&result.value("state","")=="refused")finish("refused","Print was refused before preparation; nothing started.");
    else if(matched&&result.value("state","")=="not_started")finish("refused",(std::string("Print was not started. ")+result.value("error","").substr(0,240)).c_str());
    else if(matched&&result.value("state","")=="submitted"&&ended_job(result))finish("complete",ended_job(result));
    else if(matched&&result.value("state","")=="pending"&&snapshot_.value("fresh",false)){readbacks_=0;waiting_=true;receipt_["state"]="pending";receipt_["message"]="Reading/processing G-code.";}
    else if(matched&&result.value("state","")=="submitted"&&job.value("id","")==arguments_.value("file","")&&(state=="printing"||state=="paused")&&ace_job.is_object()&&ace_job.value("active",false)&&ace_job.value("source","")=="override"&&ace_job.value("file","")==arguments_.value("file","")&&ace_job.value("pairs",Json())==print_pairs_&&ace_job.value("config_revision",Json())==print_ace_revision_)finish("complete","Print started.");
    else if(matched&&result.value("state","")=="unknown"){
     auto message=std::string("The print start was not confirmed. Check the print screen before starting again.");
     auto reason=operation_display_text(result,"error","").substr(0,240);
     if(!reason.empty())message+=" "+reason;
     finish("unknown",message.c_str());
    }else if(++readbacks_>=10)finish("unknown","The print start was not confirmed. Check the print screen before starting again.");
   }
   else if(action_=="start_print") {
    const auto result=snapshot_.value("print_submission",Json::object());const auto job=snapshot_.at("job");
    bool matched=result.value("id","")==id_&&result.value("session","")==session_&&result.value("file","")==arguments_.value("file","");
    auto state=job.value("state","");
    if(matched&&result.value("state","")=="refused")finish("refused","Print was refused before preparation; nothing started.");
    else if(matched&&result.value("state","")=="not_started")finish("refused",(std::string("Print was not started. ")+operation_display_text(result,"error","").substr(0,240)).c_str());
    else if(matched&&result.value("state","")=="pending"&&snapshot_.value("fresh",false)){
     // Current owned preparation is positive evidence, even for a large file.
     // Do not expire it after ten polls or resend a start whose reply was lost.
     readbacks_=0;waiting_=true;receipt_["state"]="pending";receipt_["message"]="Reading/processing G-code.";
    }
    else if(matched&&result.value("state","")=="submitted"&&ended_job(result))finish("complete",ended_job(result));
    else if(matched&&result.value("state","")=="submitted"&&job.value("id","")==arguments_.value("file","")&&(state=="printing"||state=="paused"||state=="complete"))finish("complete","Print started.");
    else if((matched&&result.value("state","")=="unknown")||++readbacks_>=10)finish("unknown","The print start was not confirmed. Check the print screen before starting again.");
   }
   else if(action_=="step") {
    const auto result=snapshot_.value("extruder_service",Json::object());
    const auto helper=snapshot_.value("extruder_service_session","");
    const bool matched=result.value("id","")==id_&&result.value("session","")==print_helper_session_&&helper==step_helper_session_&&result.value("head","")==arguments_.value("head","")&&result.value("requested_mm",0)==arguments_.value("mm",0);
    if(matched&&result.value("state","")=="complete"&&result.value("settled_mm",Json())==arguments_.at("mm")&&result.value("motion_settled",false))finish("complete","Extruder step completed.");
    else if(matched&&result.value("state","")=="refused")finish("refused",result.value("reason","Extrusion refused before motion.").c_str());
    else if(matched&&result.value("state","")=="running") {waiting_=true;readbacks_=0;receipt_["state"]="pending";receipt_["message"]=result.value("cancel_requested",false)?"Stopping filament movement; waiting for cleanup.":"Moving filament.";}
    else if(matched&&result.value("state","")=="interrupted"&&result.value("motion_settled",false)&&(result.value("assist_cleanup","")=="not_needed"||result.value("assist_cleanup","")=="confirmed"))finish("failed",result.value("reason","Filament movement stopped.").c_str());
    else if((matched&&result.value("state","")!="running")||++readbacks_>=10)finish("unknown","Extrusion outcome unknown; inspect filament before continuing.");
   }
   else if(action_=="load"||action_=="unload") {
    const auto publication=snapshot_.value("openace_progress",Json::object());
    const auto progress=publication.value("operation",Json());
    const auto source=arguments_.value("source",std::string());
    const bool ace_complete=owner_=="openace"&&snapshot_.value("fresh",false)&&!source.empty()&&source.compare(0,9,"external:")!=0&&
     publication.value("schema",Json())==Json(1)&&publication.value("session",std::string())==session_&&
     progress.is_object()&&progress.value("id",std::string())==id_&&
     progress.value("head",std::string())==arguments_.value("head",std::string())&&
     progress.value("kind",std::string())==(action_=="unload"?"unload":"select")&&
     (action_=="unload"||progress.value("source",Json())==Json(source))&&progress.value("result",Json())==Json("complete");
    const auto result=snapshot_.value("filament_operation",Json::object());
    if(ace_complete)finish("complete",action_=="load"?"openACE verified the selected source loaded.":"openACE reports the head empty.");
    else if(result.value("id","")==id_&&result.value("session","")== (owner_=="openace"?print_helper_session_:session_)&&result.value("head","")==arguments_.value("head","")&&result.value("action","")==action_){
     if(result.value("state","")=="complete")finish("complete",owner_=="openace"?(action_=="load"?"openACE verified the selected source loaded.":"openACE reports the head empty."):operation_display_text(result,"message","Filament operation complete.").c_str());
     else if(result.value("state","")=="refused")finish("refused",operation_display_text(result,"message","Filament movement could not start. Try again when the printer is ready.").c_str());
     else if(result.value("state","")=="failed")finish("failed",operation_display_text(result,"message","Procedure stopped.").c_str());
     else if(result.value("state","")=="running"){waiting_=true;receipt_["state"]="pending";receipt_["message"]=operation_display_text(result,"message","Preparing filament");}
     else if(result.value("state","")=="unknown")finish("unknown",operation_display_text(result,"message","Procedure interrupted; inspect filament before another operation.").c_str());
    }else if(++readbacks_>=10)finish("unknown","Procedure outcome was not confirmed; inspect the filament.");
   }
   else if(action_=="profile_import") {
    const auto result=snapshot_.value("profile_import",Json::object());
    if(result.value("id","")==id_){const auto state=result.value("state","");
     if(state=="error")finish("failed",operation_display_text(result,"message","Import failed").c_str());
     else if(state=="files"||state=="review"||state=="saved")finish("complete","Import result ready.");
    }else if(++readbacks_>=10)finish("unknown","Import result unavailable. Refresh to inspect the catalogue.");
   }
   else if(action_=="take"||action_=="dock") {
    const auto result=snapshot_.value("toolhead_operation",Json::object());
    if(result.value("id","")==id_&&result.value("session","")== (owner_=="openace"?print_helper_session_:session_)&&result.value("head","")==arguments_.value("head","")&&result.value("action","")==action_){
     const auto state=result.value("state","");const auto message=operation_display_text(result,"message","");
     if(state=="complete"||state=="refused"||state=="unknown"||state=="failed")finish(state.c_str(),message.c_str());
     else if(state=="running"){waiting_=true;receipt_["state"]="pending";receipt_["message"]=message;}
    }else if(++readbacks_>=10)finish("unknown","Toolhead result unavailable; inspect the printer.");
   }
   else if(action_=="confirm_filament") {
    bool matched=false;for(const auto&head:snapshot_.at("heads"))if(head.at("id")==arguments_.at("head")){auto loaded=head.value("loaded",Json::object());matched=loaded.value("state","")==arguments_.at("state")&&(loaded.value("evidence","")=="operator"||loaded.value("evidence","")=="sensor");}
    if(matched)finish("complete","Operator filament check recorded.");else if(++readbacks_>=3)finish("unknown","Filament check was not confirmed.");
   }
   else if(action_=="save_nozzle") {
    const auto result=snapshot_.value("nozzle_save",Json::object());
    if(result.value("id","")==id_&&result.value("session","")==nozzle_session_&&result.value("head","")==arguments_.value("head","")){
     const auto values=snapshot_.value("nozzle_settings",Json::object()).value(arguments_.at("head").get<std::string>(),Json::object());
     if(result.value("state","")=="complete"&&values.value("diameter",0.0)==arguments_.value("diameter",-1.0)&&values.value("material","")==arguments_.value("material",""))finish("complete",!values.value("apply_error",std::string()).empty()?("Saved. Diameter not applied: "+values.value("apply_error",std::string())+". Save again to retry.").c_str():values.value("apply_pending",false)?"Saved. Diameter will apply when the printer is idle.":values.value("restart_required",false)?"Saved. Restart Klipper to apply the diameter.":"Nozzle settings saved.");
     else if(result.value("state","")=="failed")finish("failed",operation_display_text(result,"message","Nozzle save failed").c_str());
     else if(++readbacks_>=3)finish("unknown","The nozzle settings were not confirmed. Check them and save again if needed.");
    }else if(++readbacks_>=3)finish("unknown","The nozzle settings were not confirmed. Check them and save again if needed.");
   }
   else if(action_=="save_identity") {
    bool matched=false;const auto&draft=arguments_.at("draft");
    for(const auto&source:snapshot_.value("sources",Json::array()))if(source.value("id","")==draft.value("id",""))matched=source.value("identity",Json::object())==draft.at("identity");
    if(matched)finish("complete","Filament settings confirmed.");
    else if(++readbacks_>=3)finish("unknown","Filament settings were not confirmed; refresh before retrying.");
   }else {
    bool matched=false;for(const auto&h:snapshot_.value("heads",Json::array()))if(h.value("id","")==arguments_.value("head",""))matched=h.value("target",-1)==arguments_.value("target",-2);
    if(matched)finish("complete","Heater target confirmed.");
    else if(++readbacks_>=3)finish("unknown","Requested target was not confirmed; check the heater state.");
   }
  }
  if(!id_.empty())normalized["receipts"][id_]=receipt_;
 }
 bool cancel_filament(const std::string&id){return cancel_operation(id);}
 bool cancel_operation(const std::string&id){
  std::lock_guard<std::mutex> lock(mutex_);
  if(!can_cancel(id)){report_rejection("filament cancel",control_reason(id,false));return false;}
  if(cancel_queued_||cancel_sent_){report_rejection("filament cancel","Cancellation already queued or sent: queued="+std::to_string(cancel_queued_)+", sent="+std::to_string(cancel_sent_));return false;}
  cancel_queued_=true;receipt_["message"]="Requesting cancellation.";return true;
 }
 std::string resume_refusal()const{std::lock_guard<std::mutex>lock(mutex_);return resume_refusal_;}
 bool can_stop_step(const std::string&id)const{
  std::lock_guard<std::mutex> lock(mutex_);
  return action_=="step"&&can_cancel(id)&&!cancel_queued_&&!cancel_sent_;
 }
 bool resume_step(const std::string&id){
  std::lock_guard<std::mutex>lock(mutex_);
  const auto record=snapshot_.value("extruder_service",Json::object());
  if(!fresh_snapshot()||!valid_step_record(record)||record.value("id","")!=id||record.value("state","")!="running"||
     record.value("session","")!=snapshot_.value("extruder_service_session","")||
     (!mode_of(snapshot_).controlled()))return false;
  if(action_=="step"&&id_==id&&owner_==snapshot_.value("owner","")&&session_==snapshot_.value("session","")&&
     print_helper_session_==record.value("session","")&&step_helper_session_==snapshot_.value("extruder_service_session",""))return true;
  if(delivery_inflight_||queued_||waiting_||(receipt_.is_object()&&receipt_.value("state","")=="unknown"))return false;
  bind_step(record,"pending","Reconnected to running filament movement.");
  cancel_queued_=cancel_sent_=recover_queued_=recover_sent_=refresh_queued_=refresh_sent_=false;
  waiting_=true;readbacks_=0;return true;
 }
 bool can_refresh_step()const{
  std::lock_guard<std::mutex>lock(mutex_);return refreshable_step()&&!refresh_queued_&&!refresh_sent_;
 }
 bool refresh_step(){
  std::lock_guard<std::mutex>lock(mutex_);
  if(!refreshable_step()||refresh_queued_||refresh_sent_)return false;
  const auto record=snapshot_.at("extruder_service");
  // Bind a persisted request after UI/printer restart without resubmitting it.
  bind_step(record,"unknown","Refreshing recorded movement result.");
  refresh_queued_=true;return true;
 }
 void deliver_stop(wmp_openace::HttpPort&http){deliver_cancel(http);deliver_live_stop(http);deliver_refresh(http);}
 // Stop the filament movement that live status shows on this head, whatever
 // request started it. It uses only the live record, never a remembered one.
 // openACE holds a stop until its pull-back ends; a second, id-bound abort
 // without an intent stops at once (openace-status-v1).
 bool stop_openace_now(const std::string&operation){
  if(operation.empty()||operation.size()>96)return false;
  std::lock_guard<std::mutex>lock(mutex_);
  openace_stop_now_={{"id",operation},{"reason","Stopped from the printer screen"}};
  return true;
 }
 // Stop an openACE operation by its id, whoever started it. The first stop
 // lets a pull-back finish (intent "stop"); immediate stops at once.
 bool stop_openace(const std::string&operation,bool immediate){
  if(operation.empty()||operation.size()>96)return false;
  std::lock_guard<std::mutex>lock(mutex_);
  openace_stop_now_={{"id",operation},{"reason","Stopped from the printer screen"}};
  if(!immediate)openace_stop_now_["intent"]="stop";
  return true;
 }
 // Stop the filament procedure Klipper runs now, whoever started it (an
 // auto-preload load): Klipper stops the procedure running at that moment.
 bool stop_live_filament(){std::lock_guard<std::mutex>lock(mutex_);live_filament_stop_=true;return true;}
 bool stop_live_step(const Json&record){
  if(!record.is_object())return false;
  const auto state=record.value("state","");
  const auto head=record.value("head","");
  if((state!="running"&&state!="pending")||head.size()!=2||head[0]!='h'||head[1]<'0'||head[1]>'3')return false;
  std::lock_guard<std::mutex>lock(mutex_);
  live_stop_=Json::object(); // Klipper stops the extrusion running now.
  return true;
 }
 bool resume_filament(const std::string&id){return resume_operation(id,false);}
 bool resume_toolhead(const std::string&id){return resume_operation(id,true);}
 bool resume_running_toolhead(const std::string&id){return resume_operation(id,true,true);}
private:
 bool resume_operation(const std::string&id,bool tool,bool running=false){
  std::lock_guard<std::mutex> lock(mutex_);
  const auto operation=snapshot_.value(tool?"toolhead_operation":"filament_operation",Json::object());
  const auto owner=snapshot_.value("owner","");
  const auto head=operation.value("head",""),action=operation.value("action",""),session=snapshot_.value(owner=="openace"?"print_helper_session":"session","");
  const bool supported=owner=="standalone"||(owner=="openace"&&operation.value("openace_recovery_supported",false));
  const auto token=[](const std::string&s,std::size_t max){return !s.empty()&&s.size()<=max&&s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==std::string::npos;};
  resume_refusal_.clear();
  auto reject=[this](const std::string&why){resume_refusal_=why;report_rejection("resume operation review",why);return false;};
  if(delivery_inflight_||queued_||delivering_||waiting_)return reject("Previous request pending: queued="+std::to_string(queued_)+", delivering="+std::to_string(delivering_)+", waiting="+std::to_string(waiting_)+".");
  if(!snapshot_.value("fresh",false))return reject("Printer status is not fresh.");
  if(!supported)return reject("Recovery ownership unsupported: owner="+rejection_value(owner)+", toolhead="+std::to_string(tool)+", openace_recovery_supported="+std::to_string(operation.value("openace_recovery_supported",false))+".");
  const auto protocol=tool?"toolhead_recovery_protocol":"filament_recovery_protocol";
  if(snapshot_.value(protocol,0)!=1)return reject("Unsupported "+std::string(protocol)+"="+std::to_string(snapshot_.value(protocol,0))+"; expected=1.");
  if(operation.value("state","")!=(running?"running":"unknown"))return reject("Recovery review requires unknown operation state; current="+rejection_value(operation.value("state",""))+".");
  if(operation.value("id","")!=id)return reject("Selected operation identifier changed.");
  if(operation.value("session","")!=session)return reject("Backend operation session changed.");
  if(!token(id,96))return reject("Operation identifier is missing or malformed.");
  if(!token(session,64))return reject("Printer session identifier is missing or malformed.");
  if(head.size()!=2||head[0]!='h'||head[1]<'0'||head[1]>'3')return reject("Physical head must be h0..h3; current="+rejection_value(head)+".");
  if(tool?(action!="take"&&action!="dock"):(action!="load"&&action!="unload"))return reject("Recovery action is unsupported: action="+rejection_value(action)+".");
  if(receipt_.is_object()&&receipt_.value("state","")=="unknown"&&(id_!=id||(tool?(action_!="take"&&action_!="dock"):(action_!="load"&&action_!="unload"))))return reject("Another retained operation has an unknown outcome: action="+rejection_value(action_)+", identifier_matches="+std::to_string(id_==id)+".");
  // A restored operation keeps its ID but belongs to a new backend session.
  // Reopening it permits a new explicit recovery, never an automatic retry.
  if(id_!=id||session_!=snapshot_.value("session","")||owner_!=owner||
     print_helper_session_!=snapshot_.value("print_helper_session","")){
   recover_queued_=recover_sent_=cancel_queued_=cancel_sent_=false;
  }
  id_=id;session_=snapshot_.value("session","");print_helper_session_=snapshot_.value("print_helper_session","");owner_=owner;action_=action;arguments_={{"head",head}};revision_=snapshot_.value("revision","");
  receipt_={{"owner",owner_},{"session",session_},{"action",action_},{"state",running?"pending":"unknown"},{"message",operation_display_text(operation,"message",tool?"Toolhead operation interrupted.":"Filament operation interrupted.")}};
  waiting_=running;readbacks_=0;
  return true;
 }
public:
 bool recover_filament(const std::string&id){
  std::lock_guard<std::mutex> lock(mutex_);
  if((action_!="load"&&action_!="unload")){report_rejection("filament recover","Unsupported retained action="+rejection_value(action_));return false;}
  if(!can_recover(id)){report_rejection("filament recover",control_reason(id,true));return false;}
  if(recover_queued_||recover_sent_){report_rejection("filament recover","Recovery already queued or sent: queued="+std::to_string(recover_queued_)+", sent="+std::to_string(recover_sent_));return false;}
  recover_queued_=true;receipt_["message"]="Verifying the stopped head.";return true;
 }
 bool recover_toolhead(const std::string&id){
  std::lock_guard<std::mutex> lock(mutex_);
  if((action_!="take"&&action_!="dock")){report_rejection("toolhead recover","Unsupported retained action="+rejection_value(action_));return false;}
  if(!can_recover(id)){report_rejection("toolhead recover",control_reason(id,true));return false;}
  if(recover_queued_||recover_sent_){report_rejection("toolhead recover","Recovery already queued or sent: queued="+std::to_string(recover_queued_)+", sent="+std::to_string(recover_sent_));return false;}
  recover_queued_=true;receipt_["message"]="Checking toolhead attachment.";return true;
 }
 void invalidate(){std::lock_guard<std::mutex> lock(mutex_);snapshot_["fresh"]=false;}
 void deliver(wmp_openace::HttpPort&http,bool controls=true) {
  if(controls)deliver_stop(http);
  deliver_recovery(http);
  std::string script;Json print_options;std::function<bool(const Json&)>prepare;
  bool dispatched=false,preparing=false;
  struct DeliveryGuard{StandaloneBackend&backend;bool armed;explicit DeliveryGuard(StandaloneBackend&b):backend(b),armed(false){}~DeliveryGuard(){if(armed){std::lock_guard<std::mutex>lock(backend.mutex_);backend.delivery_inflight_=false;}}} delivery_guard{*this};
  try {
  {std::lock_guard<std::mutex> lock(mutex_);if(!queued_)return;queued_=false;
   // Only the live physical checks apply at dispatch; nothing captured
   // when the request was made can refuse it.
   std::string dispatch_reason=reason(action_);
   const bool direct_filament=(action_=="load"||action_=="unload")&&idle_hand_fed(arguments_);
   if(dispatch_reason.empty())dispatch_reason=validate(action_,arguments_);
   if(!dispatch_reason.empty()){finish("refused",dispatch_reason.c_str());return;}
   session_=snapshot_.value("session","");print_helper_session_=snapshot_.value(action_=="step"?"extruder_service_session":"print_helper_session","");
   nozzle_session_=snapshot_.value("nozzle_session",owner_=="standalone"?session_:"");
   if(action_=="profile_import"){
    const auto action=arguments_.at("action").get<std::string>();
    script="WMP_PROFILE_IMPORT ACTION="+action+" ID="+id_;
    if(action!="scan")script+=(action=="review"?" FILE=":" TOKEN=")+arguments_.at("value").get<std::string>();
    waiting_=true;readbacks_=0;
   }else if(action_=="start_print"){auto current=owner_=="openace"?openace_helper_print_request(snapshot_,arguments_,id_):standalone_print_request(snapshot_,arguments_,id_);print_request_=current;auto payload=print_request_.dump();std::string hex;const char*digits="0123456789abcdef";for(unsigned char c:payload){hex+=digits[c>>4];hex+=digits[c&15];}script="WMP_START_PRINT REQUEST="+hex;print_options=arguments_.at("options");prepare=prepare_print_;waiting_=true;readbacks_=0;}else{
   auto head=action_=="save_identity"?arguments_.at("draft").at("head").get<std::string>():arguments_.at("head").get<std::string>();int index=head[1]-'0';
   waiting_=true;readbacks_=0;
   if(action_=="save_identity") {
    const auto payload=arguments_.at("draft").at("identity").dump();std::string hex;const char*digits="0123456789abcdef";for(unsigned char c:payload){hex+=digits[c>>4];hex+=digits[c&15];}
    script="WMP_SET_FILAMENT HEAD="+std::to_string(index)+" EXPECT="+snapshot_.at("identity_revision").get<std::string>()+" PROFILE="+hex;
    if(arguments_.contains("pause_origin"))script+=" PAUSE="+arguments_["pause_origin"].at("id").get<std::string>();
   }else if(action_=="save_nozzle")script="WMP_SET_NOZZLE HEAD="+std::to_string(index)+" DIAMETER="+std::to_string(arguments_.at("diameter").get<double>())+" MATERIAL="+(arguments_.at("material")=="Hardened steel"?"0":"1")+" EXPECT="+snapshot_.value("nozzle_revision",arguments_.value("expected",""))+" SESSION="+nozzle_session_+" ID="+id_;
   else if(action_=="load"||action_=="unload"){
    script="WMP_FILAMENT_SEQUENCE HEAD="+std::to_string(index)+" ACTION="+action_+" ID="+id_;
    const auto source=arguments_.value("source","");
    if(!source.empty()&&source.size()<=96&&source.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_:-")==std::string::npos)script+=" SOURCE="+source;
    if(direct_filament)script+=" DIRECT=1";
   }
   else if(action_=="confirm_filament")script="WMP_CONFIRM_FILAMENT HEAD="+std::to_string(index)+" STATE="+arguments_.at("state").get<std::string>()+" SESSION="+session_+" EXPECT="+snapshot_.at("identity_revision").get<std::string>();
   else if(action_=="take"||action_=="dock")script="WMP_TOOLHEAD_ACTION HEAD="+std::to_string(index)+" ACTION="+action_+" ID="+id_+" SESSION="+(owner_=="openace"?print_helper_session_:session_)+" ATTACHED="+arguments_.at("attached").get<std::string>();
   else if(action_=="step")script="WMP_EXTRUDER_SERVICE HEAD="+std::to_string(index)+" MM="+std::to_string(arguments_.at("mm").get<int>())+" ID="+id_+" SESSION="+print_helper_session_;
   else script="SET_HEATER_TEMPERATURE HEATER="+(index?"extruder"+std::to_string(index):"extruder")+" TARGET="+std::to_string(arguments_.at("target").get<int>());
   }
   delivering_=true;
   delivery_inflight_=true;delivery_guard.armed=true;
  }
   if(prepare){
    preparing=true;
    if(!prepare(print_options)){std::lock_guard<std::mutex> lock(mutex_);finish("refused","Printer screen context could not be prepared; nothing sent.");delivering_=false;return;}
    std::lock_guard<std::mutex> lock(mutex_);print_prepared_=true;
    preparing=false;
   }
   const auto body=Json{{"script",script}}.dump();
   dispatched=true;
   auto response=Json::parse(http.post("/printer/gcode/script",body));
   std::lock_guard<std::mutex> lock(mutex_);
   delivering_=false;
   if(terminal_readback())return; // Polling may settle this request before HTTP returns.
   if(response.contains("error"))finish(owner_=="standalone"?"unknown":action_=="temperature"?"refused":"unknown","Klipper reported an error; checking the operation result. Earlier commands may have executed.");
   else if(response.value("result",Json())=="ok"){waiting_=true;readbacks_=0;}
   else finish("unknown","Unrecognized command response; request will not be repeated.");
  }catch(...){std::lock_guard<std::mutex> lock(mutex_);delivering_=false;if(terminal_readback())return;const bool uncertain=dispatched||preparing;finish(uncertain?"unknown":"refused",uncertain?"Delivery outcome unknown; request will not be repeated.":"Request preparation failed; nothing sent.");}
 }
private:
 static bool material_operation_active(const std::string&state){
  return state=="running"||state=="pending";
 }
 bool terminal_readback()const{
  const auto state=receipt_.value("state","");return owner_=="standalone"&&!waiting_&&(state=="complete"||state=="refused"||state=="failed");
 }
 bool recover_queued_=false,recover_sent_=false;
 std::string control_reason(const std::string&id,bool recovery)const{
  const bool tool=action_=="take"||action_=="dock";
  const auto operation=snapshot_.value(tool?"toolhead_operation":"filament_operation",Json::object());
  if(recovery&&(queued_||waiting_))return "Previous request pending: queued="+std::to_string(queued_)+", waiting="+std::to_string(waiting_)+".";
  if(!recovery&&!waiting_)return "No procedure is awaiting completion.";
  if(id!=id_)return "Selected operation identifier changed.";
  if(!tool&&action_!="load"&&action_!="unload")return "Unsupported operation action="+rejection_value(action_)+".";
  if(owner_!="standalone"){
   if(owner_!="openace"||tool)return "Operation owner is unsupported: owner="+rejection_value(owner_)+".";
   const auto key=recovery?"openace_recovery_supported":"openace_cancel_supported";
   if(!operation.value(key,false))return std::string(key)+"=false.";
   if(print_helper_session_.empty())return "openACE print helper session is missing.";
   if(snapshot_.value("print_helper_session","")!=print_helper_session_)return "openACE print helper session changed.";
  }
  if(recovery&&(!receipt_.is_object()||receipt_.value("state","")!="unknown"))return "Recovery requires an unknown receipt state; current="+rejection_value(receipt_.is_object()?receipt_.value("state",""):"missing")+".";
  if(!snapshot_.value("fresh",false))return "Printer status is not fresh.";
  if(snapshot_.value("owner","")!=owner_)return "Printer owner changed: reviewed="+rejection_value(owner_)+", current="+rejection_value(snapshot_.value("owner",""))+".";
  if(snapshot_.value("session","")!=session_)return "Printer session changed.";
  const auto protocol=recovery?(tool?"toolhead_recovery_protocol":"filament_recovery_protocol"):(tool?"toolhead_cancel_protocol":"filament_cancel_protocol");
  if(snapshot_.value(protocol,0)!=1)return "Unsupported "+std::string(protocol)+"="+std::to_string(snapshot_.value(protocol,0))+"; expected=1.";
  if(recovery){
   const auto job=snapshot_.value("job",Json::object()).value("state","");
   if(job!="idle"&&job!="complete")return "Recovery requires idle or complete job; current="+rejection_value(job)+".";
   const auto key=tool?"filament_operation":"toolhead_operation";const auto state=snapshot_.value(key,Json::object()).value("state","");
   if(material_operation_active(state))return std::string(key)+" is unresolved: state="+rejection_value(state)+".";
  }
  if(operation.value("id","")!=id_)return "Backend operation identifier changed.";
  if(operation.value("session","")!=(owner_=="openace"?print_helper_session_:session_))return "Backend operation session changed.";
  if(operation.value("head","")!=arguments_.value("head",""))return "Backend operation head changed: selected="+rejection_value(arguments_.value("head",""))+", current="+rejection_value(operation.value("head",""))+".";
  if(recovery&&operation.value("action","")!=action_)return "Backend operation action changed: selected="+rejection_value(action_)+", current="+rejection_value(operation.value("action",""))+".";
  if(operation.value("state","")!=(recovery?"unknown":"running"))return "Backend operation state must be "+std::string(recovery?"unknown":"running")+"; current="+rejection_value(operation.value("state",""))+".";
  if(!recovery&&operation.value("cancel_requested",false))return "Backend cancellation was already requested.";
  return "Operation context changed.";
 }
 bool can_recover(const std::string&id)const{
  const bool tool=action_=="take"||action_=="dock";
  const auto operation=snapshot_.value(tool?"toolhead_operation":"filament_operation",Json::object());
  const auto job=snapshot_.value("job",Json::object()).value("state","");
  const auto other=snapshot_.value(tool?"filament_operation":"toolhead_operation",Json::object()).value("state","");
  const bool supported=owner_=="standalone"||(owner_=="openace"&&operation.value("openace_recovery_supported",false)&&!print_helper_session_.empty()&&snapshot_.value("print_helper_session","")==print_helper_session_);
  return !delivery_inflight_&&!queued_&&!delivering_&&!waiting_&&id==id_&&(tool||action_=="load"||action_=="unload")&&supported&&
   receipt_.is_object()&&receipt_.value("state","")=="unknown"&&fresh_snapshot()&&snapshot_.value("owner","")==owner_&&
   snapshot_.value("session","")==session_&&snapshot_.value(tool?"toolhead_recovery_protocol":"filament_recovery_protocol",0)==1&&
   (job=="idle"||job=="complete")&&!material_operation_active(other)&&operation.value("id","")==id_&&
   operation.value("session","")== (owner_=="openace"?print_helper_session_:session_)&&operation.value("head","")==arguments_.value("head","")&&operation.value("action","")==action_&&operation.value("state","")=="unknown";
 }
 void deliver_recovery(wmp_openace::HttpPort&http){
  std::string script,id,session,helper_session,owner;
  {std::lock_guard<std::mutex> lock(mutex_);if(!recover_queued_)return;recover_queued_=false;
   if(!can_recover(id_)){report_rejection("recovery dispatch",control_reason(id_,true));return;}
   id=id_;script=std::string(action_=="take"||action_=="dock"?"WMP_RECOVER_TOOLHEAD ID=":"WMP_RECOVER_FILAMENT ID=")+id_+" SESSION="+(owner_=="openace"?print_helper_session_:session_)+" HEAD="+std::to_string(arguments_.at("head").get<std::string>()[1]-'0');
   session=session_;helper_session=print_helper_session_;owner=owner_;
   recover_sent_=true;
  }
  bool accepted=false;
  try{const auto reply=Json::parse(http.post("/printer/gcode/script",Json{{"script",script}}.dump()));accepted=!reply.contains("error")&&reply.value("result",Json())=="ok";}catch(...){}
  std::lock_guard<std::mutex> lock(mutex_);
  if(id_!=id||session_!=session||print_helper_session_!=helper_session||owner_!=owner)return;
  recover_sent_=accepted;
  receipt_["message"]=accepted?"Waiting for stopped-head verification.":"Recovery not confirmed. Check the head and retry recovery.";
 }
 bool refresh_queued_=false,refresh_sent_=false;std::string step_helper_session_;
 static bool valid_step_record(const Json&record){
  const auto token=[](const std::string&s){return !s.empty()&&s.size()<=96&&s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==std::string::npos;};
  if(!record.is_object())return false;
  const auto head=record.value("head","");
  return token(record.value("id",""))&&token(record.value("session",""))&&head.size()==2&&head[0]=='h'&&head[1]>='0'&&head[1]<='3'&&
   record.contains("requested_mm")&&record["requested_mm"].is_number()&&record["requested_mm"]!=0&&
   record["requested_mm"].get<double>()>=-50&&record["requested_mm"].get<double>()<=50;
 }
 void bind_step(const Json&record,const char*state,const char*message){
  id_=record.at("id");action_="step";owner_=snapshot_.at("owner");session_=snapshot_.at("session");
  print_helper_session_=record.at("session");step_helper_session_=snapshot_.at("extruder_service_session");
  arguments_={{"head",record.at("head")},{"mm",record.at("requested_mm")}};
  receipt_={{"owner",owner_},{"session",session_},{"action","step"},{"state",state},{"message",message}};
 }

 bool refreshable_step()const{
  const auto record=snapshot_.value("extruder_service",Json::object());
  const auto token=[](const std::string&s){return !s.empty()&&s.size()<=96&&s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==std::string::npos;};
  const bool coordinated=mode_of(snapshot_).openace()&&record.value("coordinated",false);
  const bool standalone=mode_of(snapshot_).standalone()&&!record.value("coordinated",true)&&
   record.value("standalone_refresh_available",false)&&record.value("session","")==snapshot_.value("extruder_service_session","");
  return !delivery_inflight_&&!queued_&&!waiting_&&fresh_snapshot()&&(coordinated||standalone)&&
   record.value("state","")=="unknown"&&
   valid_step_record(record)&&token(snapshot_.value("extruder_service_session",""))&&
   (receipt_.is_null()||receipt_.value("state","")!="unknown"||id_==record.value("id",""));
 }
 void deliver_refresh(wmp_openace::HttpPort&http){
  std::string id,session,head;
  {std::lock_guard<std::mutex>lock(mutex_);if(!refresh_queued_)return;refresh_queued_=false;
   if(!refreshable_step()||snapshot_.value("extruder_service_session","")!=step_helper_session_||
      snapshot_.at("extruder_service").value("id","")!=id_||snapshot_.at("extruder_service").value("session","")!=print_helper_session_)return;
   id=id_;session=print_helper_session_;head=arguments_.at("head").get<std::string>();refresh_sent_=true;
  }
  bool accepted=false;
  // Klipper answers with the current extrusion record; it is ours when its
  // own id, session and head are this request's.
  try{const auto reply=Json::parse(http.post("/printer/wmp/extruder/refresh","{}"));
   const auto result=reply.value("result",Json::object());
   accepted=!reply.contains("error")&&result.value("id","")==id&&result.value("session","")==session&&result.value("head","")==head;
  }catch(...){}
  std::lock_guard<std::mutex>lock(mutex_);if(id_!=id||receipt_.value("state","")!="unknown")return;
  refresh_sent_=false;
  receipt_["message"]=accepted?"Waiting for recorded movement status.":"The movement result was not confirmed. Check the filament.";
 }
 Json live_stop_,openace_stop_now_;bool live_filament_stop_=false;
 void deliver_live_stop(wmp_openace::HttpPort&http){
  Json payload,now;bool filament=false;
  {std::lock_guard<std::mutex>lock(mutex_);payload=std::move(live_stop_);live_stop_=Json();now=std::move(openace_stop_now_);openace_stop_now_=Json();std::swap(filament,live_filament_stop_);}
  if(now.is_object())try{(void)http.post("/printer/openace/abort",now.dump());}catch(...){}
  if(filament)try{(void)http.post("/printer/wmp/filament/cancel","{}");}catch(...){}
  if(payload.is_object())try{(void)http.post("/printer/wmp/extruder/cancel",payload.dump());}catch(...){}
 }
 bool cancel_queued_=false,cancel_sent_=false;
 bool can_cancel(const std::string&id)const{
  if(action_=="step"){
   const auto operation=snapshot_.value("extruder_service",Json::object());
   return waiting_&&id==id_&&fresh_snapshot()&&snapshot_.value("owner","")==owner_&&
    snapshot_.value("session","")==session_&&snapshot_.value("extruder_service_session","")==step_helper_session_&&
    operation.value("id","")==id_&&operation.value("session","")==print_helper_session_&&
    operation.value("head","")==arguments_.value("head","")&&operation.value("state","")=="running"&&
    !operation.value("cancel_requested",false);
  }
  const bool tool=action_=="take"||action_=="dock";
  return waiting_&&id==id_&&(tool||action_=="load"||action_=="unload")&&
   (owner_=="standalone"||owner_=="openace");
 }
 void deliver_cancel(wmp_openace::HttpPort&http){
  Json payload;std::string id;bool step=false,tool=false;
  {std::lock_guard<std::mutex> lock(mutex_);if(!cancel_queued_)return;cancel_queued_=false;
   if(!can_cancel(id_)){report_rejection("filament cancel dispatch",control_reason(id_,false));return;}
   id=id_;step=action_=="step";tool=action_=="take"||action_=="dock";payload={{"id",id_},{"session",owner_=="openace"?print_helper_session_:session_},{"head",arguments_.at("head")}};if(tool)payload["action"]=action_;payload["scope"]="current";
   if(step)payload=Json::object(); // Klipper stops the extrusion running now.
   cancel_sent_=true;
  }
  bool accepted=false;
  try{auto reply=Json::parse(http.post(step?"/printer/wmp/extruder/cancel":tool?"/printer/wmp/toolhead/cancel":"/printer/wmp/filament/cancel",payload.dump()));
   const auto result=reply.value("result",Json::object());
   const auto state=result.value("state","");
   // One cancel is in flight at a time, so this reply answers it.
   accepted=!reply.contains("error")&&(state=="requested"||state=="accepted"||state=="noop");
  }catch(...){}
  std::lock_guard<std::mutex> lock(mutex_);if(id_!=id||!waiting_)return;
  cancel_sent_=accepted;
  receipt_["message"]=accepted?"Cancellation requested; waiting for the procedure to stop.":"Cancellation not confirmed. Check status before trying Stop again.";
 }
 std::chrono::steady_clock::time_point observed_at_{};
 bool fresh_snapshot()const{
  const auto now=std::chrono::steady_clock::now();
  return snapshot_.is_object()&&snapshot_.value("fresh",false)&&now>=observed_at_&&now-observed_at_<=std::chrono::seconds(2);
 }
 static std::string instance_prefix(){std::random_device random;return "wm-"+std::to_string(random())+"-"+std::to_string(random())+"-";}
 std::string prefix_=instance_prefix();std::function<bool(const Json&)>prepare_print_;std::function<void(const std::string&)>settle_print_;
 mutable std::mutex mutex_;Json snapshot_,arguments_,receipt_,print_pairs_,print_ace_revision_,print_request_;std::string nozzle_session_,resume_refusal_,print_helper_session_,id_,session_,owner_,revision_,action_;unsigned serial_=0,readbacks_=0;bool delivery_inflight_=false,queued_=false,waiting_=false,delivering_=false,print_prepared_=false;
 // print_submission.job (wmp_screen_features): the SD job of this submission
 // was observed and has ended, so the start happened. Null otherwise.
 static const char*ended_job(const Json&submission){
  const auto job=submission.value("job","");
  return job=="complete"?"Print started and finished.":job=="cancelled"?"Print started and was cancelled.":
   job=="error"?"Print started and stopped with an error.":job=="ended"?"Print started and has ended.":nullptr;
 }
 void finish(const char*state,const char*message){waiting_=false;receipt_["state"]=state;receipt_["message"]=message;if(action_=="start_print"&&print_prepared_&&settle_print_){settle_print_(state);if(std::string(state)=="complete"||std::string(state)=="refused")print_prepared_=false;}}
 bool idle_hand_fed(const Json&args)const{
  const auto state=snapshot_.value("job",Json::object()).value("state","");
  return mode_of(snapshot_).openace()&&(state=="idle"||state=="complete")&&
   args.value("source","")=="external:"+args.value("head","");
 }
 std::string reason(const std::string&action)const {
  if(snapshot_.is_object()&&snapshot_.contains("printer_state")&&snapshot_.value("printer_state","")!="ready")return "Klipper is not ready: printer_state="+rejection_value(snapshot_.value("printer_state",""))+".";
  if(!snapshot_.is_object()||!snapshot_.value("fresh",false))return "Fresh printer status is required.";
  const auto owner=snapshot_.value("owner","");
  if(filament_service_blocked(snapshot_))return "Wait for the current Load or Unload to finish.";
  if(action=="save_nozzle"&&owner=="openace"){
   if(snapshot_.value("managed_operation_hold",false))return "Resolve the current operation before editing the nozzle.";
   for(const auto*key:{"filament_operation","toolhead_operation","extruder_service","operation"}){
    const auto state=snapshot_.value(key,Json::object()).value("state","");
    if(state=="pending"||state=="waiting"||state=="running")return "Wait for the current operation before editing the nozzle.";
   }
   return "";
  }
  // Heater changes are never blocked; Klipper enforces the heater limits.
  if(action=="temperature")return "";
  if(action=="step") {
   if(!snapshot_.value("capabilities",Json::object()).value("step",false))return "Extruder service is unavailable.";
   const auto result=snapshot_.value("extruder_service",Json::object());
   if(material_operation_active(result.value("state","")))return "Resolve the previous extrusion before continuing.";
   return "";
  }
  if(owner=="openace"&&(action=="unload"||action=="load")) {
   const auto job=snapshot_.value("job",Json::object()).value("state","");
   if(job=="printing")return "Pause or finish the print first.";
   if(snapshot_.value("openace_busy",false))return "Wait for the ACE to finish its current change.";
   return "";
  }
  if(owner=="openace"&&action=="start_print") {
   for(const auto*key:{"filament_operation","toolhead_operation","extruder_service"}){
    const auto operation=snapshot_.value(key,Json::object());const auto state=operation.value("state","");
    const bool active=state=="pending"||state=="running";
    const bool wm_owned=std::string(key)!="filament_operation"||operation.value("physical_owner","")=="wm";
    if(active&&wm_owned)
     return "Resolve the current operation before starting a print.";
   }
   if(!snapshot_.value("heater_manual_ready",false))return "Wait until openACE is idle before starting a print.";
   return prepare_print_?"":"Native print context is not connected yet.";
  }
  if(owner=="openace"&&(action=="take"||action=="dock"))return "";
  if(owner!="standalone")return "This operation requires standalone printer ownership; current owner="+rejection_value(owner)+".";
  if(action=="start_print")return prepare_print_?"":"Native print context is not connected yet.";
  if(action!="temperature"&&action!="step"&&action!="save_identity"&&action!="save_nozzle"&&action!="confirm_filament"&&action!="load"&&action!="unload"&&action!="take"&&action!="dock"&&action!="profile_import")return "Standalone "+action+" support is not connected yet.";
  return "";
 }
 std::string validate(const std::string&action,const Json&args)const {
  if(action=="save_nozzle"){
   const auto job=snapshot_.value("job",Json::object()).value("state","");
   if(job=="printing"||job=="paused")return "Finish or cancel the print before changing nozzle settings.";
   if(mode_of(snapshot_).openace()){const auto job=snapshot_.value("job",Json::object()).value("state","");if(job!="idle"&&job!="complete")return "Nozzle editing requires idle openACE.";}
   if(!snapshot_.value("capabilities",Json::object()).value("save_nozzle",false))return "Nozzle save capability is unavailable.";
   const auto identification=snapshot_.value("identification",Json::object()).value("state","");
   if(identification=="pending"||identification=="running")return "Wait for head identification to finish before saving nozzle settings.";
   const auto head=args.value("head","");const auto expected=args.value("expected","");const auto session=snapshot_.value("nozzle_session",mode_of(snapshot_).standalone()?snapshot_.value("session",""):"");
   if(head.size()!=2||head[0]!='h'||head[1]<'0'||head[1]>'3'||!snapshot_.value("nozzle_settings",Json::object()).contains(head))return "Physical nozzle is unavailable.";
   (void)expected;
   if(session.empty()||session.size()>64||session.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)return "The printer is not ready. Try again in a moment.";
   if(!args.contains("diameter")||!args["diameter"].is_number())return "Invalid nozzle diameter.";
   double diameter=args["diameter"].get<double>();if(diameter!=0.2&&diameter!=0.4&&diameter!=0.6&&diameter!=0.8)return "Unsupported nozzle diameter.";
   const auto material=args.value("material","");if(material!="Hardened steel"&&material!="Stainless steel")return "Unsupported nozzle material.";
   return "";
  }
  if(action=="profile_import"){
   const auto job=snapshot_.value("job",Json::object()).value("state","");
   if(!snapshot_.value("capabilities",Json::object()).value("profile_import",false))return "Profile import capability is unavailable.";
   if(args.value("action","")=="save"&&job!="idle"&&job!="complete")return "Import save requires an idle standalone printer; job.state="+rejection_value(job)+".";
   if(snapshot_.value("profile_import",Json::object()).value("state","")=="busy")return "Import is busy: profile_import.state=busy.";
   const auto stage=args.value("action","");if(stage!="scan"&&stage!="review"&&stage!="save")return "Invalid import action.";
   if(stage!="scan"){const auto value=args.value("value","");if(value.size()!=(stage=="review"?64u:48u)||value.find_first_not_of("0123456789abcdef")!=std::string::npos)return "Invalid import selection.";}
   if(stage=="save"&&snapshot_.value("profile_import",Json::object()).value("token","")!=args.value("value",""))return "Import review changed.";
   return "";
  }
  if(action=="take"||action=="dock"){
   if(!snapshot_.value("capabilities",Json::object()).value("toolhead_action",false))return "Toolhead control is unavailable.";
   const auto helper=snapshot_.value(mode_of(snapshot_).openace()?"print_helper_session":"session","");
   if(helper.empty()||helper.size()>96||helper.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)return "Mount and Dock are not available right now. Try again in a moment.";
   const auto job=snapshot_.value("job",Json::object()).value("state","");
   if(job!="idle"&&job!="complete"&&!(mode_of(snapshot_).openace()&&job=="paused"&&snapshot_.value("toolhead_paused_available",false))&&!paused_toolhead_action_available(snapshot_,args.value("head",""),action)){
    const auto fault=snapshot_.value("toolchange_pause",Json::object());
    if(job=="paused"&&fault.is_object()&&fault.contains("manual_toolhead_reason")&&fault["manual_toolhead_reason"].is_string()&&!fault["manual_toolhead_reason"].get<std::string>().empty())return fault["manual_toolhead_reason"].get<std::string>();
    if(job=="paused"){
     const auto permission=snapshot_.value("paused_toolhead_actions",Json::object());
     const auto reason=permission.value("reason","");
     if(!reason.empty())return reason;
     return "Mount and Dock are not available for "+filament_head_label_text(args.value("head",""))+" during this pause.";
    }
    return "Pause or finish the print first.";
   }
   const auto op=snapshot_.value("toolhead_operation",Json::object()).value("state","");
   if(op=="running"||op=="pending")return "Wait for the current head change to finish.";
   const auto filament=snapshot_.value("filament_operation",Json::object()).value("state","");
   if(filament=="running"||filament=="pending")return "Wait for the current Load or Unload to finish.";
   const auto head=args.value("head","");if(head.size()!=2||head[0]!='h'||head[1]<'0'||head[1]>'3')return "Invalid physical head.";
   const auto attachment=snapshot_.value("attachment",Json::object());const auto state=attachment.value("state","");
   if(state!="attached"&&state!="empty")return "Could not tell which head is mounted. Check the toolhead and docks.";
   const auto attached=state=="empty"?"none":attachment.value("head","");
   if(args.value("attached","")!=attached)return "The mounted head changed. Press Mount or Dock again.";
   if(action=="dock"&&attached!=head)return filament_head_label_text(head)+" is not mounted.";
   return "";
  }
  if(action=="start_print"){
   try{auto payload=(mode_of(snapshot_).openace()?openace_helper_print_request(snapshot_,args,"wm-4294967295-4294967295-4294967295"):standalone_print_request(snapshot_,args,"wm-4294967295-4294967295-4294967295")).dump();if(payload.size()*2+64>2048)return "Print request exceeds the local transport limit.";}catch(const std::exception&e){return e.what();}return "";
  }
  if(action=="load"||action=="unload"){
   if(!snapshot_.value("capabilities",Json::object()).value(action,false))return "Load and unload are not available on this printer.";
   auto head=args.value("head","");
   if(head.size()!=2||head[0]!='h'||head[1]<'0'||head[1]>'3')return "Choose a head.";
   for(const auto*key:{"filament_operation","toolhead_operation","extruder_service"})
    if(material_operation_active(snapshot_.value(key,Json::object()).value("state","")))return "Wait for the current operation to finish.";
   return "";
  }
  if(action=="confirm_filament"){
   if(!snapshot_.value("capabilities",Json::object()).value("confirm_filament",false))return "Filament checks are not available on this printer.";
   auto job=snapshot_.at("job").value("state","");if(job!="idle"&&job!="complete"&&!paused_filament_for(snapshot_,args.value("head","")))return "Filament checks require idle or the selected paused head; current job="+rejection_value(job)+".";
   auto state=args.value("state","");auto head=args.value("head","");auto session=snapshot_.value("session","");auto revision=snapshot_.value("identity_revision","");
   if((state!="loaded"&&state!="empty")||head.size()!=2||head[0]!='h'||head[1]<'0'||head[1]>'3'||session.empty()||session.size()>64||session.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos||revision.size()!=64||revision.find_first_not_of("0123456789abcdef")!=std::string::npos)return "Invalid filament check.";
   for(const auto&h:snapshot_.at("heads"))if(h.at("id")==head)return "";
   return "Physical head is unavailable.";
  }
  if(action=="save_identity") {
   if(!snapshot_.value("capabilities",Json::object()).value("save_identity",false))return "Filament persistence is unavailable.";

   auto revision=snapshot_.value("identity_revision","");if(revision.size()!=64||revision.find_first_not_of("0123456789abcdef")!=std::string::npos)return "Filament settings are not ready. Try again in a moment.";
   if(!args.contains("draft")||!args["draft"].is_object())return "Missing filament settings.";
   const auto&draft=args["draft"];const auto identity=draft.value("identity",Json::object());
   bool cosmetic=false;
   for(const auto&source:snapshot_.value("sources",Json::array()))if(source.value("id","")==draft.value("id","")&&external_source(source)&&source.value("head","")==draft.value("head",""))
    cosmetic=filament_cosmetic_edit(source.value("identity",Json()),identity);
   const auto identification=snapshot_.value("identification",Json::object()).value("state","");
   if(identification=="pending"||identification=="running")return "Wait for head identification to finish before saving filament settings.";
   if(!cosmetic){const auto edit=mode_of(snapshot_).filament_edit(draft.value("head",""));if(!edit)return edit.reason;}
   const bool recipe_write=filament_recipe_write_allowed(snapshot_,draft.value("head",""));
   if(!cosmetic&&!recipe_write&&paused_filament_for(snapshot_,draft.value("head",""))&&args.value("pause_origin",Json())!=snapshot_["paused_filament"]["origin"])return "Paused edit context changed.";
   if(!cosmetic&&!recipe_write&&args.contains("pause_origin")&&!paused_filament_for(snapshot_,draft.value("head","")))return "Paused edit expired.";

   if(identity.size()<3||identity.size()>9)return "Filament identity field count must be 3..9; current="+std::to_string(identity.size())+".";
   for(auto it=identity.begin();it!=identity.end();++it)if(it.key()!="brand"&&it.key()!="material"&&it.key()!="color"&&it.key()!="appearance"&&it.key()!="additional_colors"){
    if((it.key()!="nozzle_temp"&&it.key()!="nozzle_temp_min"&&it.key()!="nozzle_temp_max"&&it.key()!="bed_temp")||!it.value().is_number())return "Invalid filament temperature.";
   }
   for(const auto&field:{"brand","material","color"})if(!identity.contains(field)||!identity[field].is_string())return "Filament identity requires text field "+std::string(field)+".";
   for(const auto&field:{"brand","material"}){auto value=identity[field].get<std::string>();if(value.empty()||value.size()>64)return "Filament "+std::string(field)+" length must be 1..64; current="+std::to_string(value.size())+".";for(unsigned char c:value)if(c<32)return "Filament "+std::string(field)+" contains a control character.";}
   if(identity.contains("appearance")){const auto a=identity["appearance"];if(!a.is_string()||(a!="standard"&&a!="translucent"&&a!="gradient"&&a!="co-extrusion"))return "Invalid filament appearance.";}
   auto color=identity["color"].get<std::string>();if(color.size()!=7||color[0]!='#'||color.substr(1).find_first_not_of("0123456789abcdefABCDEF")!=std::string::npos)return "Invalid filament color.";
   {const auto why=filament_colours_reason(identity);if(!why.empty())return why;}
   for(const auto&source:snapshot_.value("sources",Json::array()))if(source.value("id","")==draft.value("id","")&&external_source(source)&&source.value("head","")==draft.value("head",""))return "";
   return "Unknown external filament source.";
  }
  const std::string field=action=="step"?"mm":"target";
  if(!args.is_object()||!args.contains("head")||!args["head"].is_string()||!args.contains(field)||!args[field].is_number_integer())return "Invalid heater request.";
  auto head=args["head"].get<std::string>();if(head.size()!=2||head[0]!='h'||head[1]<'0'||head[1]>'3')return "Invalid physical head.";
  if(action=="step") {
   if(!snapshot_.value("capabilities",Json::object()).value("step",false))return "Extrude and Retract are not available on this printer.";
   auto job=snapshot_.value("job",Json::object()).value("state","");if(job!="idle"&&job!="complete"&&job!="paused")return "Pause the print first.";
   int mm=args["mm"].get<int>();if(mm==0||mm< -50||mm>50)return "Choose a distance up to 50 mm.";
   if(mm<0&&!step_reverse_available(snapshot_,head))return snapshot_.value("step_reverse_reason",std::string()).empty()?"Retraction is unavailable for this head.":snapshot_.at("step_reverse_reason").get<std::string>();
   const auto attachment=snapshot_.value("attachment",Json::object());
   if(attachment.value("state","")!="attached"||attachment.value("head","")!=head)return "Mount "+filament_head_label_text(head)+" first.";
   for(const auto&h:snapshot_.value("heads",Json::array()))if(h.value("id","")==head){if(job=="paused"&&!h.value("active",false))return "Active extruder differs from the mounted head during a paused print.";if(!h.value("can_extrude",false))return "Heat "+head_label(head)+" first.";return "";}
   return "Selected head is unavailable.";
  }
  auto limits=snapshot_.value("heater_limits",Json::object());if(!limits.contains(head))return "This head's heater limits are unavailable.";
  int target=args["target"].get<int>();const auto&limit=limits[head];
  if(target!=0&&(target<limit.at("min").get<double>()||target>limit.at("max").get<double>())){const int low=int(limit.at("min").get<double>()),high=int(limit.at("max").get<double>());return low<=0?"Choose 0-"+std::to_string(high)+" °C.":"Choose 0 or "+std::to_string(low)+"-"+std::to_string(high)+" °C.";}
  return "";
 }
};
class NativeBackend : public Backend {
public:
 NativeBackend(OpenAceBackend&ace,StandaloneBackend&wm):ace_(ace),wm_(wm){}
 void owner(std::string value){owner_=std::move(value);}
 std::string unavailable(const std::string&a)const override {return owner_=="standalone"||(owner_=="openace"&&(a=="temperature"||a=="step"||a=="start_print"||a=="unload"||a=="load"||a=="take"||a=="dock"))?wm_.unavailable(a):ace_.unavailable(a);}
 Receipt submit(const Request&r)override {return r.owner=="standalone"||(r.owner=="openace"&&(r.action=="temperature"||r.action=="step"||r.action=="start_print"||r.action=="unload"||r.action=="load"||r.action=="take"||r.action=="dock"))?wm_.submit(r):ace_.submit(r);}
private:OpenAceBackend&ace_;StandaloneBackend&wm_;std::string owner_;
};
}
