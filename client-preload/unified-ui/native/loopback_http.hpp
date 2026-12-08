// SPDX-License-Identifier: GPL-3.0-or-later
// Native unified transport, derived from the frozen V14 bounded loopback transport.
#pragma once
#include "../../openace-compat/screen1113/source/client/loopback_transport.hpp"
#include "status_query.hpp"
#include "material_poll.hpp"
#include <set>
namespace wmp_openace {
// Unified path policy over the shared loopback transport. GET requests use
// timeout_ms; POST requests have a 15 s deadline.
class UnifiedLoopbackHttp : public HttpPort, protected LoopbackTransport {
public:
// Stock Klipper schedules object replies on a 250 ms timer. Field diagnostics
 // show valid replies approaching one second and repeated one-second timeouts.
 // Allow scheduling margin while retaining a bounded
 // request and the runtime's independent two-second freshness gate.
 explicit UnifiedLoopbackHttp(std::uint16_t port=7125,unsigned timeout_ms=1500):LoopbackTransport(port,timeout_ms,15000){
  if(!port||!timeout_ms||timeout_ms>2000)throw std::runtime_error("invalid local HTTP bound");
 }
 std::string get(const std::string&path)override {
  if(!allowed_query(path))throw std::runtime_error("unsupported UI query");
  return request("GET",path,"");
 }
 std::string post(const std::string&path,const std::string&body)override {
  const bool recovery_review=path=="/printer/wmp/recovery/review"||path=="/printer/wmp/recovery/resolve_review"||path=="/printer/wmp/recovery/retire_review"||path=="/printer/wmp/recovery/retire_result", recovery_stop=path=="/printer/wmp/recovery/stop";
  const bool print_cancel=path=="/printer/wmp/print/cancel_review"||path=="/printer/wmp/print/cancel"||path=="/printer/wmp/print/cancel_resolve_review";
  const bool clear_cancelled=path=="/printer/wmp/print/clear_cancelled";
  const bool bed_clearance_stop=path=="/printer/wmp/bed_clearance/stop";
  const bool probe_stop=path=="/printer/wmp/probe_editor/stop"||path=="/printer/wmp/calibration/cancel"||path=="/printer/wmp/identification/cancel";
  const bool manual_control=path=="/printer/wmp/extruder/refresh"||path=="/printer/wmp/extruder/cancel"||path=="/printer/wmp/toolhead/cancel";
  if(path=="/printer/openace/abort"){
   if(body.size()>512)throw std::runtime_error("ACE interruption request too large");
   const auto params=json::parse(body);
   const auto id=params.value("id","");
   const auto reason=params.value("reason","");
   const auto intent=params.value("intent","");
   const bool pause=params.size()==3&&intent=="pause"&&reason=="Paused during filament change";
   const bool stop=reason=="Stopped from the printer screen"&&
    ((params.size()==3&&intent=="stop")||(params.size()==2&&!params.contains("intent")));
   if((!pause&&!stop)||id.empty()||id.size()>96||
      id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)
    throw std::runtime_error("invalid ACE interruption request");
   return request("POST",path,body);
  }
  if(path=="/printer/wmp/attention/ack"){
   if(body!="{}")throw std::runtime_error("Invalid attention ack request");
   return request("POST",path,body);
  }
  if(path=="/printer/wmp/bed_clearance/stop"){
   if(body.size()>256)throw std::runtime_error("Bed clearance stop request too large");
   // Klipper ignores the body; it must still be a JSON object.
   if(!json::parse(body).is_object())throw std::runtime_error("Invalid bed clearance stop request");
   return request("POST",path,body);
  }
  const bool dryer_control=path=="/printer/wmp/dryer/start"||path=="/printer/wmp/dryer/stop";
  const std::set<std::string>filament_routes={"/printer/wmp/filament_service/review","/printer/wmp/filament_service/submit","/printer/wmp/filament_service/refresh","/printer/wmp/filament_service/cancel","/printer/wmp/filament_service/continue"};
  const bool filament_service=filament_routes.count(path)!=0;
  if(path!="/printer/gcode/script"&&path!="/printer/wmp/filament/cancel"&&!recovery_review&&!recovery_stop&&!print_cancel&&!clear_cancelled&&!probe_stop&&!bed_clearance_stop&&!filament_service&&!manual_control&&!dryer_control)throw std::runtime_error("unsupported UI command");
  if(body.size()>(path=="/printer/gcode/script"?66048u:(print_cancel||filament_service)?32768u:recovery_review?16384u:2048u))throw std::runtime_error("UI command too large");
  if(path=="/printer/gcode/script"){
   // Vendor Moonraker copies multiline Klipper errors into the HTTP reason
   // phrase on the REST route. Tornado rejects that header and drops the reply.
   // JSON-RPC keeps errors in the body. Send once; never fall back/retry REST.
   auto params=json::parse(body);
   if(!params.is_object()||params.size()!=1||!params.contains("script")||!params["script"].is_string())throw std::runtime_error("invalid UI command body");
   if(body.size()>2048){
    if(!bounded_large_script(params.at("script").get<std::string>()))throw std::runtime_error("Invalid large UI command encoding");
   }
   auto wire=json{{"jsonrpc","2.0"},{"method","printer.gcode.script"},{"params",params},{"id",1}};
   auto result=request("POST","/server/jsonrpc",wire.dump());
   if(!ScreenModel::acceptable_payload(result))throw std::runtime_error("bounded RPC reply required");
   auto reply=json::parse(result);
   if(!reply.is_object()||reply.value("jsonrpc",std::string())!="2.0"||!reply.contains("id")||!reply["id"].is_number_integer()||reply["id"]!=1||reply.contains("result")==reply.contains("error"))throw std::runtime_error("invalid command RPC reply");
   if(reply.contains("error")){
    auto error=reply["error"];
    if(!error.is_object()||!error.contains("code")||!error["code"].is_number_integer()||!error.contains("message")||!error["message"].is_string())throw std::runtime_error("invalid command RPC error");
    return json{{"error",error}}.dump();
   }
   return json{{"result",reply["result"]}}.dump();
  }
  return request("POST",path,body);
 }
static bool bounded_large_script(const std::string&script){
 std::size_t at=0,limit=0;
 for(const auto*prefix:{"WMP_RECOVERY_CONTINUE REQUEST=","WMP_RETIRE_RECOVERY REQUEST=","WMP_START_PRINT REQUEST="}){
  const std::string value=prefix;
  if(script.compare(0,value.size(),value)==0){at=value.size();limit=value=="WMP_START_PRINT REQUEST="?8192u:16384u;break;}
 }
 const std::string recovery="WMP_RECOVERY_CONTINUE ID=";
 if(script.compare(0,recovery.size(),recovery)==0){
  const auto separator=script.find(" FILE_HEX=",recovery.size());
  if(separator==std::string::npos)return false;
  const auto id=script.substr(recovery.size(),separator-recovery.size());
  if(id.empty()||id.size()>64||id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)return false;
  at=separator+std::string(" FILE_HEX=").size();limit=8192;
 }
 const std::string value="WMP_TOOL_MAP_APPLY SESSION=";
 if(script.compare(0,value.size(),value)==0){
  at=value.size();
  for(const auto*separator:{" ID="," REQUEST="}){
   const auto end=script.find(separator,at);if(end==std::string::npos)return false;
   const auto token=script.substr(at,end-at);
   if(token.empty()||token.size()>96||token.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos)return false;
   at=end+std::string(separator).size();
  }
  limit=65536;
 }
 if(!limit)return false;
 const auto hex=script.substr(at);
 return !hex.empty()&&hex.size()<=limit&&hex.size()%2==0&&hex.find_first_not_of("0123456789abcdef")==std::string::npos;
}
static bool allowed_query(const std::string&path){
  if(path=="/printer/objects/query?openace_editor")return true;
  for(const auto*section:{"core","filament"}){
   const auto core=std::string("/printer/wmp/screen/metadata?section=")+section+"&session_id=";
   if(path.compare(0,core.size(),core)!=0)continue;
   const auto separator=path.find("&revision:int=",core.size());
   if(separator==std::string::npos)return false;
   const auto session=path.substr(core.size(),separator-core.size());
   const auto revision=path.substr(separator+std::string("&revision:int=").size());
   return session.size()==32&&session.find_first_not_of("0123456789abcdef")==std::string::npos
    &&!revision.empty()&&revision.size()<=19&&revision.find_first_not_of("0123456789")==std::string::npos;
  }
  const std::string metadata="/server/files/metadata?filename=";
  if(path.compare(0,metadata.size(),metadata)==0){auto tail=path.substr(metadata.size());if(tail.empty()||tail.size()>3072)return false;for(unsigned char c:tail)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='%'||c=='-'||c=='_'||c=='.'||c=='~'))return false;return true;}

