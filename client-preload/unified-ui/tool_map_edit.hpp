// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "model.hpp"
#include <set>
namespace wmp_ui {
inline bool same_slot_assignment(const Json&left,const Json&right){
 return left.is_object()&&right.is_object()&&left.contains("slots")&&right.contains("slots")&&
        left.at("backend_session")==right.at("backend_session")&&left.at("slots")==right.at("slots")&&
        left.value("physical_before",Json())==right.value("physical_before",Json())&&
        left.value("registration",Json())==right.value("registration",Json());
}

inline Json slot_assignment_registration(const Json&editor,const Json&draft){
 const auto row=editor.value("units",Json::object()).value(draft.value("id",""),Json::object());
 if(row.value("replacement",false))return Json();
 for(const auto*field:{"usb_serial","usb_path"}){
  const auto value=row.value(field,Json());
  if(value.is_string()&&!value.get<std::string>().empty())return {{"field",field},{"value",value}};
 }
 return Json();
}

inline Json slot_assignment_edit(const Json&session,const Json&revision,const Json&before,
                                 const Json&current,const Json&draft,const Json&registration=Json()){
 const auto unit=draft.at("id").get<std::string>();
 const auto&assignments=draft.at("assignments");
 if(!assignments.is_object()||assignments.empty()||assignments.size()>4)
  throw std::runtime_error("Slot inventory changed. Review the current slot assignments.");
 Json slots=Json::array(),physical_before=Json::object();
 for(auto it=assignments.begin();it!=assignments.end();++it){
  const auto& key=it.key();
  if(key.size()!=unit.size()+2||key.compare(0,unit.size()+1,unit+":")!=0||key.back()<'0'||key.back()>'3'||!current.contains(key))
   throw std::runtime_error("Slot inventory changed. Review the current slot assignments.");
  const auto head=it.value().get<std::string>();
  if(!head.empty()&&(head.size()!=2||head[0]!='h'||head[1]<'0'||head[1]>'3'))
   throw std::runtime_error("Invalid physical head.");
  const Json assignment=head.empty()?Json():Json(head);
  const auto& prior=current.at(key);
  physical_before[key]=prior==Json("")?Json():prior;
  if(prior!=assignment&&!(head.empty()&&prior==Json("")))
   slots.push_back({{"unit",unit},{"slot",key.back()-'0'},{"head",assignment}});
 }
 Json edit={{"backend_session",session},{"config_revision",revision},{"before",before},{"slots",slots},{"physical_before",physical_before}};
 if(!registration.is_null())edit["registration"]=registration;
 return edit;
}

// Translate the unit's slot selectors into a reviewed whole-table edit. This
// owns UI tool allocation only; openACE still validates the final topology.
inline Json unit_tool_map_edit(const Json&raw,const Json&draft){
 const auto uid=draft.at("id").get<std::string>();
 const auto&management=raw.at("management");
 if(uid.empty()||!management.at("units").contains(uid))throw std::runtime_error("Unit is no longer registered.");
 const auto&assignments=draft.at("assignments");
 if(!assignments.is_object())throw std::runtime_error("Invalid slot assignments.");
 std::map<std::string,int>slots;
 for(auto it=management.at("source_settings").begin();it!=management.at("source_settings").end();++it){
  if(it.key().compare(0,uid.size()+1,uid+":")!=0)continue;
  const auto suffix=it.key().substr(uid.size()+1);
  if(suffix.size()!=1||suffix[0]<'0'||suffix[0]>'3')throw std::runtime_error("Unsupported slot address.");
  slots[it.key()]=suffix[0]-'0';
 }
 if(slots.empty()||assignments.size()!=slots.size())throw std::runtime_error("Slot inventory changed. Review the current slot assignments.");
 for(const auto&slot:slots){
  if(!assignments.contains(slot.first)||!assignments[slot.first].is_string())throw std::runtime_error("Slot inventory changed. Review the current slot assignments.");
  const auto head=assignments[slot.first].get<std::string>();
  if(!head.empty()&&(head.size()!=2||head[0]!='h'||head[1]<'0'||head[1]>'3'))throw std::runtime_error("Invalid physical head.");
 }
 const auto limit=raw.at("capabilities").at("max_virtual_tools");
 if(!limit.is_number_integer()||limit.get<int>()<1||limit.get<int>()>256)throw std::runtime_error("Tool capacity is unavailable.");
 const int maximum=limit.get<int>();
 const auto&before=raw.at("default_tool_map");
 if(!before.is_object())throw std::runtime_error("Tool map is unavailable.");
 Json after=before;std::set<int>reserved;std::set<std::string>routed;
 for(auto it=before.begin();it!=before.end();++it){
  const auto key=it.key();
  if(key.empty()||key.size()>6||key.find_first_not_of("0123456789")!=std::string::npos)throw std::runtime_error("Invalid tool identifier.");
  const int tool=std::stoi(key);
  if(std::to_string(tool)!=key||tool>=maximum)throw std::runtime_error("Tool identifier exceeds capacity.");
  reserved.insert(tool);
  const auto&route=it.value();
  if(!route.is_object()||!route.contains("unit"))throw std::runtime_error("Invalid tool route.");
  if(route["unit"]!=uid)continue;
  if(!route.at("slot").is_number_integer())throw std::runtime_error("Invalid slot route.");
  const auto source=uid+":"+std::to_string(route.at("slot").get<int>());
  if(!slots.count(source))throw std::runtime_error("Mapped slot is missing from inventory.");
  routed.insert(source);const auto head=assignments.at(source).get<std::string>();
  if(head.empty())after.erase(key);else after[key]["head"]=head;
 }
 for(const auto&slot:slots){
  const auto head=assignments.at(slot.first).get<std::string>();
  if(head.empty()||routed.count(slot.first))continue;
  int tool=0;while(tool<maximum&&reserved.count(tool))++tool;
  if(tool==maximum)throw std::runtime_error("No unused tool ID is available. Save unassignments before adding a route.");
  reserved.insert(tool);after[std::to_string(tool)]={{"head",head},{"unit",uid},{"slot",slot.second}};
 }
 return {{"backend_session",raw.at("session_id")},{"config_revision",raw.at("config_revision")},{"before",before},{"after",after}};
}
// Build the same review from the normalized screen model. The backend compares
// this displayed edit with its independently rebuilt edit before enqueueing.
inline Json unit_tool_map_review(const Json&data,const Json&draft){
 if(data.value("slot_assignment_api",false)){
  for(const auto&unit:data.at("units"))if(unit.at("id")==draft.at("id"))
   return slot_assignment_edit(data.at("ace_session"),data.at("ace_config_revision"),
                               data.at("tool_map_table"),unit.at("assignments"),draft,
                               slot_assignment_registration(data.value("openace_editor",Json::object()),draft));
  throw std::runtime_error("Unit is no longer registered.");
 }
 Json units=Json::object(),sources=Json::object();
 for(const auto&unit:data.at("units"))units[unit.at("id").get<std::string>()]=Json::object();
 for(const auto&source:data.at("sources"))if(ace_source(source))sources[source.at("id").get<std::string>()]=Json::object();
 return unit_tool_map_edit(Json{{"session_id",data.at("ace_session")},{"config_revision",data.at("ace_config_revision")},
  {"capabilities",{{"max_virtual_tools",data.at("tool_map_capacity")}}},{"default_tool_map",data.at("tool_map_table")},
  {"management",{{"units",units},{"source_settings",sources}}}},draft);
}
inline std::vector<std::string> tool_map_changes(const Json&edit,const Json&sources=Json::array()){
 if(edit.contains("slots")){
  std::vector<std::string> rows;
  for(const auto&slot:edit.at("slots")){
   const auto id=slot.at("unit").get<std::string>()+":"+std::to_string(slot.at("slot").get<int>());
   auto name="Slot "+std::to_string(slot.at("slot").get<int>()+1);
   for(const auto&source:sources)if(source.value("id","")==id)name=source.value("name",name);
   const auto head=slot.at("head");
   rows.push_back(head.is_null()?"Unassign "+name:name+" / Head "+std::to_string(head.get<std::string>()[1]-'0'+1));
  }
  return rows;
 }
 const auto&before=edit.at("before");const auto&after=edit.at("after");std::set<int>tools;
 for(auto it=before.begin();it!=before.end();++it)tools.insert(std::stoi(it.key()));
 for(auto it=after.begin();it!=after.end();++it)tools.insert(std::stoi(it.key()));
 auto destination=[&sources](const Json&route){
  const auto head=route.at("head").get<std::string>();
  std::string name="External";
  if(!route.at("unit").is_null()){
   const auto slot=route.at("slot").get<int>();
   const auto id=route.at("unit").get<std::string>()+":"+std::to_string(slot);
   name="Slot "+std::to_string(slot+1);
   for(const auto&source:sources)if(source.value("id","")==id){
    name=source.value("name",name);
    break;
   }
  }
  return name+" / Head "+std::to_string(head.at(1)-'0'+1);
 };
 std::vector<std::string>rows;
 for(int tool:tools){const auto id=std::to_string(tool);
  if(!after.contains(id))rows.push_back("Remove T"+id+" / "+destination(before.at(id)));
  else if(!before.contains(id))rows.push_back("Add T"+id+" / "+destination(after.at(id)));
  else if(before.at(id)!=after.at(id))rows.push_back("T"+id+": "+destination(before.at(id))+" to "+destination(after.at(id)));
 }
 return rows;
}
// A transport reply alone is never evidence that the reviewed map was saved.
inline Json tool_map_readback(const Json&data,const Json&request){
 const auto result=data.value("tool_map_operation",Json::object());
 if(!data.value("fresh",false)||!mode_of(data).openace()||
    result.value("id","")!=request.value("id","")||result.value("session","")!=request.value("session","")||
    result.value("request",Json())!=request.value("edit",Json()))
  return {{"state","unknown"},{"message","Mapping result unavailable. Review current assignments before another save."}};
 const auto state=result.value("state","");
 if(state=="complete"&&data.value("ace_config_revision",Json())==result.value("config_revision",Json())){
  const auto&edit=request.at("edit");
  bool matched=true;
  if(edit.contains("slots")){
   const auto sources=data.value("sources",Json::array());
   for(const auto&slot:edit.at("slots")){
    const auto key=slot.at("unit").get<std::string>()+":"+std::to_string(slot.at("slot").get<int>());
    const auto head=slot.at("head").is_null()?"":slot.at("head").get<std::string>();
    matched=matched&&std::any_of(sources.begin(),sources.end(),[&](const Json&source){
     return source.value("id","")==key&&source.value("head","")==head;
    });
   }
  }else matched=data.value("tool_map_table",Json())==edit.at("after");
  if(matched)return {{"state","complete"},{"message","Slot assignments saved."}};
 }
 if(state=="pending")return {{"state","pending"},{"message","Saving slot assignments."}};
 if(state=="refused")return {{"state","refused"},{"message",result.value("reason","Slot assignments were refused.")}};
 return {{"state","unknown"},{"message",result.value("reason","").empty()?"Mapping save is unconfirmed. Review current assignments before another save.":result.at("reason")}};
}
}
