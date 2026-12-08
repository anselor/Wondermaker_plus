// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "wmp_openace_labels.hpp"
#include "ace_unit_preview.hpp"
namespace wmp_ui { namespace native {
// Confirmation binds the observed device context; submission is one-shot. The
// delivery worker still validates the typed command before sending it.
class AceAdoption {
 Json candidate_,context_,operation_,atomic_candidate_,settings_;
public:
 void clear(){candidate_=context_=operation_=atomic_candidate_=settings_=Json();}
 bool active()const{return candidate_.is_object();}
 const Json&candidate()const{return candidate_;}const Json&operation()const{return operation_;}
 const Json&context()const{return context_;}
 bool begin(const Json&data,const std::string&id){
  if(pending()||!data.value("fresh",false)||!mode_of(data).openace())return false;
  for(const auto&c:data.value("candidates",Json::array()))if(c.value("id","")==id){
   if(c.value("identifying",false))return false;   // no Adopt before openACE has the ACE's UID
   clear();candidate_=c;context_=data;
   if(data.value("capabilities",Json::object()).value("adopt_atomic",false)){
    const auto slots=c.value("slots",Json());
    if(!slots.is_number_integer()||slots<Json(1)||slots>Json(4)){clear();return false;}
    const auto editor=data.value("openace_editor",Json::object());
    for(const auto&row:editor.value("candidates",Json::array()))if(row.value("device","")==id&&row.value("claimed_by",Json()).is_null()){
     if(atomic_candidate_.is_object()){clear();return false;}
     atomic_candidate_=row;
    }
    if(!atomic_candidate_.is_object()){clear();return false;}
    const auto serial=c.value("usb_serial",Json()),path=c.value("usb_path",Json());
    if((!serial.is_string()||serial.get_ref<const std::string&>().empty())&&
       (!path.is_string()||path.get_ref<const std::string&>().empty())){clear();return false;}
    settings_={{"name",""},{"slots",Json::array()}};
    if(serial.is_string()&&!serial.get_ref<const std::string&>().empty())settings_["usb_serial"]=serial;
    else settings_["usb_path"]=path;
    for(int slot=0;slot<slots.get<int>();++slot)
     settings_["slots"].push_back({{"slot",slot},{"head",nullptr}});
   }
   return true;}
  return false;
 }
 bool atomic()const{return settings_.is_object();}
 const Json& settings()const{return settings_;}
 const Json& atomic_candidate()const{return atomic_candidate_;}
 bool assign_head(const Json&data,unsigned slot,const std::string&head){
  if(!atomic()||!can_confirm(data)||slot>=settings_.at("slots").size())return false;
  const auto editor=data.value("openace_editor",Json::object());
  if(!head.empty()&&!editor.value("heads",Json::object()).contains(head))return false;
  settings_["slots"][slot]["head"]=head.empty()?Json():Json(head);
  return true;
 }
 bool set_name(const Json&data,const std::string&name){
  if(!atomic()||!can_confirm(data)||name.size()>64||
     std::any_of(name.begin(),name.end(),[](unsigned char c){return c<32||c==127;}))return false;
  settings_["name"]=name.find_first_not_of(' ')==std::string::npos?"":name;
  return true;
 }
 // The helper receipt says what was committed. The current producer
 // inventory proves that the unit is ready to display in this session.
 static Json atomic_readback(const Json&data,const Json&request){
  if(!data.value("fresh",false)||!mode_of(data).openace())return Json();
  const auto record=data.value("tool_map_operation",Json::object());
  const auto edit=request.value("edit",Json::object());
  if(!edit.contains("adopt")||data.value("ace_session",Json())!=edit.value("backend_session",Json())||
     record.value("id","")!=request.value("id","")||record.value("session","")!=request.value("session","")||
     record.value("request",Json())!=edit)return Json();
  const auto state=record.value("state","");
  if(state=="refused"||state=="unknown")return {{"state",state},{"message",record.value("reason","")}};
  if(state!="complete")return Json();
  const auto committed=record.value("config_revision",Json()), live=data.value("ace_config_revision",Json());
  const auto id=record.value("unit","");
  if(id.empty()||!committed.is_number_integer()||!live.is_number_integer()||live<committed)return Json();
  const auto units=data.value("units",Json::array());
  if(std::count_if(units.begin(),units.end(),[&](const Json&unit){return unit.value("id","")==id;})!=1)return Json();
  return {{"state","complete"},{"unit",id},{"message",record.value("detail","")}};
 }
 bool pending()const {return operation_.is_object()&&(operation_.value("state","")=="pending"||operation_.value("state","")=="unknown");}
 std::string unavailable(const Json&data)const{
  if(!active())return "This discovery is no longer available.";
  if(!operation_.is_null())return "A request was already submitted; check its result.";
  if(!data.value("fresh",false)||!mode_of(data).openace())return "Fresh openACE status is required.";
  if(!AceUnitPreview::idle(data))return "Unit setup is unavailable during an active or paused print.";
  // The same port is being identified again: wait; the review stays open and
  // is ready again once the same UID is back.
  for(const auto&c:data.value("candidates",Json::array()))
   if(c.value("id","")==candidate_.value("id","")&&c.value("identifying",false))return identifying_text();
  for(const auto*key:{"owner","session","revision"})if(data.value(key,"").empty()||data.value(key,"")!=context_.value(key,""))return "Printer context changed; reopen the unit review.";
  if(data.value("openace_editor_revision",Json())!=context_.value("openace_editor_revision",Json()))return "Editor data changed; reopen the unit review.";
  if(atomic()){
   if(!data.value("capabilities",Json::object()).value("adopt_atomic",false))return "Unit adoption is temporarily unavailable.";
   const auto rows=data.value("openace_editor",Json::object()).value("candidates",Json::array());
   if(std::count(rows.begin(),rows.end(),atomic_candidate_)!=1)return "This discovery changed; reopen adoption.";
  }else if(!data.value("capabilities",Json::object()).value("adopt",false))return "This backend does not support adoption from the screen.";
  for(const auto&c:data.value("candidates",Json::array()))if(c==candidate_)return "";
  return "This discovery changed; reopen adoption.";
 }
 bool can_confirm(const Json&data)const{return unavailable(data).empty();}
 static std::string identifying_text(){return "Identifying\xe2\x80\xa6";}
 void confirmed(const Receipt&r){if(!operation_.is_null())return;operation_={{"id",r.id},{"state",r.state},{"message",r.message},{"action",candidate_.value("action",std::string("adopt"))},{"owner",context_.value("owner","")},{"session",context_.value("session","")},{"arguments",candidate_}};}
 void confirmed_atomic(const Receipt&receipt,const Json&request){
  confirmed(receipt);
  operation_["action"]="adopt_atomic";
  operation_["arguments"]={{"mapping",request}};
 }
 void observe(const Json&data){
  if(!pending()||!data.value("fresh",false))return;
  if(data.value("owner","")!=operation_.value("owner","")||data.value("session","")!=operation_.value("session","")){
   operation_["state"]="unknown";operation_["message"]="Backend changed; check unit status before retrying.";return;
  }
  auto receipts=data.value("receipts",Json::object());const auto id=operation_.value("id","");if(!receipts.contains(id))return;
  const auto&r=receipts[id];for(const auto*key:{"owner","session","action"})if(r.value(key,"")!=operation_.value(key,""))return;
  const auto state=r.value("state","");if(state!="pending"&&state!="unknown"&&state!="refused"&&state!="complete")return;
  if(state=="complete"&&operation_.value("action","")=="adopt_atomic"){
   const auto id=r.value("unit","");
   if(id.empty())return;
   operation_["unit"]=id;
  }else if(state=="complete"){
   bool present=false;for(const auto&u:data.value("units",Json::array()))if(u.value("id","")==candidate_.value("logical_name",""))present=true;
   if(!present)return;
  }
  operation_["state"]=state;operation_["message"]=r.value("message","");
 }
};
}}
