// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"
#include "ui/temp_field.hpp"
namespace wmp_ui { namespace native {
inline Json filament_temperature_detail(const Json&data,const std::string&physical_head){
 Json detail=Json::object();
 for(const auto&head:data.value("heads",Json::array()))if(head.value("id","")==physical_head){
  const int actual=head.value("actual",0),target=head.value("target",0);
  if(target>0||actual>=50)detail["value"]=TempField::value(actual,target,TempField::Unit::degrees_c);
  if(actual>=50)detail["note"]="The nozzle is hot.";
 }
 return detail;
}
inline std::string filament_head_label(const std::string&head){
 return head_label(head,"this head");
}
// What Unload acts on for a head: its recorded source, else the corrective
// source, else (filament the head sensor sees, HEAD-LOADED) the head's feed.
// A head that is ACE-fed or mapped to an ACE slot unloads through openACE
// (OPENACE_UNLOAD: a plain extruder retract would leave filament in the tube
// and hub); only a hand-fed head uses the WM+ unload of external:hN.
inline std::string filament_unload_source(const Json&data,const std::string&physical_head){
 Json loaded;
 for(const auto&h:data.value("heads",Json::array()))if(h.value("id","")==physical_head)loaded=h.value("loaded",Json::object());
 std::string id=loaded.is_object()?loaded.value("source",""):std::string();
 if(id.empty()&&loaded.is_object())id=loaded.value("unload_review_source","");
 if(!id.empty()&&id.compare(0,9,"external:")!=0)return id;
 bool fed=false;
 for(const auto&h:data.value("heads",Json::array()))if(h.value("id","")==physical_head)fed=h.value("feed","")=="unit";
 for(const auto&s:data.value("sources",Json::array()))
  if(ace_source(s)&&s.value("head","")==physical_head&&(fed||mode_of(data).openace()))return s.value("id","");
 return id.empty()?"external:"+physical_head:id;
}
// The head and source a Load/Unload dialog acts on. Whether the action can run
// is read from live status on every press; the printer builds the procedure
// itself, so nothing captured when the dialog opened can block it.
class FilamentProcedureReview {
 Json source_,plan_,sources_=Json::array();
 std::string head_,action_,reason_;bool attempted_=false;
 static Json head(const Json&data,const std::string&id){
  for(const auto&h:data.value("heads",Json::array()))if(h.value("id","")==id)return h;
  return Json();
 }
 Json find_plan(const Json&data)const{
  if(!source_.is_object())return Json();
  for(const auto&p:data.value("procedures",Json::array()))
   if(p.value("head","")==head_&&p.value("action","")==action_&&p.value("source","")==source_.value("id",""))return p;
  return Json();
 }
 bool head_source(const Json&s)const{
  if(s.value("head","")!=head_)return false;
  if(action_=="unload")return true;
  return s.value("available",false);
 }
public:
 bool open(const Json&data,const std::string&physical_head,const std::string&action){
  source_=Json();plan_=Json();sources_=Json::array();attempted_=false;reason_.clear();head_=physical_head;action_=action;
  if(action!="load"&&action!="unload"){reason_="Choose Load or Unload.";return false;}
  if(!head(data,head_).is_object()){reason_="This head is not available.";return false;}
  // Unload acts on whatever is in the head: the recorded source, the
  // corrective source, or the head's hand-fed source.
  if(action=="unload"){
   const auto id=filament_unload_source(data,head_);
   for(const auto&s:data.value("sources",Json::array()))if(s.value("id","")==id&&s.value("head","")==head_)sources_.push_back(s);
   if(sources_.empty())sources_.push_back({{"id",id},{"head",head_},{"kind",id.compare(0,9,"external:")==0?"external":"ace"}});
  }else for(const auto&s:data.value("sources",Json::array()))if(head_source(s))sources_.push_back(s);
  if(sources_.size()==1)return select(data,sources_[0].value("id",""));
  reason_=sources_.empty()?"No filament is available for "+filament_head_label(head_)+".":"Choose the filament to load.";
  return true;
 }
 bool select(const Json&data,const std::string&id){
  for(const auto&s:sources_)if(s.value("id","")==id){
   source_=s;
   for(const auto&live:data.value("sources",Json::array()))if(live.value("id","")==id)source_=live;
   plan_=find_plan(data);reason_.clear();return true;
  }
  return false;
 }
 // Follow live data: the selected source's identity and the printer's
 // published plan, which is shown for its temperature only.
 bool refresh(const Json&data){
  if(attempted_||!source_.is_object())return false;
  for(const auto&live:data.value("sources",Json::array()))if(live.value("id","")==source_.value("id",""))source_=live;
  const auto plan=find_plan(data);
  if(plan==plan_)return false;
  plan_=plan;return true;
 }
 std::string block_reason(const Json&data)const{
  if(!source_.is_object())return reason_.empty()?"Choose the filament to load.":reason_;
  // Only live status refuses here. Published plan errors are fetched lazily
  // and can be seconds old, so the printer gives its own reason on the press.
  return mode_of(data).filament_action(head_,action_,source_).reason;
 }
 bool ready(const Json&data)const{return !attempted_&&block_reason(data).empty();}
 Receipt confirm(const Json&data,Backend&backend){
  if(attempted_)return {"","pending","Already started."};
  const auto why=block_reason(data);
  if(!why.empty()){report_rejection("filament procedure",why);return {"","refused",why};}
  attempted_=true; // One press starts one request; the result view takes over.
  Json arguments={{"head",head_},{"source",source_.value("id","")},{"job",data.value("job",Json::object())}};
  return backend.submit({action_,data.value("revision",""),data.value("owner",""),arguments});
 }
 const Json&sources()const{return sources_;}const Json&source()const{return source_;}const Json&plan()const{return plan_;}
 const std::string&reason()const{return reason_;}const std::string&action()const{return action_;}const std::string&physical_head()const{return head_;}
};
}}