  if(path=="/printer/objects/query?webhooks=state&wmp_recovery=bed_clearance_protocol,platform_stall_recovery_pending,calibration_session")return true;
  if(path=="/server/gcode_store?count=20")return true; // the reply of a command just sent (bed mesh discard)
  if(path==ScreenWorker::query()||path==ScreenWorker::management_query()||path=="/printer/objects/list"||path=="/server/files/roots"||path=="/printer/wmp/filament/details"||path=="/printer/wmp/filament/screen_details")return true;
  const std::string prefix="/printer/objects/query?";
  if(path.compare(0,prefix.size(),prefix)!=0)return false;
  const std::set<std::string>allowed={"webhooks","wmp_case_light=enabled,policy_version,attention_enabled","wmp_attention","gcode_button%20Door_button1=state","gcode_button%20Door_button2=state","wmp_recovery","openace_live","openace_material_state","save_variables=variables","wm_material","print_stats","virtual_sdcard=is_active","pause_resume=is_paused","configfile=settings","configfile=save_config_pending,save_config_pending_items","toolhead=extruder","extruder","extruder1","extruder2","extruder3","gcode_macro%20WMP_EXTRUDER_STEP",wmp_ui::native::openace_status_query()};
  if(path==prefix+wmp_ui::native::openace_inventory_query()||path==prefix+wmp_ui::native::openace_inventory_query(true))return true;
  auto permitted=allowed;permitted.insert(wmp_ui::native::openace_screen_configuration_query());permitted.insert("webhooks=state");permitted.insert("print_stats=state,filename");
  for(const auto*heater:{"extruder","extruder1","extruder2","extruder3"})permitted.insert(std::string(heater)+"=temperature,target,can_extrude");
  for(const auto&key:{wmp_ui::native::MaterialPoll::initial_query(),wmp_ui::native::MaterialPoll::live_query(),wmp_ui::native::MaterialPoll::compact_query()}){
   permitted.insert(key);permitted.insert(wmp_ui::native::MaterialPoll::with_openace(key));
  }
  permitted.insert("wm_material="+wmp_ui::native::MaterialPoll::receipt_fields());
  permitted.insert(std::string("wm_material=")+wmp_ui::native::MaterialPoll::configuration_fields());
  std::set<std::string>seen;std::size_t at=prefix.size();
  while(at<path.size()){auto end=path.find('&',at);auto key=path.substr(at,end==std::string::npos?end:end-at);if(!permitted.count(key)||!seen.insert(key).second)return false;if(end==std::string::npos)return true;at=end+1;}
  return false;
 }
};
}
