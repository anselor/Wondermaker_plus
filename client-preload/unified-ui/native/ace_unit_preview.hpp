// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"
namespace wmp_ui { namespace native {
// Local unit draft. Save binds this context again before dispatch; the draft
// never mutates the observed source map. Rename and routing save separately.
class AceUnitPreview {
public:
 bool begin(const Json&data,const std::string&id){
  clear();if(!current(data))return false;
  for(const auto&unit:data.value("units",Json::array()))if(unit.value("id","")==id){
   unit_=unit;session_=data.value("session","");name_=unit.value("name",id);assignments_=unit.value("assignments",Json::object());
   return true;
  }
  return false;
 }
 void clear(){unit_=Json();session_.clear();name_.clear();assignments_=Json::object();slot_.clear();}
 bool active()const{return unit_.is_object();}
 bool valid(const Json&data)const{return invalid_reason(data).empty();}
 std::string invalid_reason(const Json&data)const{
  if(!active())return "Unit editor has no draft.";
  if(!data.value("fresh",false))return "Unit editor requires fresh status.";
  if(!mode_of(data).openace())return "Unit editor requires openACE ownership; current="+rejection_value(data.value("owner",""))+".";
  if(data.value("session","")!=session_)return "The printer restarted while these settings were open.";
  for(const auto&unit:data.value("units",Json::array())){
   if(unit.value("id","")!=unit_.value("id",""))continue;
   if(unit.value("name","")==unit_.value("name","")&&
      unit.value("assignments",Json::object())==unit_.value("assignments",Json::object())&&
      unit.value("accepted_identity",Json())==unit_.value("accepted_identity",Json()))return {};
   if(unit.value("accepted_identity",Json())!=unit_.value("accepted_identity",Json()))
    return "The registered ACE unit changed.";
   return "Unit settings changed. Refresh to discard this draft and review the current settings.";
  }
  return "This unit is no longer registered.";
 }
 bool can_refresh(const Json&data)const{
  if(!active()||!current(data)||data.value("session","")!=session_||valid(data))return false;
  for(const auto&unit:data.value("units",Json::array()))
   if(unit.value("id","")==unit_.value("id",""))
    return unit.value("accepted_identity",Json())==unit_.value("accepted_identity",Json());
  return false;
 }
 const Json&unit()const{return unit_;}const Json&assignments()const{return assignments_;}
 Json draft()const{if(!active())return Json();auto out=unit_;out["name"]=name_;out["assignments"]=assignments_;return out;}
 bool rename(const Json&data,const std::string&name){
  if(!valid(data)||assignments_!=unit_.value("assignments",Json::object())||!idle(data)||name.size()>64||(!name.empty()&&name.find_first_not_of(' ')==std::string::npos))return false;
  for(unsigned char c:name)if(c<32||c==127)return false;
  name_=name;return true;
 }
 const std::string&slot()const{return slot_;}
 void cancel_slot(){slot_.clear();}
 void select_slot(const std::string&id){if(assignments_.contains(id))slot_=id;}
 bool assign(const Json&data,const std::string&head){
  if(!valid(data)||name_!=unit_.value("name",unit_.value("id",""))||slot_.empty()||!head_exists(data,head))return false;
  assignments_[slot_]=head;slot_.clear();return true;
 }
 bool all_to(const Json&data,const std::string&head){
  if(!valid(data)||name_!=unit_.value("name",unit_.value("id",""))||head.empty()||!head_exists(data,head))return false;
  for(auto it=assignments_.begin();it!=assignments_.end();++it)it.value()=head;
  return true;
 }
 bool distribute(const Json&data){
  if(!valid(data)||name_!=unit_.value("name",unit_.value("id","")))return false;
  for(unsigned i=0;i<4;++i)if(!head_exists(data,"h"+std::to_string(i)))return false;
  Json proposed=assignments_;std::set<int>slots;
  for(const auto&s:data.value("sources",Json::array()))if(s.value("unit","")==unit_.value("id","")&&ace_source(s)){
   const int index=s.value("slot",-1);const auto id=s.value("id","");
   if(index<0||index>=4||!assignments_.contains(id)||!slots.insert(index).second)return false;
   proposed[id]="h"+std::to_string(index);
  }
  if(slots.size()!=4)return false;
  assignments_=std::move(proposed);return true;
 }
 static bool idle(const Json&data){const auto state=data.value("job",Json::object()).value("state","");return state=="idle"||state=="complete";}
private:
 Json unit_,assignments_=Json::object();std::string session_,name_,slot_;
 static bool current(const Json&data){return mode_of(data).live_openace();}
 static bool head_exists(const Json&data,const std::string&id){if(id.empty())return true;for(const auto&h:data.value("heads",Json::array()))if(h.value("id","")==id)return true;return false;}
};
}}
