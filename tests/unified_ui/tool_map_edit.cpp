// SPDX-License-Identifier: GPL-3.0-or-later
#include "openace_backend.hpp"
#include <cassert>
using namespace wmp_ui;
int main(){
 Json raw={{"session_id",8},{"config_revision",12},{"capabilities",{{"max_virtual_tools",32}}},
  {"management",{{"units",{{"ace0",Json::object()},{"ace1",Json::object()}}},
   {"source_settings",{{"ace0:0",Json::object()},{"ace0:1",Json::object()},{"ace0:2",Json::object()},{"ace0:3",Json::object()}}}}},
  {"default_tool_map",{{"0",{{"head","h0"},{"unit","ace0"},{"slot",0}}},
   {"4",{{"head","h0"},{"unit","ace0"},{"slot",0}}},
   {"9",{{"head","h2"},{"unit",nullptr},{"slot",nullptr}}},
   {"12",{{"head","h1"},{"unit","ace1"},{"slot",2}}}}}};
 Json draft={{"id","ace0"},{"assignments",{{"ace0:0","h3"},{"ace0:1","h1"},{"ace0:2",""},{"ace0:3",""}}}};
 auto result=unit_tool_map_edit(raw,draft);auto after=result.at("after");
 assert(result["backend_session"]==8&&result["config_revision"]==12&&result["before"]==raw["default_tool_map"]);
 assert(after["0"]["head"]=="h3"&&after["4"]["head"]=="h3");
 assert(after["9"]==raw["default_tool_map"]["9"]&&after["12"]==raw["default_tool_map"]["12"]);
 assert(after["1"]==Json({{"head","h1"},{"unit","ace0"},{"slot",1}}));
 assert(after.size()==5&&raw["default_tool_map"].size()==4);
 // Unassignment removes every alias. Newly assigned slots do not silently
 // inherit a tool ID removed in this same review.
 draft["assignments"]["ace0:0"]="";result=unit_tool_map_edit(raw,draft);
 assert(!result["after"].contains("0")&&!result["after"].contains("4"));
 assert(result["after"]["1"]["slot"]==1);
 auto refuses=[&](const Json&r,const Json&d){bool failed=false;try{(void)unit_tool_map_edit(r,d);}catch(const std::exception&){failed=true;}assert(failed);};
 auto changed=draft;changed["assignments"].erase("ace0:2");refuses(raw,changed);
 changed=draft;changed["assignments"]["ace0:4"]="h0";refuses(raw,changed);
 changed=draft;changed["assignments"]["ace0:1"]="h7";refuses(raw,changed);
 auto unavailable=raw;unavailable.erase("capabilities");refuses(unavailable,draft);
 unavailable=raw;unavailable["capabilities"]["max_virtual_tools"]=2;refuses(unavailable,draft);
 unavailable=raw;unavailable["default_tool_map"]={{"0",raw["default_tool_map"]["0"]}};
 unavailable["capabilities"]["max_virtual_tools"]=1;refuses(unavailable,draft);
 unavailable=raw;unavailable["default_tool_map"]["01"]=raw["default_tool_map"]["0"];refuses(unavailable,draft);
 Json normalized={{"ace_session",8},{"ace_config_revision",12},{"tool_map_capacity",32},
  {"tool_map_table",raw["default_tool_map"]},{"units",Json::array({{{"id","ace0"}},{{"id","ace1"}}})},{"sources",Json::array()}};
 for(int slot=0;slot<4;++slot)normalized["sources"].push_back({{"id","ace0:"+std::to_string(slot)},{"kind","ace"}});
 assert(unit_tool_map_review(normalized,draft)==result);
 const std::vector<std::string>expected={"Remove T0 / Slot 1 / Head 1","Add T1 / Slot 2 / Head 2","Remove T4 / Slot 1 / Head 1"};
 assert(tool_map_changes(result)==expected);
 // Completion requires the correlated durable result and whole current map,
 // not merely a successful HTTP response or matching assignments on one unit.
 Json mapping={{"id","map1"},{"session","helper"},{"edit",result}};
 Json data={{"fresh",true},{"owner","openace"},{"ace_config_revision",13},{"tool_map_table",result["after"]},
  {"tool_map_operation",{{"id","map1"},{"session","helper"},{"request",result},{"state","complete"},{"config_revision",13}}}};
 assert(tool_map_readback(data,mapping)["state"]=="complete");
 auto stale=data;stale["fresh"]=false;assert(tool_map_readback(stale,mapping)["state"]=="unknown");
 stale=data;stale["tool_map_table"]["9"]["head"]="h0";assert(tool_map_readback(stale,mapping)["state"]=="unknown");
 stale=data;stale["tool_map_operation"]["session"]="old";assert(tool_map_readback(stale,mapping)["state"]=="unknown");
 stale=data;stale["tool_map_operation"]["state"]="unknown";assert(tool_map_readback(stale,mapping)["state"]=="unknown");
 stale=data;stale["tool_map_operation"]["state"]="refused";stale["tool_map_operation"]["reason"]="Printer is busy";
 assert(tool_map_readback(stale,mapping)==Json({{"state","refused"},{"message","Printer is busy"}}));

 Json empty=Json::object(),assigned=Json::object();
 for(int index=0;index<4;++index){
  const auto key="ace1:"+std::to_string(index);
  empty[key]=nullptr;assigned[key]="h3";
 }
 const Json modern_draft={{"id","ace1"},{"assignments",assigned}};
 const auto modern=slot_assignment_edit(8,12,raw["default_tool_map"],empty,modern_draft);
 assert(modern["slots"].size()==4&&modern["before"]==raw["default_tool_map"]&&!modern.contains("after"));
 normalized["slot_assignment_api"]=true;
 normalized["units"][1]["assignments"]=empty;
 assert(unit_tool_map_review(normalized,modern_draft)==modern);
 mapping["edit"]=modern;
 data["tool_map_operation"]["request"]=modern;
 data["sources"]=Json::array();
 assert(tool_map_readback(data,mapping)["state"]=="unknown");
 for(auto it=assigned.begin();it!=assigned.end();++it)data["sources"].push_back({{"id",it.key()},{"head",it.value()}});
 assert(tool_map_readback(data,mapping)["state"]=="complete");
 const Json candidate={{"device","usb-a"},{"usb_serial","serial-a"},{"claimed_by",nullptr},{"slots",4}};
 raw["editor"]={{"revision",5},{"candidates",Json::array({candidate})}};
 const Json settings={{"usb_serial","serial-a"},{"name","Dry box"},
  {"slots",Json::array({{{"slot",0},{"head","h2"}},{{"slot",1},{"head",nullptr}},
                        {{"slot",2},{"head",nullptr}},{{"slot",3},{"head",nullptr}}})}};
 wmp_openace::UiChannel channel;
 OpenAceBackend backend(channel);
 backend.update(raw,"review-revision",true);
 const auto receipt=backend.submit({"adopt_atomic","review-revision","openace",
  {{"helper_session","helper"},{"candidate",candidate},{"settings",settings}}});
 assert(receipt.state=="pending");
 const auto queued=channel.take();
 assert(queued.management&&queued.session==8&&queued.command.find("WMP_TOOL_MAP_APPLY SESSION=helper ID=")==0);
 assert(queued.request.at("edit")==Json({{"backend_session",8},{"config_revision",12},{"adopt",settings}}));
 assert(wmp_openace::management_command(raw,queued.request)==queued.command);
 for(const auto*changed:{"editor_revision","candidate","configuration"}){
  auto current=raw;
  if(std::string(changed)=="editor_revision")current["editor"]["revision"]=6;
  else if(std::string(changed)=="candidate")current["editor"]["candidates"][0]["claimed_by"]="ace0";
  else current["config_revision"]=13;
  bool refused=false;
  try{(void)wmp_openace::management_command(current,queued.request);}
  catch(const std::runtime_error&){refused=true;}
  assert(refused);
 }

}
