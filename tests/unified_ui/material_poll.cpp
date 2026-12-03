// SPDX-License-Identifier: GPL-3.0-or-later
#include "native/material_poll.hpp"
#include "native/projection.hpp"
#include <fstream>
#include <iostream>
#include "native/loopback_http.hpp"
#include <cassert>
using namespace wmp_ui;using namespace wmp_ui::native;
Json select(const Json&source,const std::string&fields){
 Json selected=Json::object();std::size_t at=0;
 while(at<fields.size()){const auto end=fields.find(',',at);const auto key=fields.substr(at,end==std::string::npos?end:end-at);selected[key]=source.value(key,Json());if(end==std::string::npos)break;at=end+1;}
 return selected;
}
int main(int argc,char**argv){
 if(argc==2){
  std::ifstream input(argv[1]);Json full;input>>full;full=full.at("result").at("status");
  const bool present=full.contains("openace")&&full.at("openace").is_object();const auto ace=present?full.at("openace"):Json::object();
  const auto expected=project(full,ace,present,"test");
  const auto live_fields=std::string(MaterialPoll::live_fields())+(present?","+std::string(MaterialPoll::openace_fields()):"");
  auto initial=full;initial["wm_material"]=select(full.at("wm_material"),live_fields+","+MaterialPoll::configuration_fields());
  const auto first=project(initial,ace,present,"test");
  if(first!=expected){std::cerr<<Json::diff(expected,first).dump(2)<<std::endl;return 1;}
  MaterialPoll cache;cache.bind(initial.at("wm_material"));
  auto live=full;live["wm_material"]=select(full.at("wm_material"),live_fields);cache.merge(live["wm_material"]);
  const auto next=project(live,ace,present,"test");
  if(next!=expected){std::cerr<<Json::diff(expected,next).dump(2)<<std::endl;return 1;}
  return 0;
 }

 MaterialPoll poll;
 Json base={{"session_id","one"},{"identity_revision","r1"},{"identity_writable",true},{"afc_metadata",{{"owner","standalone"}}},{"identities",{{"h0",{{"color","#ff0000"}}}}},{"heater_settings",{{"extruder",{{"max_temp",300}}}}},{"filament_presence",{{"h0",true}}},{"filament_operation",{{"state","running"}}}};
 assert(!poll.bound());poll.bind(base);assert(poll.bound());
 Json status={{"wm_material",base},{"webhooks",{{"state","ready"}}},{"print_stats",{{"state","standby"}}}};
 assert(!MaterialPoll::idle(status));status["wm_material"]["filament_operation"]["state"]="complete";assert(MaterialPoll::idle(status));
 status["wmp_recovery"]={{"calibration_active",true}};assert(!MaterialPoll::idle(status));status.erase("wmp_recovery");
 for(const auto*field:{"extruder_service","filament_service","tool_map_operation"}){
  status["wm_material"][field]={{"state","pending"}};assert(!MaterialPoll::idle(status));
  status["wm_material"].erase(field);assert(MaterialPoll::idle(status));
 }
 status["wm_material"]["filament_service_hold"]=true;assert(!MaterialPoll::idle(status));status["wm_material"].erase("filament_service_hold");
 MaterialDetailsPoll details;
 base["command_generation"]=1;
 Json plan={{"session_id","one"},{"command_generation",1},{"filament_details_ready",true},{"filament_procedures",Json::array({{{"head","h0"}}})}};
 details.bind(base,plan,100);assert(details.reusable(base,800));assert(!details.reusable(base,1600));assert(!details.reusable(base,99));
 auto changed=base;changed["command_generation"]=2;assert(!details.reusable(changed,800));
 changed=base;changed["filament_presence"]["h0"]=false;assert(!details.reusable(changed,800));
 changed=base;details.merge(changed);assert(changed.at("filament_procedures")==plan.at("filament_procedures"));assert(changed.at("filament_presence")==base.at("filament_presence"));
 details.invalidate();assert(!details.reusable(base,800));
 Json live={{"session_id","one"},{"identity_revision","r1"},{"identity_writable",true},{"afc_metadata",{{"owner","standalone"}}}};
 assert(!poll.needs_configuration(live));poll.merge(live);
 assert(live.at("identities")==base.at("identities"));
 assert(!live.contains("filament_presence")&&!live.contains("filament_operation")); // Never resurrect live evidence.
 live["identity_revision"]="r2";assert(poll.needs_configuration(live));
 bool refused=false;try{poll.enrich(live,base);}catch(const std::runtime_error&){refused=true;}assert(refused);
 base["identity_revision"]="r2";base["identities"]["h0"]["color"]="#0000ff";live.erase("identities");poll.enrich(live,base);assert(live.at("identities")==base.at("identities"));
 live["session_id"]="two";assert(poll.needs_configuration(live));refused=false;try{poll.merge(live);}catch(const std::runtime_error&){refused=true;}assert(refused);
 live["session_id"]="one";
 live["nozzles"]={{"h0",{{"active_diameter",0.6}}}};
 assert(poll.needs_configuration(live)); // Live nozzle geometry invalidates cached heater metadata.
 poll.invalidate();assert(!poll.bound());
 assert(wmp_openace::UnifiedLoopbackHttp::allowed_query(MaterialPoll::configuration_query()));
 assert(wmp_openace::UnifiedLoopbackHttp::allowed_query("/printer/objects/query?webhooks=state&"+MaterialPoll::live_query()));
 for(const auto&query:{MaterialPoll::initial_query(),MaterialPoll::live_query(),MaterialPoll::compact_query()})
  assert(wmp_openace::UnifiedLoopbackHttp::allowed_query("/printer/objects/query?webhooks=state&"+MaterialPoll::with_openace(query)));
 assert(!wmp_openace::UnifiedLoopbackHttp::allowed_query(MaterialPoll::configuration_query()+"&wm_material=ini_path"));
}
