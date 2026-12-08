// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"
#include "ui/temp_field.hpp"
#include <cmath>
namespace wmp_ui { namespace native {
inline std::string filament_heating_temperature(const Json&data,const Json&operation){
 const auto head_id=operation.value("head",std::string());
 for(const auto&head:data.value("heads",Json::array())){
  if(head_id.empty()?!head.value("active",false):head.value("id","")!=head_id)continue;
  const auto actual=head.value("actual",Json()),target=head.value("target",Json());
  if(!actual.is_number()||!target.is_number())return {};
  const double measured=actual.get<double>(),requested=target.get<double>();
  if(!std::isfinite(measured)||!std::isfinite(requested)||measured<0||measured>1000||requested<=0||requested>1000)return {};
  return " "+TempField::value(int(measured),int(requested));
 }
 return {};
}

// Presentation only: keep the backend's action order and cancellation points.
// Combine adjacent actions, never move a later action before an earlier one.
inline Json filament_progress_view(const Json& rows, int active, bool tool, bool unloading=false) {
 Json view={{"steps",Json::array()}};
 const bool manual_removal=!tool&&unloading&&std::any_of(rows.begin(),rows.end(),[](const Json&row){
  return row.value("phase","")=="removing";
 });
 std::string previous;
 for(unsigned i=0;i<rows.size();++i){
  const auto phase=rows[i].value("phase","");
  std::string group=phase,label=rows[i].value("label","");
  const auto heading=label=="Home X/Y"?"Homing X/Y":label;
  if(!tool){
   if(phase=="homing"||phase=="docking"||phase=="mounting"||phase=="preparing") {group="prepare";label="Prepare head";}
   else if(phase=="feeding"||phase=="purging"||phase=="wiping") {group="filament";label=unloading?"Unload filament":"Load filament";}
   else if(phase=="heating") {label="Heat nozzle";}
   else if(phase=="finishing"){
    if(manual_removal){group="removing";label="Remove filament";}
    else label="Finish";
   }
   else if(phase.compare(0,7,"return_")==0||phase=="returning") {group="return";label="Return previous head";}
  }
  auto& steps=view["steps"];
  const std::string state=int(i)==active?"running":int(i)<active?"complete":"pending";
  if(steps.empty()||group!=previous) steps.push_back({{"label",label},{"state",state}});
  else {auto& last=steps.back();const auto prior=last.value("state","");
   last["state"]=prior=="running"||state=="running"?"running":prior=="complete"&&state=="complete"?"complete":"pending";
  }
  if(int(i)==active)view["heading"]=heading;
  previous=group;
 }
 return view;
}

inline std::string openace_motion_detail(const Json&operation){
 if(!operation.value("result",Json()).is_null())return {};
 const auto detail=operation.find("detail");
 if(detail==operation.end()||!detail->is_string())return {};
 const auto key=detail->get<std::string>();
 if(key=="repush")return "Retrying filament feed";
 if(key=="pull_back")return "Pulling filament back";
 if(key=="reposition")return "Moving to feed position";
 if(key=="return")return "Returning to purge position";
 return {};
}

// step_messages: openACE reports the step_message feature (projected as
// openace_step_message). Without it a running message is the instruction.
inline Json openace_operation_progress_view(const Json&operation,bool step_messages) {
 static const std::map<std::string,std::string> captions={
  {"position","Prepare head"},{"heat","Heat nozzle"},{"unload","Retract filament"},
  {"feed","Feed filament"},{"capture","Capture filament"},{"purge","Purge nozzle"}};
 // openACE with step messages pushes the filament to the nozzle before it
 // purges, both in its purge phase.
 static const std::map<std::string,std::string> states={
  {"pending","pending"},{"active","running"},{"done","complete"},{"failed","failed"}};
 auto instruction=operation.value("message",std::string());
 const bool running=operation.value("result",Json()).is_null();
 // step_message: a running message is openACE's current step in labels.
 // It is the step line, with no wording of the screen's own beside it.
 const bool step=step_messages&&running&&!instruction.empty();
 const int attempt=operation.value("attempt",0), of=operation.value("of",0);
 if(instruction.empty()&&running&&attempt>1&&of>=attempt)
  instruction="Feed attempt "+std::to_string(attempt)+" of "+std::to_string(of);
 Json view={{"instruction",step?std::string():instruction},{"steps",Json::array()}};
 if(step)view["step_message"]=true;
 const auto detail=step?operation.value("message",std::string()):openace_motion_detail(operation);
 if(!detail.empty())view["heading"]=detail;
 for(const auto&phase:operation.value("phases",Json::array())){
  const auto key=phase.value("key","");
  if(detail.empty()&&phase.value("state","")=="active"&&operation.value("result",Json()).is_null()&&
     (key=="reposition"||key=="return")){
   view["heading"]=key=="reposition"?"Moving to feed position":"Returning to purge position";
  }
  const auto label=captions.find(key),state=states.find(phase.value("state",""));
  if(label!=captions.end()&&state!=states.end())
   view["steps"].push_back({{"key",label->first},{"label",step_messages&&key=="purge"?std::string("Push and purge"):label->second},{"state",state->second}});
 }
 return view;
}

inline Json openace_filament_progress_view(const Json&data,const std::string&request,
 const std::string&head,bool unloading) {
 if(request.empty()||!data.value("fresh",false))return Json();
 const auto publication=data.find("openace_progress");
 if(publication==data.end()||publication->at("session")!=data.value("session",Json()))return Json();
 const auto&operation=publication->at("operation");
 if(!operation.is_object()||operation.value("id","")!=request||operation.value("head","")!=head||
    operation.value("kind","")!=(unloading?"unload":"select"))return Json();
 return openace_operation_progress_view(operation,data.value("openace_step_message",false));
}
}}
