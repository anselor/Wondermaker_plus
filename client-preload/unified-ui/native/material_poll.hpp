// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"
#include <stdexcept>
#include <set>
namespace wmp_ui { namespace native {
// Only configuration is retained. Live presence/operation evidence is never
// carried across requests, and a configuration reply cannot renew its timestamp.
class MaterialPoll {
 Json configuration_=Json::object();std::string context_;
 static std::string context(const Json&helper){
  if(!helper.is_object()||!helper.value("session_id",Json()).is_string()||!helper.value("identity_revision",Json()).is_string())return "";
  Json active_nozzles=Json::object();
  const auto nozzles=helper.value("nozzles",Json::object());
  if(nozzles.is_object())for(auto head=nozzles.begin();head!=nozzles.end();++head)if(head.value().is_object())active_nozzles[head.key()]=head.value().value("active_diameter",Json());
  return Json{{"nozzle_revision",helper.value("nozzle_revision",Json())},{"active_nozzles",active_nozzles},{"session",helper.at("session_id")},{"identity",helper.at("identity_revision")},{"writable",helper.value("identity_writable",false)},{"owner",helper.value("afc_metadata",Json::object()).value("owner","")}}.dump();
 }
public:
 // These live fields belong to the integrated WM+ views, not cached R4
 // configuration. Include them only when the openACE owner is present.
 static const char*openace_fields(){return "toolhead_service_available,toolhead_paused_available,tool_map_protocol,tool_map_available,slot_assignment_available,atomic_adoption_available,tool_map_operation,dryer_protocol,dryers,dryer_operations,openace_print_control,openace_print_cancel,nozzle_edit_ready,nozzle_edit_reason";}
 static std::string with_openace(const std::string&query){return query+","+openace_fields();}
 static const char*configuration_fields(){return "session_id,identity_revision,identity_writable,afc_metadata,nozzles,nozzle_revision,identities,heater_settings,filament_materials,toolhead_action_protocol,toolhead_recovery_protocol,toolhead_cancel_protocol,print_cancel_protocol,print_start_cancel_protocol,print_cancel_resolution_protocol,recovery_review_protocol,recovery_continue_protocol,checkpoint_continue_protocol,recovery_ticket_protocol,recovery_stop_protocol,recovery_early_stop_protocol,recovery_resolution_protocol,recovery_retirement_protocol,print_start_protocol,print_sequence_protocol,print_material_confirmation_protocol,openace_print_start_protocol,filament_check_protocol,filament_sequence_protocol,filament_cancel_protocol,filament_recovery_protocol,filament_runout_protocol,openace_unload_protocol,openace_load_protocol,filament_recipe_write_protocol,filament_details_protocol,filament_screen_details_protocol,nozzle_settings_protocol";}
 static const char*live_fields(){return "saved_print_offer,extruder_service,extruder_service_protocol,extruder_service_ready,extruder_service_reverse,extruder_service_reverse_heads,extruder_service_reverse_reason,filament_service,filament_service_protocol,filament_service_hold,filament_service_error,screen_receipt_revision,available,session_id,command_generation,identity_revision,identity_writable,afc_metadata,attachment,filament_request_sequence,toolhead_request_sequence,toolhead_operation,toolchange_pause,print_submission,print_preparation,print_cancel,print_cancel_resolution,recovery_resolution,recovery_retirement,recovery_submission,recovery_attempt,recovery_restore_error,recovery_temperatures,profile_import,print_request_sequence,filament_presence,filament_loaded,filament_operation,paused_filament,paused_toolhead_actions,resume_progress,filament_position,nozzles,nozzle_save,nozzle_revision,nozzle_settings_protocol,filament_runout_protocol,physical_mapping,preload,unload_hold";}
 static bool idle(const Json&status){
  if(status.value("webhooks",Json::object()).value("state","")!="ready")return false;
  const auto state=status.value("print_stats",Json::object()).value("state","");
  if(state!="standby"&&state!="complete"&&state!="cancelled")return false;
  const auto&helper=status.at("wm_material");
  if(helper.value("filament_service_hold",Json(false))==Json(true))return false;
  for(const auto*field:{"extruder_service","filament_service","tool_map_operation"}){
   const auto record=helper.value(field,Json::object());
   if(!record.is_object())return false;
   const auto state=record.value("state","");
   if(state=="pending"||state=="running"||state=="waiting"||state=="stopping"||state=="unknown")return false;
  }
  for(const auto*field:{"print_preparation","openace_print_control"}){
   const auto record=helper.value(field,Json::object());
   if(record.is_object()&&record.value("active",Json())==Json(true))return false;
  }
  const auto dryers=helper.value("dryer_operations",Json::object());
  if(dryers.is_object())for(const auto&record:dryers){
   if(!record.is_object())return false;
   const auto result=record.value("result",Json::object());
   if(!result.is_object())return false;
   const auto state=result.value("state","");
   if(state=="pending"||state=="unknown")return false;
  }
  for(const auto*field:{"filament_operation","toolhead_operation","print_submission","print_cancel","recovery_attempt","recovery_submission"}){
   const auto operation=helper.value(field,Json::object()).value("state","");
   if(operation=="pending"||operation=="running"||operation=="stopping"||operation=="unknown")return false;
  }
  const auto recovery=status.value("wmp_recovery",Json::object());
  if(recovery.is_object()&&(recovery.value("homing",false)||recovery.value("calibration_active",false)))return false;
  const auto ace=status.value("openace",Json::object());
  if(ace.is_object()&&(!ace.value("operation",Json()).is_null()||!ace.value("material_change_prompt",Json()).is_null()))return false;
  return true;
 }
 static std::string live_query(){return std::string("wm_material=")+live_fields();}
 static std::string receipt_bodies(){return "filament_operation,toolhead_operation,print_cancel,recovery_retirement";}
 static std::string receipt_fields(){return "session_id,screen_receipt_revision,"+receipt_bodies();}
 static std::string compact_query(){
  static const std::string query=[]{
   const auto excluded=","+receipt_bodies()+",";
   std::string result="wm_material=",fields=live_fields();std::size_t start=0;
   while(start<fields.size()){
    const auto end=fields.find(',',start);const auto key=fields.substr(start,end-start);
    if(excluded.find(","+key+",")==std::string::npos){if(result.back()!='=')result+=",";result+=key;}
    if(end==std::string::npos)break;
    start=end+1;
   }
   return result;
  }();
  return query;
 }
 static std::string initial_query(){
  std::set<std::string> unique;const auto fields=std::string(live_fields())+","+configuration_fields();std::size_t at=0;
  while(at<fields.size()){const auto end=fields.find(',',at);unique.insert(fields.substr(at,end==std::string::npos?end:end-at));if(end==std::string::npos)break;at=end+1;}
  std::string query="wm_material=";for(const auto&field:unique){if(query.back()!='=')query+=",";query+=field;}return query;
 }
 static std::string configuration_query(){return std::string("/printer/objects/query?wm_material=")+configuration_fields();}
 bool bound()const{return !context_.empty();}
 void invalidate(){configuration_=Json::object();context_.clear();}
 bool needs_configuration(const Json&helper)const{const auto key=context(helper);return !key.empty()&&key!=context_;}
 void bind(const Json&helper){
  const auto key=context(helper);if(key.empty()){invalidate();return;}
  configuration_=Json::object();std::string fields=configuration_fields();std::size_t at=0;
  while(at<fields.size()){const auto end=fields.find(',',at);const auto field=fields.substr(at,end==std::string::npos?end:end-at);if(helper.contains(field))configuration_[field]=helper[field];if(end==std::string::npos)break;at=end+1;}
  context_=key;
 }
 void enrich(Json&live,const Json&reply){
  if(context(live)!=context(reply)||context(live).empty())throw std::runtime_error("Material configuration context changed");
  bind(reply);merge(live);
 }
 void merge(Json&live)const{
  if(context(live).empty()||context(live)!=context_)throw std::runtime_error("Material configuration is not current");
  for(auto field=configuration_.begin();field!=configuration_.end();++field)if(!live.contains(field.key()))live[field.key()]=field.value();
 }
 };
// Display plans have a separate, bounded lease. Reusing them never changes
// the live observation timestamp. Begin still revalidates its context backend-side.
class MaterialDetailsPoll {
 Json details_=Json::object(),context_=Json::object();std::int64_t at_=-1;
public:
 void invalidate(){details_=Json::object();context_=Json::object();at_=-1;}
 bool reusable(const Json&helper,std::int64_t now)const{return at_>=0&&now>=at_&&now-at_<1500&&context_==helper;}
 void bind(const Json&helper,const Json&details,std::int64_t received){
  if(!details.value("filament_details_ready",false)||details.value("session_id","")!=helper.value("session_id","")||details.value("command_generation",-1LL)!=helper.value("command_generation",-2LL))throw std::runtime_error("Filament detail context changed");
  details_=Json::object();
  for(const auto*key:{"filament_details_ready","filament_recipe_write","filament_procedures","filament_procedure_errors"})if(details.contains(key))details_[key]=details.at(key);
  context_=helper;at_=received;
 }
 void merge(Json&helper)const{for(auto field=details_.begin();field!=details_.end();++field)helper[field.key()]=field.value();}
};
}}
