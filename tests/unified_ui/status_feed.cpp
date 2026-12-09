// SPDX-License-Identifier: GPL-3.0-or-later
#include "native/status_feed.hpp"
#include <cassert>
#include <string>
using namespace wmp_ui;
using namespace wmp_ui::native;
int main(int argc,char** argv){
 assert(argc==3);
 const std::string scenario=argv[2];
 MoonrakerStatusFeed feed(std::stoi(argv[1]));
 Json objects=Json::array({"wmp_screen","extruder"});
 const bool paired=scenario=="paired"||scenario=="restarted_owner";
 if(scenario=="legacy_devices")objects.push_back("openace");
 if(paired)for(const auto*name:{"openace","openace_live","openace_material_state"})objects.push_back(name);
 const auto until=LoopbackWebSocket::now_ms()+(scenario=="silent"?3000:2000);
 try{
  while(LoopbackWebSocket::now_ms()<until){
   if(!feed.step(objects,LoopbackWebSocket::now_ms()))continue;
   const auto& view=feed.view();
   if(scenario=="legacy_devices"){
    const auto&devices=view.status().at("openace").at("devices");
    assert(devices==Json({{"units",{{"ace0",{{"connected",true}}}}}}));
    assert(view.status().at("openace").at("inventory").at("ace0:0")==
     Json({{"material","PLA"},{"color","#008060"},{"transparent",true}}));
    if(feed.take_files_changed()){
     assert(!feed.take_dirty());
     return 0;
    }
    feed.take_dirty();
    continue;
   }
   if(!feed.take_files_changed())continue;
   assert((scenario=="delta"||scenario=="paired")&&view.fresh(LoopbackWebSocket::now_ms()));
   const auto& heater=view.status().at("extruder");
   assert(heater.at("target")==0&&heater.at("temperature")==185&&heater.at("can_extrude")==true);
   assert(view.status().at("wmp_screen").at("state_revision")==1);
   if(paired)assert(view.status().at("openace_material_state").at("filament_repair").empty());
   assert(feed.take_dirty()&&!feed.take_dirty());
   return 0;
  }
 }catch(const std::exception&error){
  if(scenario=="silent")assert(std::string(error.what())=="Status subscription stopped delivering");
  assert(scenario!="legacy_devices"&&scenario!="delta"&&scenario!="paired"&&!feed.view().bound()&&feed.view().status().empty());
  return 0;
 }
 return 1;
}
