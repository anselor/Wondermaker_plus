// SPDX-License-Identifier: GPL-3.0-or-later
#include "native/wmp_openace_screen_poll.hpp"
#include "native/projection.hpp"
#include "../../client-preload/openace-compat/screen1113/source/client/openace_view.hpp"
#include "native/loopback_http.hpp"
#include <fstream>
#include <cassert>
using namespace wmp_ui;using namespace wmp_ui::native;
Json read(const char*path){std::ifstream f(path);Json j;f>>j;return j;}
int main(int argc,char**argv){
 assert(argc==5);auto transitions=read(argv[1]),fixtures=read(argv[2]),full=read(argv[3]);
 auto live=fixtures.at("idle");auto material=transitions.at("printing");
 live["session_id"]=material.at("session_id");full["session_id"]=material.at("legacy_session_id");full["config_revision"]=live.at("config_revision");
 assert(!OpenAceScreenPoll::supported(Json::array({"openace"})));
 assert(!OpenAceScreenPoll::supported(Json::array({"openace","openace_live"})));
 assert(OpenAceScreenPoll::supported(Json::array({"openace_live","openace_material_state"})));
 assert(wmp_openace::UnifiedLoopbackHttp::allowed_query("/printer/objects/query?openace_live&openace_material_state"));
 OpenAceScreenPoll reader;assert(reader.needs_metadata(live));
 auto manual=read(argv[4]);
 wmp_openace::ScreenModel prompt;
 auto first=reader.observe(live,material,full);assert(!reader.needs_metadata(live));
 auto hidden=reader.observe(live,material);assert(!hidden.contains("inventory")&&!hidden.contains("heads"));
 for(const auto*k:{"loaded","blocked_tools","active_tool_map","filament_repair","manual_flow","job"})assert(hidden.at(k)==material.at(k));
 assert(hidden["devices"]["units"]["ace0"]["connected"]==true);
 for(const auto*phase:{"paused","replacement_loaded","resumed"}){
  material=transitions.at(phase);auto current=reader.observe(live,material);
  for(const auto*k:{"loaded","blocked_tools","active_tool_map","filament_repair","manual_flow","job"})assert(current.at(k)==material.at(k));
 }
 live["material_change_prompt"]=manual.at("manual_material_change").at("material_change_prompt");
 prompt.update(reader.observe(live,material).dump(),true,1000);assert(prompt.view().visible&&prompt.view().data_current);
 live["material_change_prompt"]=nullptr;prompt.update(reader.observe(live,material).dump(),true,1100);assert(!prompt.view().visible&&prompt.view().data_current);
 live["material_change_prompt"]={{"message","change"}};auto current=reader.observe(live,material);assert(current["material_change_prompt"].is_object());
 live["material_change_prompt"]=nullptr;material["filament_repair"]=Json::array();material["manual_flow"]=nullptr;
 current=reader.observe(live,material);assert(current["material_change_prompt"].is_null()&&current["filament_repair"].empty()&&current["manual_flow"].is_null());
 live["slot_presence"]["ace0"][0]=nullptr;current=reader.observe(live,material);assert(current["slot_presence"]["ace0"][0].is_null());
 live["connected"]["ace0"]=false;live["slot_presence"]["ace0"]=nullptr;current=reader.observe(live,material);assert(current["devices"]["units"]["ace0"]["connected"]==false);
 // Entry and every visible poll refresh full identity, even with unchanged
 // presence/config revision. Hidden observations never retain inventory.
 full["inventory"]={{"ace0:0",{{"color","Green"}}}};current=reader.observe(live,material,full);assert(current["inventory"]["ace0:0"]["color"]=="Green");
 full["inventory"]["ace0:0"]["color"]="Blue";current=reader.observe(live,material,full);assert(current["inventory"]["ace0:0"]["color"]=="Blue");assert(!reader.observe(live,material).contains("inventory"));
 auto reject=[&](const Json&a,const Json&b){bool refused=false;try{reader.observe(a,b);}catch(const std::exception&){refused=true;}assert(refused);};
 auto bad=material;bad["session_id"]="other";reject(live,bad);
 bad=material;bad["loaded"]=nullptr;reject(live,bad);
 auto changed=live;changed["connected"]["ace0"]=true;reject(changed,material); // Connected unit must have a slot array.
 changed=live;changed["config_revision"]=1;assert(reader.needs_metadata(changed));reject(changed,material);
 changed=live;changed["session_id"]="new-life";bad=material;bad["session_id"]="new-life";reject(changed,bad); // Legacy integer deliberately unchanged.
 changed=live;changed.erase("material_change_prompt");reject(changed,material);
 // Operational map changes cannot overwrite the default assignment edit table.
 material["active_tool_map"]={{"3",{{"head","h0"},{"unit",nullptr},{"slot",nullptr}}}};
 full["default_tool_map"]={{"2",{{"head","h0"},{"unit",nullptr},{"slot",nullptr}}}};
 Json status={{"webhooks",{{"state","ready"}}},{"print_stats",{{"state","printing"}}},{"extruder",{{"temperature",25.0},{"target",0.0}}}};
 auto observed=reader.observe(live,material,full);auto projected=project(status,observed,true,"unused");
 assert(projected.at("tool_map_table")==full.at("default_tool_map"));assert(projected.at("routes").size()==1&&projected.at("routes")[0].at("id")=="T3");
 reader.invalidate();reject(live,material);
 live["connected"]=Json::object();live["slot_presence"]=Json::object();reader.observe(live,material,full); // Manual-only.
}
