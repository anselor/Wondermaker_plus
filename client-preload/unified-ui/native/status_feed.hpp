// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "loopback_websocket.hpp"
#include "status_subscription.hpp"
namespace wmp_ui { namespace native {
// The only recurring status transport owned by the new WM+ screen. Commands
// and explicit metadata/review reads remain on their existing one-shot ports.
class MoonrakerStatusFeed {
 LoopbackWebSocket socket_;StatusSubscription view_;Json selection_,discovered_objects_;std::uint64_t epoch_=0;
 std::int64_t retry_at_=0,initial_at_=-1;unsigned failures_=0;bool files_changed_=false;
 static bool has(const Json&objects,const char*key){return std::find(objects.begin(),objects.end(),key)!=objects.end();}
 static void require(bool ok){if(!ok)throw std::runtime_error("Invalid Moonraker subscription reply");}
 static double eventtime(const Json&value){require(value.is_number());auto result=value.get<double>();require(std::isfinite(result)&&result>=0);return result;}
 // The legacy object still arrives whole. Keep only connection state in
 // the retained view so diagnostics and counters cannot dirty the screen.
 static void project_legacy_devices(Json&status){
  if(!status.contains("openace")||!status.at("openace").contains("devices"))return;
  auto&devices=status["openace"]["devices"];
  if(devices.is_null())return;
  require(devices.is_object());
  const auto units=devices.find("units");
  auto connected=Json::object();
  if(units!=devices.end()){
   require(units->is_object());
   for(auto unit=units->begin();unit!=units->end();++unit)
    connected[unit.key()]={{"connected",unit.value().value("connected",false)}};
  }
  devices={{"units",std::move(connected)}};
 }
 // Legacy inventory carries spool details used outside the screen. Retain
 // only the identity fields read by the slot-card projection.
 static void project_legacy_inventory(Json&status){
  const auto openace=status.find("openace");
  if(openace==status.end())return;
  const auto inventory=openace->find("inventory");
  if(inventory==openace->end()||inventory->is_null())return;
  require(inventory->is_object());
  for(auto&row:*inventory){
   if(!row.is_object())continue;
   Json identity=Json::object();
   for(const auto*name:{"vendor","material","color","color_rgba","transparent","nozzle_temp","nozzle_temp_min","nozzle_temp_max"}){
    const auto field=row.find(name);
    if(field!=row.end())identity[name]=std::move(*field);
   }
   row=std::move(identity);
  }
 }
 void message(const std::string&text,std::int64_t received){
  require(text.size()<=262144);auto reply=Json::parse(text);require(reply.is_object()&&reply.value("jsonrpc",Json())==Json("2.0"));
  if(reply.contains("id")){
   require(reply.at("id")==Json(1)&&!reply.contains("error")&&reply.contains("result")&&!view_.bound());
   const auto&result=reply.at("result");require(result.is_object());
   auto initial=result.at("status");
   require(initial.is_object()&&initial.size()==selection_.size());
   for(auto object=selection_.begin();object!=selection_.end();++object){
    require(initial.contains(object.key())&&initial.at(object.key()).is_object());
    auto&values=initial.at(object.key());
    for(const auto&field:object.value()){
     const auto key=field.get<std::string>();
     if(values.contains(key))continue;
     // Moonraker may omit unsupported null fields from the initial legacy
     // snapshot. Keep their subscription slots for later additions.
     require(object.key()=="openace"&&key!="session_id");
     values[key]=nullptr;
    }
   }
   project_legacy_devices(initial);
   project_legacy_inventory(initial);
   require(view_.full(epoch_,initial,eventtime(result.at("eventtime")),received));
   return;
  }
  const auto method=reply.value("method",Json());require(method.is_string());
  if(method=="notify_status_update"){
   auto&params=reply.at("params");require(params.is_array()&&params.size()==2);
   project_legacy_devices(params[0]);
   project_legacy_inventory(params[0]);
   require(view_.delta(epoch_,params[0],eventtime(params[1]),received));
  }else if(method=="notify_klippy_disconnected"||method=="notify_klippy_shutdown"||method=="notify_klippy_ready"){
   throw std::runtime_error("Klipper subscription lifetime changed");
  }else if(method=="notify_metadata_update"||method=="notify_filelist_changed")files_changed_=true;
  // Other Moonraker broadcasts (logs/process statistics) are not screen state.
 }
public:
 explicit MoonrakerStatusFeed(std::uint16_t port=7125):socket_(port){}
 static bool supported(const Json&objects){
  return objects.is_array()&&has(objects,"wmp_screen");
 }
 static Json selection(const Json&objects){
  require(supported(objects));Json selected={{"wmp_screen",nullptr}};
  for(const auto*name:{"webhooks","print_stats","toolhead","virtual_sdcard","pause_resume"})if(has(objects,name)){
   if(std::string(name)=="webhooks")selected[name]=Json::array({"state"});
   else if(std::string(name)=="print_stats")selected[name]=Json::array({"state","filename"});
   else if(std::string(name)=="toolhead")selected[name]=Json::array({"extruder"});
   else if(std::string(name)=="virtual_sdcard")selected[name]=Json::array({"is_active","file_path"});
   else selected[name]=Json::array({"is_paused"});
  }
  for(const auto*name:{"extruder","extruder1","extruder2","extruder3"})if(has(objects,name))selected[name]=Json::array({"temperature","target","can_extrude"});
  if(has(objects,"configfile"))selected["configfile"]=Json::array({"save_config_pending","save_config_pending_items"});
  if(has(objects,"openace")){
   if(has(objects,"openace_ui")){
    selected["openace_ui"]=nullptr;
    if(has(objects,"openace_progress"))selected["openace_progress"]=nullptr;
    if(has(objects,"openace_dryer"))selected["openace_dryer"]=nullptr;
   }
   else if(has(objects,"openace_live")&&has(objects,"openace_material_state")){
    selected["openace_live"]=nullptr;selected["openace_material_state"]=nullptr;
   }else{
    selected["openace"]=Json::array({"session_id","management","heads","units","default_tool_map","inventory","loaded",
     "devices","filament_repair","blocked_tools","hub_search","operation","config_revision","job",
     "material_change_prompt","manual_flow","unit_settings","identity_persistence","capabilities"});
   }
  }
  return selected;
 }
 bool step(const Json&objects,std::int64_t now){
  try{
   if(discovered_objects_!=objects){
    auto wanted=selection(objects);
    if(wanted!=selection_){
     disconnect();
     selection_=std::move(wanted);
     retry_at_=0;
     failures_=0;
    }
    discovered_objects_=objects;
   }
   if(!socket_.connected()){
    if(now<retry_at_)return false;
    view_.connect(++epoch_,selection_.contains("openace_live"));socket_.connect();socket_.subscribe(selection_);initial_at_=LoopbackWebSocket::now_ms();
   }
   for(const auto&text:socket_.receive())message(text,LoopbackWebSocket::now_ms());
   const auto last_status=view_.bound()?view_.received_at():initial_at_;
   if(LoopbackWebSocket::now_ms()-last_status>2000)
    throw std::runtime_error(view_.bound()?"Status subscription stopped delivering":"Initial subscription response expired");
   if(view_.bound())failures_=0;
   return view_.bound();
  }catch(...){
   disconnect();failures_=std::min(failures_+1,4u);retry_at_=LoopbackWebSocket::now_ms()+std::min(500u<<failures_,5000u);throw;
  }
 }
 void disconnect(){socket_.disconnect();view_.disconnected();initial_at_=-1;}
 const StatusSubscription&view()const{return view_;}
 bool take_dirty(){return view_.take_dirty();}
 bool take_files_changed(){const auto changed=files_changed_;files_changed_=false;return changed;}
};
}}
