// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "running_now.hpp"
#include "openace_activity.hpp"
#include <functional>
#include <string>
#include <vector>
namespace wmp_ui { namespace native {
// What the screen itself knows about operations it shows (not in status).
struct RunningNowFacts {
 // Calibration: "running" while its worker is out, "result" while the
 // vendor page holds a finished result, empty otherwise.
 std::string calibration;
 bool calibration_shown=false;     // the calibration page is on screen
 // Guided nozzle scrub of the calibration run: "running", "attention"
 // (waiting on the person) or "failed" (NozzleScrubCoordinator::running_now),
 // empty otherwise. While it reports,
 // its entry stands for the calibration run.
 std::string scrub;
 bool scrub_shown=false;           // the scrub is on screen
 std::string openace_shown;        // openACE operation whose result is on screen
 std::string procedure_shown;      // filament/toolhead receipt whose result is on screen
 // Procedure views report their own entries (report_procedure) in the same pass.
 std::vector<std::function<void(RunningNow&)>> views;
 Json discarded=Json::array();     // pending sections the person discarded
};
// Icons the status bar draws.
namespace running_icon {
constexpr const char*filament="filament";
constexpr const char*calibration="calibration";
constexpr const char*head="head";
}
inline std::string running_head_label(const std::string&head){
 return head_label(head);
}
// A pending calibration set, as one comparable string.
inline std::string calibration_pending_signature(const Json&sections){return sections.is_array()&&!sections.empty()?sections.dump():std::string();}
// Pending sections the person has not discarded yet.
inline bool calibration_pending_new(const Json&sections,const Json&discarded){
 if(!sections.is_array())return false;
 for(const auto&s:sections)if(!discarded.is_array()||std::find(discarded.begin(),discarded.end(),s)==discarded.end())return true;
 return false;
}
// The key that names a filament or toolhead record, or empty.
inline std::string running_record_key(const char*kind,const Json&record){
 const auto id=record.is_object()?record.value("id",""):std::string();
 return id.empty()?std::string():std::string(kind)+":"+id;
}

// One publication pass. Stale status reports nothing new and keeps every
// entry as it is, so a running operation is not taken for finished.
inline void report_running_now(RunningNow&r,const Json&data,const RunningNowFacts&f){
 if(!data.is_object()||!data.value("fresh",false))return;
 r.begin();
 // WM+ filament procedures: the coordinated service (which may drive an
 // openACE Load on its head) and direct Load/Unload.
 const auto service=data.value("filament_service",Json::object());
 std::string service_head;
 // A service without a valid head has no tool page to open: no entry.
 if(service.is_object()&&!service.value("id","").empty()&&!running_head_label(service.value("head","")).empty()){
  const auto action=service.value("action","");const auto head=running_head_label(service.value("head",""));
  const auto label=std::string(action=="unload"?"Unload":"Load")+" - "+head;
  const auto state=service.value("state","");const auto key=running_record_key("service",service);
  if(state=="pending"||state=="running"||state=="waiting"){r.running(key,label,running_icon::filament);service_head=service.value("head","");}
  else if(state=="interrupted"){r.failed(key,label,running_icon::filament,f.procedure_shown==service.value("id",""));service_head=service.value("head","");}
 }
 // openACE Load, swap or Unload, whoever started it.
 const auto activity=openace_activity(data);
 std::string ace_id=activity.is_object()?activity.value("id",""):std::string();
 if(activity.is_object()&&activity.value("head","")!=service_head){
  auto title=openace_activity_title(data,activity);
  if(title.size()>=3&&title.compare(title.size()-3,3,"…")==0)title.erase(title.size()-3);
  const auto key="openace:"+ace_id;
  if(activity.at("result").is_null())r.running(key,title,running_icon::filament);
  else if(activity.value("result","")!="complete")r.failed(key,title,running_icon::filament,f.openace_shown==ace_id);
 }
 for(const auto*kind:{"filament_operation","toolhead_operation"}){
  const auto record=data.value(kind,Json::object());
  if(!record.is_object()||record.value("id","").empty()||record.value("id","")==ace_id)continue;
  const auto action=record.value("action","");const auto head=running_head_label(record.value("head",""));
  const bool tool=std::string(kind)=="toolhead_operation";
  if(head.empty()||(tool?(action!="take"&&action!="dock"):(action!="load"&&action!="unload")))continue;
  const auto label=(action=="take"?"Mount ":action=="dock"?"Dock ":action=="load"?"Load - ":"Unload - ")+head;
  const auto state=record.value("state","");const auto key=running_record_key(tool?"toolhead":"filament",record);
  const auto icon=tool?running_icon::head:running_icon::filament;
  if(state=="running"||state=="pending")r.running(key,label,icon);
  else if(state=="failed"||state=="unknown")r.failed(key,label,icon,f.procedure_shown==record.value("id",""));
 }
 // The guided nozzle scrub of a calibration run.
 if(f.scrub=="running")r.running("nozzle-scrub","Nozzle scrub",running_icon::calibration);
 else if(f.scrub=="attention")r.attention("nozzle-scrub","Nozzle scrub",running_icon::calibration);
 else if(f.scrub=="failed")r.failed("nozzle-scrub","Nozzle scrub",running_icon::calibration,f.scrub_shown);
 // A vendor calibration run (bed mesh, vibration, PID, offsets).
 if(!f.scrub.empty()){if(!f.calibration.empty())r.covered("calibration");}
 else if(f.calibration=="running")r.running("calibration","Calibration",running_icon::calibration);
 else if(f.calibration=="result"){
  const auto attempt=data.value("calibration_attempt",Json::object());
  const bool failed=!data.value("calibration_failed","").empty()||(attempt.is_object()&&attempt.value("state","")=="failed");
  if(failed)r.failed("calibration","Calibration",running_icon::calibration,f.calibration_shown);
 }
 // Calibration results waiting for SAVE_CONFIG, on an idle printer only.
 const auto job=data.value("job",Json::object()).value("state","");
 const auto pending=calibration_pending_signature(data.value("calibration_pending",Json::array()));
 if(!pending.empty()&&f.calibration.empty()&&job!="printing"&&job!="paused"&&calibration_pending_new(data.value("calibration_pending",Json::array()),f.discarded))
  r.save("save-calibration","Save calibration",running_icon::calibration);
 for(const auto&view:f.views)if(view)view(r);
 r.end();
}
}}
