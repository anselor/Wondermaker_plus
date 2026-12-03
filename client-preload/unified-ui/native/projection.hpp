// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "wmp_openace_labels.hpp"
#include <set>
#include "../model.hpp"
#include "../../openace-compat/screen1113/source/client/management_commands.hpp"
#include "probe_editor_status.hpp"
#include "nozzle_scrub_status.hpp"
#include "case_light_status.hpp"
#include "running_now.hpp"
#include <cstdint>
#include <cstdio>
namespace wmp_ui { namespace native {
inline Json calibration_save_result(const Json&value){
 if(!value.is_object()||!value.contains("protocol")||!value["protocol"].is_number_integer()||value["protocol"]!=1)return Json::object();
 for(const auto*key:{"session","request"})if(!value.contains(key)||!value[key].is_string()||value[key].get<std::string>().size()!=32||value[key].get<std::string>().find_first_not_of("0123456789abcdef")!=std::string::npos)return Json::object();
 if(!value.contains("state")||!value["state"].is_string())return Json::object();
 const auto state=value["state"].get<std::string>();if(state!="pending"&&state!="saved"&&state!="confirmed"&&state!="unconfirmed")return Json::object();
 if(value.contains("error")&&!value["error"].is_string())return Json::object();
 return Json{{"protocol",1},{"session",value["session"]},{"request",value["request"]},{"state",state},{"error",value.value("error","").substr(0,512)}};
}
inline Json calibration_attempt_result(const Json&value){
 if(!value.is_object()||!value.contains("protocol")||!value["protocol"].is_number_integer()||value["protocol"]!=1)return Json::object();
 for(const auto*key:{"session","request"})if(!value.contains(key)||!value[key].is_string()||value[key].get<std::string>().size()!=32||value[key].get<std::string>().find_first_not_of("0123456789abcdef")!=std::string::npos)return Json::object();
 if(!value.contains("state")||!value["state"].is_string()||!value.contains("error")||!value["error"].is_string())return Json::object();
 const auto state=value["state"].get<std::string>();if(state!="pending"&&state!="refused"&&state!="failed"&&state!="saved"&&state!="complete")return Json::object();
 Json out{{"protocol",1},{"session",value["session"]},{"request",value["request"]},{"state",state},{"error",value["error"].get<std::string>().substr(0,512)}};
 const auto operation=value.value("operation",Json());
 if(operation.is_string()&&(operation=="home"||operation=="calibration"))out["operation"]=operation;
 if(state=="complete"&&out.value("operation","")!="home")return Json::object();
 if(out.value("operation","")=="home"){
  const auto axes=value.value("home_axes",Json()),origin=value.value("home_origin",Json());
  if(axes.is_string()){const auto a=axes.get<std::string>();if(a=="X"||a=="Y"||a=="Z"||a=="X/Y"||a=="X/Z"||a=="Y/Z"||a=="X/Y/Z")out["home_axes"]=a;}
  if(origin.is_string()&&(origin=="raw"||origin=="request"))out["home_origin"]=origin;
 }
 if(value.contains("cancel_requested")&&value["cancel_requested"].is_boolean())out["cancel_requested"]=value["cancel_requested"];
 if(value.contains("cancel_phase")&&value["cancel_phase"].is_string())out["cancel_phase"]=value["cancel_phase"].get<std::string>().substr(0,160);
 const auto cleanup=value.value("cancel_cleanup",Json());
 if(cleanup.is_object()&&cleanup.contains("state")&&cleanup["state"].is_string()&&cleanup.contains("offsets")&&cleanup["offsets"].is_string()&&cleanup.contains("park")&&cleanup["park"].is_string()&&cleanup.contains("error")&&cleanup["error"].is_string()){
  const auto state=cleanup["state"].get<std::string>(),offsets=cleanup["offsets"].get<std::string>(),park=cleanup["park"].get<std::string>(),error=cleanup["error"].get<std::string>();
  const bool known_offsets=offsets=="restored"||offsets=="not_needed"||offsets=="unconfirmed";
  const bool known_park=park=="parked"||park=="already_docked"||park=="not_moved"||park=="unconfirmed"||park=="not_attempted"||(park=="held"&&out.value("operation","")=="home");
  const bool complete=state=="complete"&&offsets!="unconfirmed"&&park!="unconfirmed"&&park!="not_attempted"&&error.empty();
  if(known_offsets&&known_park&&(complete||state=="running"||state=="incomplete"))out["cancel_cleanup"]={{"state",state},{"offsets",offsets},{"park",park},{"error",error.substr(0,512)}};
 }
 const auto checkpoints=value.value("checkpoints",Json());
 if(checkpoints.is_array()&&checkpoints.size()<=16){
  Json records=Json::array();
  for(const auto&r:checkpoints){
   if(!r.is_object()||!r.contains("type")||!r["type"].is_string()||!r.contains("state")||!r["state"].is_string()
      ||!r.contains("sha256")||!r["sha256"].is_string()||!r.contains("sequence")||!r["sequence"].is_number_integer())continue;
   const auto type=r["type"].get<std::string>(),state=r["state"].get<std::string>(),hash=r["sha256"].get<std::string>();
   const auto sequence=r["sequence"].get<std::int64_t>();
   const bool kind=type=="mesh"||type=="vibration"||type=="pid:extruder"||type=="pid:extruder1"||type=="pid:extruder2"||type=="pid:extruder3";
   if(!kind||sequence<0||(state!="saved"&&state!="pending"&&state!="unconfirmed"))continue;
   if(state=="saved"&&(hash.size()!=64||hash.find_first_not_of("0123456789abcdef")!=std::string::npos))continue;
   records.push_back({{"type",type},{"state",state},{"sequence",sequence},{"sha256",state=="saved"?hash:""}});
  }
  out["checkpoints"]=records;
 }
 // Outcome of the offset stage; absent from backends that do not report it.
 if(value.contains("offsets")&&value["offsets"].is_string()){
  const auto offsets=value["offsets"].get<std::string>();
  if(offsets=="none"||offsets=="measured"||offsets=="stopped")out["offsets"]=offsets;
 }
 // The backend will admit one SAVE_CONFIG for this failed attempt. Absent or
 // not a boolean reads as false.
 if(value.contains("early_save_available")&&value["early_save_available"].is_boolean())out["early_save_available"]=value["early_save_available"];
 return out;
}
// Brand names from OrcaSlicer CreatePresetsDialog.cpp, filament_vendors,
// supplemented with Bambu Lab (reserved/excluded in Orca custom creation),
// Generic and WonderMaker for this filament-management catalogue.
// snapshot f55615d7488fe570942f5e25548b8ab9b30778d0 (2026-11-08).
// https://github.com/OrcaSlicer/OrcaSlicer/blob/f55615d7488fe570942f5e25548b8ab9b30778d0/src/slic3r/GUI/CreatePresetsDialog.cpp
inline Json filament_brands(const Json&sources){
 static const std::vector<std::string> catalogue={
  "3D BEST-Q",
  "3D Hero",
  "3D-Fuel",
  "3Dgenius",
  "3DJake",
  "3DXTECH",
  "Aceaddity",
  "AddNorth",
  "Amazon Basics",
  "AMOLEN",
  "Ankermake",
  "Anycubic",
  "Atomic",
  "AzureFilm",
  "Bambu Lab",
  "BASF",
  "Bblife",
  "BCN3D",
  "Beyond Plastic",
  "California Filament",
  "Capricorn",
  "CC3D",
  "CERPRiSE",
  "colorFabb",
  "Comgrow",
  "Cookiecad",
  "Creality",
  "Das Filament",
  "DO3D",
  "DOW",
  "DREMC",
  "DSM",
  "Duramic",
  "ELEGOO",
  "Eryone",
  "Essentium",
  "eSUN",
  "Extrudr",
  "Fiberforce",
  "Fiberlogy",
  "Fil X",
  "FilaCube",
  "Filamentive",
  "FilamentOne",
  "Fillamentum",
  "FLASHFORGE",
  "Formfutura",
  "Francofil",
  "FusRock",
  "GEEETECH",
  "Generic",
  "Giantarm",
  "Gizmo Dorks",
  "GreenGate3D",
  "HATCHBOX",
  "Hello3D",
  "IC3D",
  "IEMAI",
  "IIID Max",
  "INLAND",
  "iProspect",
  "iSANMATE",
  "Justmaker",
  "Keene Village Plastics",
  "Kexcelled",
  "LDO",
  "MakerBot",
  "MatterHackers",
  "MIKA3D",
  "NinjaTek",
  "Nobufil",
  "Novamaker",
  "OVERTURE",
  "OVVNYXE",
  "Polymaker",
  "Priline",
  "Printed Solid",
  "Protopasta",
  "Prusament",
  "Push Plastic",
  "R3D",
  "RatRig",
  "Re-pet3D",
  "re3D",
  "Recreus",
  "Regen",
  "Sain SMART",
  "SliceWorx",
  "Snapmaker",
  "SnoLabs",
  "Spectrum",
  "SUNLU",
  "Tianse",
  "TTYT3D",
  "UltiMaker",
  "Valment",
  "Verbatim",
  "VO3D",
  "Voxelab",
  "VOXELPLA",
  "WonderMaker",
  "YOOPAI",
  "Yousu",
  "Ziro",
  "Zyltech",
 };
 auto brands=catalogue;
 // Retain the spelling of saved identities so the selected value still matches.
 for(const auto&source:sources){
  auto brand=identity_display_text(source.value("identity",Json::object()),"brand","");
  if(brand.empty())continue;
  auto found=std::find_if(brands.begin(),brands.end(),[&](const std::string&b){return brand_sort_key(b)==brand_sort_key(brand);});
  if(found==brands.end())brands.push_back(brand);else *found=brand;
 }
 std::sort(brands.begin(),brands.end(),[](const std::string&a,const std::string&b){return brand_sort_key(a)<brand_sort_key(b);});
 return brands;
}
inline Json identity(const Json&row){
 if(!row.is_object())return {{"brand","Generic"},{"material","Unknown"},{"color","#888888"}};
 auto brand=row.value("vendor","");if(brand.empty())brand="Generic";
 Json result={{"brand",brand},{"material",row.value("material","Unknown")},{"color",row.value("color","#888888")}};
 if(row.value("appearance",Json()).is_string())result["appearance"]=row.at("appearance");
 if(row.value("additional_colors",Json()).is_array())result["additional_colors"]=row.at("additional_colors");
 for(const auto*key:{"nozzle_temp","nozzle_temp_min","nozzle_temp_max"})if(row.contains(key)&&row[key].is_number()&&(std::string(key)!="nozzle_temp"||row[key].get<double>()>0))result[key]=row[key];
 return result;
}
inline std::string revision(const Json&value){std::uint64_t h=14695981039346656037ULL;for(unsigned char c:value.dump())h=(h^c)*1099511628211ULL;return std::to_string(h);}
inline bool heater_fields_only(const std::set<std::string>&fields){
 for(const auto&field:fields){
  const auto dot=field.find('.');
  if(dot==std::string::npos)return false;
  const auto object=field.substr(0,dot),name=field.substr(dot+1);
  if(object!="extruder"&&object!="extruder1"&&object!="extruder2"&&object!="extruder3")return false;
  if(name!="temperature"&&name!="target"&&name!="can_extrude")return false;
 }
 return true;
}
// Both projection paths use the same rounding and independent heater evidence.
inline std::string home_control_filament_type(const Json&data,int extruder){
 if(extruder<0||extruder>3)return "Unknown";
 const auto head="h"+std::to_string(extruder);
 const auto heads=data.find("heads");
 if(heads==data.end())return "Unknown";
 for(const auto&row:*heads)if(row.value("id","")==head){
  const auto loaded=row.value("loaded",Json::object());
  const auto state=loaded.value("state","");
  if(state=="empty")return "Empty";
  if(state=="loaded")return identity_display_text(loaded.value("identity",Json::object()),"material","Unknown");
  break;
 }
 return "Unknown";
}
inline bool project_head_heat(Json&head,const Json&heater){
 const int actual=int(heater.value("temperature",0.0)),target=int(heater.value("target",0.0));
 const bool ready=heater.value("can_extrude",false);
 if(head.value("actual",Json())==actual&&head.value("target",Json())==target&&head.value("can_extrude",Json())==ready)return false;
 head["actual"]=actual;head["target"]=target;head["can_extrude"]=ready;
 return true;
}
// Backend evidence to display model. Never equates configured identity with
// loaded identity; absent physical evidence stays unknown.
inline Json project(const Json&status,const Json&ace,bool present,const std::string&standalone_session){
 Json out={{"owner",present?"openace":"standalone"},{"session",present?std::to_string(ace.at("session_id").get<long long>()):standalone_session},{"fresh",true},
 {"heads",Json::array()},{"sources",Json::array()},{"units",Json::array()},{"routes",Json::array()},{"candidates",Json::array()},{"capabilities",Json::object()},{"job",{{"state","unknown"}}}};
 // Moonraker can return recent object snapshots after Klipper shuts down.
 // A successful query alone cannot make those snapshots actionable.
 // Keep the one backend observation shared while deriving display fields.
 // Json::value() returns by value, so using it for the parent copied all
 // procedure plans once for each projected field and each physical head.
 const Json missing=Json::object();
 const auto&screen_helper=status.contains("wm_material")?status.at("wm_material"):missing;
 const auto&recovery_status=status.contains("wmp_recovery")?status.at("wmp_recovery"):missing;
 const auto heater_settings=screen_helper.value("heater_settings",status.value("configfile",Json::object()).value("settings",Json::object()));
 const auto printer_state=status.value("webhooks",Json::object()).value("state","unknown");
 out["printer_state"]=printer_state;out["fresh"]=printer_state=="ready";
 if(!present&&status.contains("wm_material")&&status["wm_material"].contains("session_id"))out["session"]=status["wm_material"]["session_id"];
 out["extruder_service_session"]=screen_helper.value("session_id","");
 out["tool_map_session"]=screen_helper.value("session_id","");
 out["tool_map_operation"]=screen_helper.value("tool_map_operation",Json::object());
 out["tool_map_table"]=present?ace.value("default_tool_map",Json::object()):Json::object();
 out["tool_map_capacity"]=present?ace.value("capabilities",Json::object()).value("max_virtual_tools",Json()):Json();
 out["extruder_service"]=screen_helper.value("extruder_service",Json::object());
 out["filament_service"]=screen_helper.value("filament_service",Json::object());
 const auto preparation=screen_helper.find("print_preparation");
 out["print_preparation"]=preparation!=screen_helper.end()&&preparation->is_object()?*preparation:Json::object();
 out["dryers"]=present?screen_helper.value("dryers",Json::object()):Json::object();
 out["dryer_operations"]=present?screen_helper.value("dryer_operations",Json::object()):Json::object();
 out["dryer_protocol"]=present?screen_helper.value("dryer_protocol",0):0;
 out["dryer_session"]=screen_helper.value("session_id","");
 if(present&&status.contains("openace_dryer")){
  const auto&dryer=status.at("openace_dryer");
  out["dryer_protocol"]=1;out["dryer_session"]=dryer.at("session");out["dryers"]=Json::object();
  const auto device_units=ace.at("devices").at("units");
  const auto&units=dryer.at("units");
  for(auto unit=units.begin();unit!=units.end();++unit){
   const auto&row=unit.value();
   if(!device_units.contains(unit.key())||!row.is_object())continue;
   const auto state=row.value("state","");
   out["dryers"][unit.key()]={{"native_openace",true},{"supported",true},
    {"connected",device_units.at(unit.key()).at("connected")},
    {"session",Json::array({dryer.at("session"),ace.at("config_revision")})},
    {"state",state=="off"?"stop":state=="heating"?"starting":state=="holding"?"keeping":state=="error"?"error":"unknown"},
    {"humidity_percent",row.value("humidity",Json())},{"temperature_c",row.value("temp",Json())},{"target_c",row.value("target",Json())},
    {"remaining_minutes",row.value("remaining_min",Json())},
    {"remaining_seconds",row.value("remaining_s",Json())},
    {"limits",{{"minimum_c",row.at("min")},{"maximum_c",row.at("max")},{"maximum_minutes",row.at("max_min")}}}};
   if(row.contains("policy"))out["dryers"][unit.key()]["policy"]=row.at("policy");
  }
 }
 out["filament_service_protocol"]=present?screen_helper.value("filament_service_protocol",0):0;
 out["filament_service_session"]=screen_helper.value("session_id","");
 if(out["filament_service_protocol"]==1){
  out["filament_service_hold"]=screen_helper.value("filament_service_hold",Json(false));
  out["filament_service_error"]=screen_helper.value("filament_service_error",Json(""));
 }else{
  out["filament_service"]=Json::object();
  out["filament_service_hold"]=false;
  out["filament_service_error"]="";
 }
 out["step_reverse"]=screen_helper.value("extruder_service_reverse",false);
 out["step_reverse_heads"]=screen_helper.value("extruder_service_reverse_heads",Json::object());
 out["step_reverse_reason"]=screen_helper.value("extruder_service_reverse_reason","");
 out["command_generation"]=screen_helper.value("command_generation",0LL);
 auto stats=status.value("print_stats",Json::object());auto state=stats.value("state","unknown");
 if(state=="standby"||state=="cancelled")state="idle";
 if(!present){
  const bool paused=status.value("pause_resume",Json::object()).value("is_paused",false);
  const bool sd_active=status.value("virtual_sdcard",Json::object()).value("is_active",false);
  if(paused)state="paused";
  else if(sd_active)state="printing";
  else if(state=="error")state="idle";
  out["sd_active"]=sd_active;out["paused"]=paused;
 }else if(state=="error"){
  const auto pause=status.value("pause_resume",Json::object()).value("is_paused",Json());
  const auto sd=status.value("virtual_sdcard",Json::object());
  const auto active=sd.value("is_active",Json());
  if(pause==true)state="paused";
  else if(active==true)state="printing";
  else if(pause==false&&active==false&&sd.value("file_path",Json()).is_null())state="idle";
 }
 out["job"]={{"state",state},{"id",stats.value("filename","")},{"name",stats.value("filename","")},{"allowed_actions",Json::array()}};
 const auto completion=screen_helper.value("completed_print",Json());
 if(state=="complete"&&completion.is_object()&&completion.value("filename",Json())==stats.value("filename",Json("")))
  out["completed_print"]=completion;
 if(present){
  const auto&helper=screen_helper;
  out["openace_print_start_protocol"]=helper.value("openace_print_start_protocol",0);
  out["print_helper_session"]=helper.value("session_id","");
  out["print_submission"]=helper.value("print_submission",Json::object());
  out["ace_session"]=ace.at("session_id");out["ace_config_revision"]=ace.value("config_revision",Json());
  out["ace_job"]=ace.value("job",Json());
 }
 // Moonraker returns null for absent fields in a selective object query.
 // An optional legacy persistence field must not invalidate all telemetry.
 out["unit_identity_persistence"]=identity_display_text(ace,"identity_persistence","unknown");
 const auto management=ace.value("management",Json::object());const auto identities=management.value("identity_settings",Json::object());
 Json units=management.value("units",Json::object());Json settings=management.value("source_settings",Json::object());
 const auto physical_assignments=ace.value("physical_assignments",Json());
 const auto device_units=ace.value("devices",Json::object()).value("units",Json::object());
 const bool subscribed_inventory=present&&physical_assignments.is_object();
 if(subscribed_inventory){
  units=device_units;
  settings=ace.value("inventory",Json::object());
 }
 Json routes=ace.value("active_tool_map",ace.value("default_tool_map",Json::object()));
 const auto loaded_records=screen_helper.find("filament_loaded");
 const auto presence_records=screen_helper.find("filament_presence");
 const auto standalone_records=loaded_records!=screen_helper.end()?loaded_records:presence_records;
 for(int i=0;i<4;++i){std::string heater=i?"extruder"+std::to_string(i):"extruder",head="h"+std::to_string(i);if(!status.contains(heater))continue;
  const auto&temp=status.at(heater);Json loaded={{"state","unknown"}};
  for(const auto&h:ace.value("heads",Json::array()))if(h.value("id","")==head&&h.value("contents","")=="empty_unrecorded")loaded["state"]="empty";
  if(ace.contains("loaded")&&ace["loaded"].is_object()&&ace["loaded"].contains(head)) {
   const auto&actual=ace["loaded"][head];auto observed=actual.value("state","unknown");
   if(observed=="in_transit"){
    loaded={{"state","in_transit"}};
    if(actual.value("load_allowed",false))loaded["load_allowed"]=true;
    if(actual.value("unload_review_source",Json()).is_string())loaded["unload_review_source"]=actual["unload_review_source"];
    if(actual.value("transit_identity",Json()).is_object())loaded["transit_identity"]=identity(actual["transit_identity"]);
   }
   else if(observed=="empty")loaded["state"]="empty";
   else if(observed=="loaded"&&actual.contains("destination")&&actual["destination"].is_object()) {
    const auto&dest=actual["destination"];
    const auto unit=dest.value("unit",Json()),slot=dest.value("slot",Json());
    const auto source=unit.is_string()&&slot.is_number_integer()?
     unit.get<std::string>()+":"+std::to_string(slot.get<int>()):
     unit.is_null()&&slot.is_null()&&dest.value("head",Json())==head?"external:"+head:"";
    if(!source.empty()){
     loaded={{"state","loaded"},{"source",source},{"identity",identity(actual.value("identity",Json::object()))}};
     if(actual.contains("unload_allowed"))loaded["unload_allowed"]=actual.at("unload_allowed");
     loaded["color_known"]=actual.value("identity",Json::object()).contains("color");
    }
   }
  }
  if(!present&&standalone_records!=screen_helper.end()&&standalone_records->contains(head)){
   const auto&record=standalone_records->at(head);
   if(record.value("evidence","")=="sensor"&&record.value("session","")==out.value("session",""))loaded=record;
  }
  if(present&&loaded.value("state","")!="in_transit"&&presence_records!=screen_helper.end()&&presence_records->contains(head)
     &&presence_records->at(head).value("state","")=="empty")loaded={{"state","empty"},{"evidence","sensor"}};
  auto attachment=screen_helper.value("attachment",Json::object());
  bool active=status.value("toolhead",Json::object()).value("extruder","")==heater;
  active=active&&attachment.value("state","")=="attached"&&attachment.value("head","")==head;
  std::string mounting=(attachment.value("state","")=="attached"&&attachment.value("head","")==head)?"Mounted":attachment.value("state","")=="empty"?"No head mounted":attachment.value("state","")=="attached"&&attachment.value("head","")!=head?"Not mounted":"Attachment unknown";
  out["heads"].push_back({{"id",head},{"name",head_label(unsigned(i))},{"active",active},{"mounting",mounting},{"loaded",loaded}});
  if(subscribed_inventory&&ace.at("loaded").contains(head)){
   const auto& observed=ace.at("loaded").at(head);
   out["heads"].back()["feed"]=observed.value("feed","");
   out["heads"].back()["loaded"]["sensor"]=observed.value("sensor",Json());
   if(observed.contains("source_label"))out["heads"].back()["loaded"]["source_label"]=observed.at("source_label");
  }
  project_head_heat(out["heads"].back(),temp);
  const auto nozzle_config=heater_settings.value(heater,Json::object());
  const auto min_extrude=nozzle_config.value("min_extrude_temp",Json());
  if(min_extrude.is_number()&&min_extrude>=0&&min_extrude<=500)
   out["heads"].back()["min_extrude_temp"]=min_extrude;
  std::string diameter="Unknown";
  if(nozzle_config.contains("nozzle_diameter")&&nozzle_config["nozzle_diameter"].is_number()){
   const double d=nozzle_config["nozzle_diameter"].get<double>();
   if(d>0&&d<=2){diameter=std::to_string(d);while(!diameter.empty()&&diameter.back()=='0')diameter.pop_back();if(diameter.back()=='.')diameter.pop_back();diameter+=" mm";}
  }
  out["heads"].back()["nozzle"]={{"diameter",diameter},{"material","Unknown"}};
  const auto saved_nozzles=screen_helper.value("nozzles",Json::object());
  if(saved_nozzles.contains(head)){
   const auto saved=saved_nozzles.at(head);char mm[24];std::snprintf(mm,sizeof(mm),"%.1f mm",saved.value("diameter",0.0));
   out["heads"].back()["nozzle"]={{"diameter",mm},{"material",saved.value("material","Unknown")},{"saved_diameter",saved.value("diameter",0.0)},{"active_diameter",saved.value("active_diameter",0.0)},{"restart_required",saved.value("restart_required",false)},{"apply_pending",saved.value("apply_pending",false)}};
  }
  auto configured=identities.contains(head)&&identities[head].is_object()?identity(identities[head].value("values",Json::object())):identity(Json());
  if(present&&subscribed_inventory&&settings.contains(head))configured=identity(settings.at(head));
  if(!present){auto settings=screen_helper.value("identities",Json::object());if(settings.contains(head))configured=settings[head];}
  out["sources"].push_back({{"id","external:"+head},{"name",head_label(unsigned(i))},{"kind","external"},{"head",head},{"available",true},{"identity",configured}});
 }
 // Public repair observations are information, not action admission. A head
 // repair must not invent a global hold or block unrelated Take/Dock controls.
 out["filament_repairs"]=Json::array();
 const auto repairs=ace.value("filament_repair",Json::array());
 if(present&&repairs.is_array())for(const auto&repair:repairs){
  if(out["filament_repairs"].size()>=16)break;
  if(!repair.is_object()||!repair.contains("head")||!repair["head"].is_string())continue;
  const auto head=repair["head"].get<std::string>();std::string name;
  for(const auto&h:out["heads"])if(h.at("id")==head)name=h.at("name").get<std::string>();
  if(name.empty())continue;
  const auto reason=repair.value("reason",Json());
  if(!reason.is_string())continue;
  auto detail=reason.get<std::string>();if(detail.empty())detail="Unfinished filament operation.";
  if(detail.size()>240){std::size_t cut=237;while(cut>0&&(static_cast<unsigned char>(detail[cut])&0xc0)==0x80)--cut;detail=detail.substr(0,cut)+"...";}
  const Json notice={{"head",head},{"label",name+" needs attention"},{"reason",detail}};
  if(std::find(out["filament_repairs"].begin(),out["filament_repairs"].end(),notice)==out["filament_repairs"].end())out["filament_repairs"].push_back(notice);
 }
 for(auto it=units.begin();it!=units.end();++it){const auto uid=it.key();std::string name=uid,unit_label;bool connected=false;
  for(const auto&u:ace.value("units",Json::array()))if(u.value("id","")==uid){
   name=u.value("name",uid);unit_label=identity_display_text(u,"label","");
  }
  if(device_units.contains(uid))connected=device_units[uid].value("connected",false);
  Json assignments=Json::object();
  for(auto source=settings.begin();source!=settings.end();++source){auto key=source.key();if(key.compare(0,uid.size()+1,uid+":")!=0)continue;
   const int slot=std::stoi(key.substr(uid.size()+1));std::string head;
   if(subscribed_inventory){
    const auto assigned=physical_assignments.value(key,Json());
    if(assigned.is_string())head=assigned.get<std::string>();
   }else for(const auto&r:routes)if(r.is_object()&&r.contains("unit")&&r["unit"]==uid&&r.value("slot",-1)==slot){if(!head.empty()&&head!=r.value("head","")){head.clear();break;}head=r.value("head","");}
   assignments[key]=head;
   const auto id=subscribed_inventory?identity(source.value()):
    identities.contains(key)&&identities[key].is_object()?identity(identities[key].value("values",Json::object())):identity(Json());
   const auto label=subscribed_inventory?identity_display_text(source.value(),"label",""):"";
   out["sources"].push_back({{"id",key},{"unit",uid},{"slot",slot},{"name",label.empty()?"Slot "+std::to_string(slot+1):label},{"head",head},{"kind","ace"},{"available",connected&&!head.empty()},{"identity",id}});
   if(!label.empty())out["sources"].back()["label"]=label;
   out["sources"].back()["color_known"]=subscribed_inventory?source.value().contains("color"):identities.contains(key)&&identities[key].is_object()&&identities[key].value("values",Json::object()).contains("color");
   if(subscribed_inventory){
    const auto present=source.value().value("present",Json());
    if(present.is_boolean())out["sources"].back()["present"]=present;
    // openACE feature slot_position: only "hub" is shown; any other value is rest.
    if(ace.value("slot_position",false)&&source.value().value("position",Json())==Json("hub"))out["sources"].back()["at_hub"]=true;
   }
  }
  out["units"].push_back({{"id",uid},{"name",name},{"connected",connected},{"assignments",assignments},
   {"accepted_identity",it.value().value("accepted_identity",Json())},{"observed_identity",it.value().value("observed_identity",Json())},
   {"accept_context",it.value().value("accept_context",Json())}});
  if(!unit_label.empty())out["units"].back()["label"]=unit_label;
 }
 // Standalone preview selects physical destinations for a new per-print map.
 // The prior vendor map is an admission expectation, not a list of available
 // heads. openACE still supplies authoritative virtual tool routes.
 Json tool_routes=present?ace.value("active_tool_map",routes):routes;
 if(!present){
  tool_routes=Json::object();
  for(const auto&h:out["heads"]){auto head=h.at("id").get<std::string>();
   out["routes"].push_back({{"id","head:"+head},{"kind","physical"},{"source","external:"+head},{"head",head},{"label",h.at("name").get<std::string>()+" · External"},{"eligible",screen_helper.contains("filament_loaded")&&h.value("loaded",Json::object()).value("state","")=="loaded"},{"reason",h.value("loaded",Json::object()).value("state","")=="loaded"?"":"Load filament before selecting this head."},{"sliced_rows",Json::array()}});
   const auto&helper=screen_helper;
   if(helper.value("print_material_confirmation_protocol",0)==1){
    auto loaded=h.value("loaded",Json::object());const bool sensor=loaded.value("sensor_present",loaded.value("evidence","")=="sensor"&&loaded.value("state","")=="loaded");
    out["routes"].back()["eligible"]=sensor;out["routes"].back()["material_confirmation_required"]=loaded.value("state","")!="loaded";
    out["routes"].back()["reason"]=sensor?"":"Filament sensor does not confirm loaded filament.";
   }
  }
 }
 if(tool_routes.is_object())for(auto it=tool_routes.begin();it!=tool_routes.end();++it){
  auto tool=it.key();if(tool.empty()||tool.size()>2||tool.find_first_not_of("0123456789")!=std::string::npos)continue;
  int number=std::stoi(tool);if(number>31||std::to_string(number)!=tool)continue;
  const auto&route=it.value();if(!route.is_object()||!route.contains("head")||!route["head"].is_string())continue;
  auto head=route["head"].get<std::string>();std::string source="external:"+head,label="Tool T"+tool;
  if(route.contains("unit")&&!route["unit"].is_null()){
   if(!route["unit"].is_string()||!route.contains("slot")||!route["slot"].is_number_integer())continue;
   int slot=route["slot"].get<int>();if(slot<0||slot>3)continue;
   auto uid=route["unit"].get<std::string>();source=uid+":"+std::to_string(slot);std::string name=uid;
   for(const auto&u:out["units"])if(u.value("id","")==uid)name=ace_unit_title(u,uid);
   std::string slot_name="Slot "+std::to_string(slot+1);
   for(const auto&candidate:out["sources"])if(candidate.value("id","")==source)
    slot_name=identity_display_text(candidate,"label",slot_name);
   label+=" · "+name+" · "+slot_name;
  }
  bool installed=false;for(const auto&h:out["heads"])if(h.value("id","")==head){installed=true;label+=" · "+h.value("name",head);}
  if(!installed)continue;
  bool available=false;for(const auto&s:out["sources"])if(s.value("id","")==source&&s.value("head","")==head)available=s.value("available",false);
  auto blocked=ace.value("blocked_tools",Json::object());std::string reason=available?"":"Source is disconnected or unassigned";
  if(present&&blocked.contains(tool)){available=false;reason=blocked[tool].is_string()?blocked[tool].get<std::string>():"Tool is blocked";}
  out["routes"].push_back({{"id","T"+tool},{"tool",number},{"source",source},{"head",head},{"label",label},{"eligible",available},{"reason",reason},{"sliced_rows",Json::array()}});
 }
 int next=0;for(const auto&c:management.value("add_candidates",Json::array())){
  while(units.contains("ace"+std::to_string(next))){++next;}
  auto name="ace"+std::to_string(next++);
  auto serial=c.contains("usb_serial")&&c["usb_serial"].is_string()?c["usb_serial"].get<std::string>():"";auto path=c.contains("usb_path")&&c["usb_path"].is_string()?c["usb_path"].get<std::string>():"";
  std::string device=serial.empty()?(path.empty()?"Device identity unavailable":"USB path: "+path):"USB serial: "+serial+(path.empty()?"":" · "+path);
  out["candidates"].push_back({{"id",c.value("expect_context","")},{"name",name},{"device_label",device},{"logical_name",name},{"context",c.value("expect_context","")}});
 }
 out["saved_print_offer"]=screen_helper.value("saved_print_offer",Json::object());
 if(!present){
  const auto&helper=screen_helper;
  for(const auto*key:{"print_sequence_protocol","print_request_sequence","print_material_confirmation_protocol"})out[key]=helper.value(key,0LL);
  out["print_start_protocol"]=helper.value("print_start_protocol",0);out["print_submission"]=helper.value("print_submission",Json::object());
  out["physical_mapping"]=Json::array();auto saved=status.value("save_variables",Json::object()).value("variables",Json::object());for(int i=0;i<4;++i)out["physical_mapping"].push_back(saved.value("box_modify_t"+std::to_string(i),Json()));
  if(helper.contains("physical_mapping"))out["physical_mapping"]=helper["physical_mapping"];
  out["identity_revision"]=screen_helper.value("identity_revision","");
  out["filament_recipe_write_protocol"]=helper.value("filament_recipe_write_protocol",Json());
  out["filament_details_protocol"]=helper.value("filament_details_protocol",0);
  out["filament_details_ready"]=helper.value("filament_details_ready",false);
  out["filament_recipe_write"]=helper.value("filament_recipe_write",Json::object());
  out["paused_filament"]=helper.value("paused_filament",Json::object());
  out["resume_progress"]=helper.value("resume_progress",Json::object());
  out["paused_toolhead_actions"]=helper.value("paused_toolhead_actions",Json::object());
 }
  out["heater_limits"]=Json::object();
  const auto&config=heater_settings;
  for(const auto&h:out["heads"]){auto head=h.at("id").get<std::string>();int i=head[1]-'0';auto heater=i?"extruder"+std::to_string(i):"extruder";
   if(config.contains(heater)){const auto&c=config[heater];if(c.contains("min_temp")&&c["min_temp"].is_number()&&c.contains("max_temp")&&c["max_temp"].is_number()&&c["max_temp"].get<double>()>c["min_temp"].get<double>())out["heater_limits"][head]={{"min",c["min_temp"]},{"max",c["max_temp"]}};}
  }
 // The public owner operation is nullable evidence, not a WM receipt with
 // a state member. Preserve it separately and normalize only its busy/idle
 // meaning for maintenance admission. Missing evidence must not imply idle.
 out["operation"]=Json::object();
 if(present){
  out["operation"]={{"state",!ace.contains("operation")?"unknown":ace["operation"].is_null()?"idle":"running"},
                    {"owner_detail",ace.value("operation",Json())}};
 }
 if(present){
  if(status.contains("openace_editor"))out["openace_editor"]=status.at("openace_editor");
  if(status.contains("openace_progress"))out["openace_progress"]=status.at("openace_progress");
  const auto ace_job=ace.find("job");
  if(state=="paused"&&ace_job!=ace.end()&&ace_job->is_object()){
   const auto resuming=ace_job->value("resuming",Json());
   if(resuming=="filament"||resuming=="printer")out["openace_resuming"]=resuming;
  }
  if(ace.contains("retired_warnings"))out["retired_warnings"]=ace["retired_warnings"];
  if(ace.contains("hub_search"))out["hub_search"]=ace.at("hub_search");
  if(ace.contains("general_attention"))out["openace_attention"]=ace.at("general_attention");
  const auto notice=ace.find("attention");
  if(notice!=ace.end()&&notice->is_object()&&notice->value("message",Json()).is_string())
   out["openace_attention_message"]=notice->at("message");
  if(state=="printing"&&notice!=ace.end()&&notice->is_object()&&
     notice->value("code",Json())==Json("runout_pending")){
   const auto message=notice->value("message",Json());
   const auto head=notice->value("head",Json());
   if(message.is_string())out["openace_print_notice"]=message;
   if(head.is_string())out["openace_print_notice_head"]=head;
  }
  if(state=="paused"&&notice!=ace.end()&&notice->is_object()&&
     notice->value("code",Json()).is_string()&&!notice->at("code").get_ref<const std::string&>().empty())
   out["openace_pause_attention"]=*notice;
  out["openace_editor_supported"]=status.value("openace_editor_supported",false);
  const auto editor_revision=status.value("openace_editor_revision",Json());
  if(editor_revision.is_number_integer())out["openace_editor_revision"]=editor_revision;
  const auto count=status.value("openace_unclaimed_candidates",Json());
  if(count.is_number_integer()&&count>=Json(0))out["openace_adoption_available"]=count>Json(0);
 }
 const bool openace_operation_idle=ace.contains("operation")&&ace["operation"].is_null();
 out["heater_manual_ready"]=!present||(openace_operation_idle&&(state=="idle"||state=="complete"));
 out["heater_manual_during_print"]=present&&openace_operation_idle&&(state=="printing"||state=="paused");
 out["openace_busy"]=present&&ace.contains("operation")&&!ace["operation"].is_null();
 out["capabilities"]={{"confirm_filament",!present&&screen_helper.value("filament_check_protocol",0)==1},{"step",screen_helper.value("extruder_service_protocol",0)==1&&screen_helper.value("extruder_service_ready",false)&&!screen_helper.value("session_id","").empty()},{"temperature",!out.value("heater_limits",Json::object()).empty()},{"save_identity",present?(wmp_openace::management_capability(management,"version")&&wmp_openace::management_capability(management,"identity_settings")):screen_helper.value("identity_writable",false)},{"save_unit",present&&wmp_openace::management_capability(management,"version")},{"adopt",present&&wmp_openace::management_capability(management,"version")&&wmp_openace::management_capability(management,"unit_add_expect_context")}};
 if(present&&status.contains("openace_editor")){
  const auto&editor=status.at("openace_editor");
  const bool write_fence=editor.value("write_fence",Json())==Json(1);
  out["tool_map_capacity"]=editor.value("max_virtual_tools",Json());
  out["capabilities"]["save_identity"]=write_fence;
  out["capabilities"]["save_unit"]=write_fence;
  out["capabilities"]["adopt"]=write_fence;
  if(write_fence)for(const auto&candidate:editor.at("candidates")){
   if(!candidate.is_object()||!candidate.value("claimed_by",Json()).is_null())continue;
   const auto device=candidate.value("device","");
   const auto serial=candidate.value("usb_serial",Json()), path=candidate.value("usb_path",Json());
   if(device.empty()||(!serial.is_string()&&!path.is_string()))continue;
   while(units.contains("ace"+std::to_string(next)))++next;
   const auto id="ace"+std::to_string(next++);
   const auto label=serial.is_string()?"USB serial: "+serial.get<std::string>():"USB path: "+path.get<std::string>();
   out["candidates"].push_back({{"id",device},{"name",id},{"logical_name",id},{"device_label",label},{"context",device},{"usb_serial",serial},{"usb_path",path}});
   const auto slots=candidate.value("slots",Json());
   if(slots.is_number_integer()&&slots>=Json(1)&&slots<=Json(4))
    out["candidates"].back()["slots"]=slots;
   const auto unit_label=identity_display_text(candidate,"label","");
   if(!unit_label.empty()){
    out["candidates"].back()["name"]="ACE "+unit_label;
    out["candidates"].back()["unit_letter"]=unit_label;
   }
  }
  for(auto&source:out["sources"]){
   Json address;
   if(source.value("kind","")=="ace")address={{"unit",source.at("unit")},{"slot",source.at("slot")}};
   else address={{"head",source.at("head")}};
   try{
    auto row=wmp_openace::editor_filament(editor,address);
    if(!row.is_object())continue;
    row["nozzle_temp"]=row.value("temp",0);
    const bool last_used=address.contains("unit")&&source.value("present",Json())==Json(false)&&
     wmp_openace::editor_slot(editor,address).value("last_known",Json())==Json(true);
    source[last_used?"last_used_identity":"identity"]=identity(row);
   }catch(const Json::exception&){}catch(const std::runtime_error&){}
  }
 }
 out["capabilities"]["adopt_atomic"]=present&&ace.value("adopt_unit",false)&&status.contains("openace_editor")&&
  screen_helper.value("tool_map_protocol",0)==1&&screen_helper.value("atomic_adoption_available",false)&&
  !screen_helper.value("session_id","").empty();
 out["capabilities"]["remove_unit"]=present&&ace.value("unit_remove_unmap",Json())==Json(true);
 out["slot_assignment_api"]=status.value("openace_editor",Json::object()).value("slot_assign",Json())==Json(1);
 out["capabilities"]["save_assignments"]=present&&screen_helper.value("tool_map_protocol",0)==1&&(out.at("slot_assignment_api").get<bool>()?screen_helper.value("slot_assignment_available",false):screen_helper.value("tool_map_available",false))&&!screen_helper.value("session_id","").empty()&&
  (!status.value("openace_editor_supported",false)||(status.contains("openace_editor")&&
   status.at("openace_editor").value("tool_maps",Json())==Json(1)&&out["tool_map_capacity"].is_number_integer()));
 out["revision"]=revision(Json{{"owner",out["owner"]},{"session",out["session"]},{"ace_config_revision",out.value("ace_config_revision",Json())},{"print_helper_session",out.value("print_helper_session",Json())},{"identities",identities},{"units",units},{"routes",routes},{"sources",settings},{"heater_limits",out.value("heater_limits",Json::object())},{"identity_revision",out.value("identity_revision","")},{"route_choices",out["routes"]},{"physical_mapping",out.value("physical_mapping",Json::array())},{"paused_filament",out.value("paused_filament",Json::object())}});
 {const auto&helper=screen_helper;bool supported=helper.value(present?"openace_unload_protocol":"filament_sequence_protocol",0)==1;
  const bool coordinated=present&&helper.value("filament_service_protocol",0)==1&&!helper.value("session_id","").empty();
  out["capabilities"]["load"]=present?(coordinated||helper.value("openace_load_protocol",0)==1):supported;out["capabilities"]["unload"]=coordinated||supported;
  out["filament_operation"]=helper.value("filament_operation",Json::object());out["procedures"]=Json::array();
  // openACE's live result for the same operation wins over a WM record that
  // has not caught up: once openACE reports it ended, nothing waits on it.
  {
   auto&operation=out["filament_operation"];
   const auto progress=out.value("openace_progress",Json::object());
   const auto ace_op=progress.is_object()?progress.value("operation",Json()):Json();
   const auto state=operation.is_object()?operation.value("state",""):std::string();
   if((state=="running"||state=="pending")&&ace_op.is_object()&&!operation.value("id","").empty()&&
      ace_op.value("id","")==operation.value("id","")&&ace_op.value("result",Json()).is_string()){
    const auto result=ace_op.at("result").get<std::string>();
    operation["state"]=result=="complete"?"complete":"failed";
    operation.erase("cancel_requested");
    if(result!="complete")operation["message"]=result=="stopped"?"Stopped.":operation_display_text(ace_op,"message","The filament change ended.");
   }
  }
  out["procedure_errors"]=helper.value("filament_procedure_errors",Json::object());
  if(!present)out["filament_position"]=helper.value("filament_position",Json::object());
  if(supported||out["capabilities"]["load"].get<bool>())for(const auto&p:helper.value("filament_procedures",Json::array())){
   Json plan={{"revision",out["revision"]}};for(const auto&key:{"head","action","source"})plan[key]=p.at(key);
   plan["description"]=present?p.at("description"):p.contains("description")&&p["description"].is_string()?p["description"]:Json("");
   if(p.value("paused_direct",false))plan["paused_direct"]=true;
   if(p.contains("temperature_description")&&p["temperature_description"].is_string())plan["temperature_description"]=p["temperature_description"];
   if(p.contains("target")&&p["target"].is_number())plan["target_temperature"]=p["target"].dump();
   if(p.contains("transition_note")&&p["transition_note"].is_string())plan["transition_note"]=p["transition_note"];
   out["procedures"].push_back(plan);
  }
 }
 if(present){
  const auto recovery=screen_helper.value("recovery_attempt",Json::object());
  if(recovery.value("retry_saved_tool",false)){
   out["recovery_tool_retry"]={{"message",recovery.value("continuation",Json::object()).value("error","")}};
  }
 }
 out["identification"]=recovery_status.value("identification",Json::object());
 // Maintenance/restart must not discard unresolved cancellation or recovery
 // merely because print_stats already reports idle/cancelled.
 {
  const auto&helper=screen_helper;
  out["recovery_restore_error"]=operation_display_text(helper,"recovery_restore_error","");
  bool held=filament_service_blocked(out);
  for(const auto*key:{"print_cancel","recovery_attempt"}){
   const auto record=helper.value(key,Json::object());
   if(!record.is_object()||!record.contains("state")||!record["state"].is_string())continue;
   if(present&&(std::string(key)!="recovery_attempt"||record.value("owner",Json())!="openace"))continue;
   const auto state=record["state"].get<std::string>();
   if(state=="pending"||state=="running"||state=="stopping")held=true;
  }
  out["managed_operation_hold"]=held;
 }
 const auto attempt_protocol=recovery_status.value("calibration_attempt_protocol",Json());
 out["calibration_attempt_protocol"]=attempt_protocol.is_number_integer()&&attempt_protocol==1?1:0;
 const auto checkpoint_protocol=recovery_status.value("calibration_checkpoint_protocol",Json());
 out["calibration_checkpoint_protocol"]=checkpoint_protocol.is_number_integer()&&checkpoint_protocol==1?1:0;
 const auto raw_home_protocol=recovery_status.value("homing_raw_protocol",Json());
 out["homing_raw_protocol"]=raw_home_protocol.is_number_integer()&&raw_home_protocol==1?1:0;
 out["platform_stall_recovery_pending"]=recovery_status.value("platform_stall_recovery_pending",false);
 out["bed_clearance_protocol"]=recovery_status.value("bed_clearance_protocol",0);
 out["z_reference_valid"]=recovery_status.value("z_reference_valid",false);
 out["bed_clearance"]=recovery_status.value("bed_clearance",Json::object());
 out["bed_raise_available"]=recovery_status.value("bed_raise_available",Json())==Json(true);
 out["bed_mesh_discard_available"]=recovery_status.value("bed_mesh_discard_available",Json())==Json(true);
 const auto home_protocol=recovery_status.value("homing_operation_protocol",Json());
 out["homing_operation_protocol"]=home_protocol.is_number_integer()&&home_protocol==1?1:0;
 const auto cancel_protocol=recovery_status.value("calibration_cancel_protocol",Json());
 out["calibration_cancel_protocol"]=cancel_protocol.is_number_integer()&&cancel_protocol==2?2:0;
 out["calibration_attempt"]=calibration_attempt_result(recovery_status.value("calibration_attempt",Json()));
 out["calibration_save_result"]=calibration_save_result(recovery_status.value("calibration_save_result",Json()));
 out["calibration_checkpoint"]=recovery_status.value("calibration_checkpoint","");
 out["bed_level"]=recovery_status.value("bed_level",Json::object());
 out["calibration_session"]=recovery_status.value("calibration_session","");
 out["calibration_failed"]=present?recovery_status.value("calibration_failed",""):operation_display_text(recovery_status,"calibration_failed","");
 out["calibration_active"]=recovery_status.value("calibration_active",false);
 out["calibration_pending"]=calibration_pending_sections(status.value("configfile",Json::object()));
 const auto xy_probe=recovery_status.value("xy_probe_height",Json());
 if(xy_probe.is_object()&&xy_probe.value("base_mm",Json()).is_number())out["xy_probe_height"]=xy_probe["base_mm"];
 out["nozzle_scrub"]=nozzle_scrub_status(recovery_status.value("nozzle_scrub",Json()));
 out["calibration_progress"]=calibration_progress_status(recovery_status.value("calibration_progress",Json()));
 out["nozzle_touch"]=nozzle_touch_status(recovery_status.value("nozzle_touch",Json()));
 // Open doors (case_light_doors); -1 while Klipper is not ready.
 out["doors"]=printer_state=="ready"?case_light_doors(status):-1;
 const auto probe=recovery_status.value("probe_editor",Json::object());
 const auto probe_owner=out.value("owner","");
 out["probe_editor"]=probe_editor_status(probe,out["calibration_session"].get<std::string>(),
  probe_owner=="standalone"||(probe_owner=="openace"&&probe.is_object()&&probe.value("openace_supported",false)));
 if(probe_owner=="openace"&&out["probe_editor"].value("available",false))
  out["probe_editor"]["openace_supported"]=true;
 out["attachment"]=screen_helper.value("attachment",Json::object());
 out["toolhead_operation"]=screen_helper.value("toolhead_operation",Json::object());
 out["toolchange_pause"]=screen_helper.value("toolchange_pause",Json::object());
 out["capabilities"]["profile_import"]=false; // Deferred from this release.
 out["profile_import"]=screen_helper.value("profile_import",Json::object());
 out["nozzle_settings"]=screen_helper.value("nozzles",Json::object());
 out["filament_recovery_protocol"]=screen_helper.value("filament_recovery_protocol",0);
 out["filament_runout_protocol"]=screen_helper.value("filament_runout_protocol",0);
 out["toolhead_recovery_protocol"]=screen_helper.value("toolhead_recovery_protocol",0);
 out["filament_cancel_protocol"]=screen_helper.value("filament_cancel_protocol",0);
 out["toolhead_cancel_protocol"]=screen_helper.value("toolhead_cancel_protocol",0);
 out["nozzle_revision"]=screen_helper.value("nozzle_revision","");
 out["nozzle_save"]=screen_helper.value("nozzle_save",Json::object());
 out["capabilities"]["accept_replacement"]=present&&
  ((status.contains("openace_editor")&&status.at("openace_editor").value("write_fence",Json())==Json(1))||
   (wmp_openace::management_capability(management,"version")&&wmp_openace::management_capability(management,"unit_accept_expect_context")));
 out["capabilities"]["toolhead_action"]=(!present||screen_helper.value("toolhead_service_available",false))&&screen_helper.value("toolhead_action_protocol",0)==1;
 out["toolhead_paused_available"]=present&&screen_helper.value("toolhead_paused_available",false);
 out["nozzle_session"]=screen_helper.value("session_id","");
 out["capabilities"]["save_nozzle"]=screen_helper.value("nozzle_settings_protocol",0)==1&&(!present||(screen_helper.value("nozzle_edit_ready",false)&&!out.value("nozzle_session","").empty()));
 out["toolhead_cancel_protocol"]=screen_helper.value("toolhead_cancel_protocol",0);
 out["filament_catalogue"]=Json::array(); // Preserve stored catalogues, hide import UI for now.
 // Built-in choices plus existing identities, without requiring profile imports.
 out["brands"]=filament_brands(out["sources"]);
 out["materials"]=Json::array({"PLA","PLA Silk","ABS","PETG","PLA Matte","PLA Metal","ABS Matte","PETG Matte","PVA","TPE","Marble","HIPS","TPU","PET","Wood","ASA","PA","PC","PCTG","PA6","PA12","PP"});
 for(const auto&name:screen_helper.value("filament_materials",Json::array()))
  if(name.is_string()&&std::find(out["materials"].begin(),out["materials"].end(),name)==out["materials"].end())out["materials"].push_back(name);
 if(!present){
  // Labels are not command evidence. Keep receipt identity/state untouched and
  // localize malformed diagnostic text to the affected operation's display.
  for(const auto*key:{"filament_operation","toolhead_operation","nozzle_save","profile_import"}){
   auto&record=out[key];
   if(record.is_object()&&record.contains("message")&&!record["message"].is_string())
    record["message"]=std::string(key)+" message text unavailable.";
  }
  auto&submission=out["print_submission"];
  if(submission.is_object()&&submission.contains("error")&&!submission["error"].is_string())
   submission["error"]="Print submission error text unavailable.";
 }
 out["identity_edit_note"]=present?"Existing openACE profile brand and colour can be edited. Material changes need profile temperature support.":"Source settings only; editing does not change the filament already loaded.";
 return out;
}
}}
