// SPDX-License-Identifier: GPL-3.0-or-later
#include "model.hpp"
#include "openace_backend.hpp"
#include <cassert>
#include <fstream>
using namespace wmp_ui;
struct FakeBackend : Backend {
 std::vector<Request> requests;
 std::string unavailable(const std::string&)const override {return "";}
 Receipt submit(const Request&r)override {requests.push_back(r);return {"op-1","pending","Queued"};}
};
int main(int argc,char**argv){
 assert(argc==2);std::ifstream input(argv[1]);Json fixture;input>>fixture;
 FakeBackend backend;

 // Native stock preview consumes semantic data from the same routing model.
 {
  FakeBackend preview_backend;App preview(preview_backend);preview.update(fixture);preview.event("file:demo-file");
  auto state=preview.preview_state();assert(state["rows"].size()==6&&!state["can_start"].get<bool>());
  assert(state["rows"][0]["sliced"]["color"]=="#b8bec5"&&state["rows"][0]["source"].is_null());
  preview.event("map:0");preview.event("choose:route-0-0");state=preview.preview_state();
  assert(state["rows"][0]["route"]["id"]=="route-0-0"&&state["rows"][0]["source"]["id"]=="ace-1:0");
  assert(state["rows"][0]["eligible"]==true&&preview_backend.requests.empty());
  auto stale=fixture;stale["fresh"]=false;preview.update(stale);state=preview.preview_state();
  assert(!state["can_start"].get<bool>()&&!state["fresh"].get<bool>());
 }

 // Suggestions are draft choices, ranked by colour among eligible
 // sources. Unknown presence and ties still permit manual choice.
 {
  auto data=fixture;
  auto& rows=data["files"][0]["sliced"];
  rows.erase(rows.begin()+1,rows.end());
  data["files"][0]["sliced"][0]["color"]="#b9bec5";
  data["files"][0]["sliced"][0]["material"]="PLA+";
  data["sources"][0]["present"]=true;
  data["sources"][2]["present"]=true;
  FakeBackend sink;App preview(sink);preview.update(data);preview.event("file:demo-file");
  assert(preview.preview_state()["rows"][0]["route"]["id"]=="route-0-0");
  assert(sink.requests.empty());
  preview.event("map:0");preview.event("choose:route-0-2");preview.update(data);
  assert(preview.preview_state()["rows"][0]["route"]["id"]=="route-0-2");
  data["sources"][0].erase("present");
  preview.update(data);preview.event("file:demo-file");
  assert(preview.preview_state()["rows"][0]["route"]["id"]=="route-0-2");
  data["sources"][0]["present"]=true;
  data["sources"][2]["identity"]["color"]=data["sources"][0]["identity"]["color"];
  preview.update(data);preview.event("file:demo-file");
  assert(preview.preview_state()["rows"][0]["route"].is_null());
  data["sources"][2]["present"]=false;
  data["files"][0]["sliced"][0]["color_known"]=false;
  preview.update(data);preview.event("file:demo-file");
  assert(preview.preview_state()["rows"][0]["route"].is_null());
 }

 // Standalone suggestions use the loaded identity even when source
 // settings have been edited. A closer match wins a contested source.
 {
  auto data=fixture;
  data["owner"]="standalone";
  auto&rows=data["files"][0]["sliced"];
  rows=Json::array({
   {{"id","0"},{"material","PLA"},{"color","#ff0100"}},
   {{"id","1"},{"material","PLA Matte"},{"color","#ff0000"}}
  });
  auto&source=data["sources"][0];
  source["kind"]="external";
  source["identity"]["material"]="PETG";
  data["heads"][0]["loaded"]={{"state","loaded"},{"source",source["id"]},
   {"identity",{{"material","PLA"},{"color","#ff0000"}}}};
  FakeBackend sink;App preview(sink);preview.update(data);preview.event("file:demo-file");
  const auto state=preview.preview_state();
  assert(state["rows"][0]["route"].is_null());
  assert(state["rows"][1]["route"]["id"]=="route-0-0");
  assert(state["can_start"]==false&&sink.requests.empty());
 }

 // Reserve the exact black match before assigning the nearby dark blue.
 // The order in which the slicer lists the two rows cannot affect the draft.
 for(bool dark_blue_first:{true,false}){
  auto data=fixture;
  data["sources"][0]["present"]=true;
  data["sources"][0]["identity"]["color"]="#000000";
  data["sources"][2]["present"]=true;
  data["sources"][2]["identity"]["color"]="#69aaff";
  const Json dark_blue={{"id","0"},{"material","PLA"},{"color","#001030"}};
  const Json black={{"id","1"},{"material","PLA"},{"color","#000000"}};
  data["files"][0]["sliced"]=dark_blue_first?Json::array({dark_blue,black}):Json::array({black,dark_blue});
  FakeBackend sink;App preview(sink);preview.update(data);preview.event("file:demo-file");
  const auto state=preview.preview_state();
  for(const auto&row:state["rows"]){
   const auto expected=row["id"]=="0"?"route-0-2":"route-0-0";
   assert(row["route"]["id"]==expected);
  }
  assert(sink.requests.empty());
 }

 // An exact black match must yield if it leaves a row without a source.
 {
  auto data=fixture;
  data["sources"][0]["present"]=true;
  data["sources"][0]["identity"]["color"]="#000000";
  data["sources"][2]["present"]=true;
  data["sources"][2]["identity"]["color"]="#69aaff";
  for(auto&route:data["routes"])
   if(route["id"]=="route-0-2")route["sliced_rows"]=Json::array({"1"});
  data["files"][0]["sliced"]=Json::array({
   {{"id","0"},{"material","PLA"},{"color","#001030"}},
   {{"id","1"},{"material","PLA"},{"color","#000000"}}
  });
  FakeBackend sink;App preview(sink);preview.update(data);preview.event("file:demo-file");
  const auto state=preview.preview_state();
  assert(state["rows"][0]["route"]["id"]=="route-0-0");
  assert(state["rows"][1]["route"]["id"]=="route-0-2");
  assert(sink.requests.empty());
 }

 // Both rows individually prefer dark blue, but giving it to light blue
 // saves more colour error across the print.
 for(bool light_blue_first:{true,false}){
  auto data=fixture;
  data["sources"][0]["present"]=true;
  data["sources"][0]["identity"]["color"]="#000000";
  data["sources"][2]["present"]=true;
  data["sources"][2]["identity"]["color"]="#00008b";
  const Json light_blue={{"id","0"},{"material","PLA"},{"color","#add8e6"}};
  const Json slate={{"id","1"},{"material","PLA"},{"color","#2f4f4f"}};
  data["files"][0]["sliced"]=light_blue_first?Json::array({light_blue,slate}):Json::array({slate,light_blue});
  FakeBackend sink;App preview(sink);preview.update(data);preview.event("file:demo-file");
  const auto state=preview.preview_state();
  for(const auto&row:state["rows"]){
   const auto expected=row["id"]=="0"?"route-0-2":"route-0-0";
   assert(row["route"]["id"]==expected);
  }
  assert(sink.requests.empty());
 }

 // Source selection uses authoritative route IDs; configuration drift invalidates start.
 App preview(backend);auto ready=fixture;ready["capabilities"]["start_print"]=true;preview.update(ready);preview.event("file:demo-file");
 for(int i=0;i<6;++i){preview.event("map:"+std::to_string(i));preview.event("choose:route-0-0");}
 auto sent=backend.requests.size();ready["revision"]="changed";preview.update(ready);preview.event("start");assert(backend.requests.size()==sent);
 // Standalone selection survives unrelated metadata, never a changed binding.
 for(const auto*change:{"unrelated","source","head","session","file"}){
  auto current=fixture;current["owner"]="standalone";current["capabilities"]["start_print"]=true;
  current["files"][0]["sliced"].erase(current["files"][0]["sliced"].begin()+2,current["files"][0]["sliced"].end());
  current["files"][0]["file_identity"]="file-one";
  App mapping(backend);mapping.update(current);mapping.event("file:demo-file");
  mapping.event("map:0");mapping.event("choose:route-0-0");
  mapping.event("map:1");mapping.event("choose:route-0-1");
  assert(!mapping.preview_state()["rows"][0]["route"].is_null());
  current["revision"]="metadata-update";
  if(std::string(change)=="unrelated")current["heads"][3]["nozzle"]={{"diameter",0.6}};
  if(std::string(change)=="source")current["sources"][0]["identity"]["material"]="PETG";
  if(std::string(change)=="head")current["heads"][0]["nozzle"]={{"diameter",0.6}};
  if(std::string(change)=="session"){current["session"]="new-session";current["revision"]=fixture["revision"];}
  if(std::string(change)=="file"){current["files"][0]["file_identity"]="file-two";current["revision"]=fixture["revision"];}
  mapping.update(current);
  assert(mapping.preview_state()["rows"][0]["route"].is_null()!=(std::string(change)=="unrelated"));
  assert(mapping.preview_state()["rows"][1]["route"].is_null()==(std::string(change)=="session"||std::string(change)=="file"));
 }
 // Even a backend advertising Start must not receive an empty/error preview.
 for(bool metadata_error:{false,true}){
  auto invalid=fixture;invalid["capabilities"]["start_print"]=true;
  if(metadata_error)invalid["files"][0]["metadata_error"]="Metadata request failed";
  else invalid["files"][0]["sliced"]=Json::array();
  App rejected(backend);rejected.update(invalid);rejected.event("file:demo-file");
  auto count_before=backend.requests.size();
  assert(!rejected.preview_state()["can_start"].get<bool>());rejected.event("start");
  assert(backend.requests.size()==count_before);
 }
 // Preview starts with the native client's actual choices; refreshes must not
 // overwrite the operator's changes. Global timelapse disabled blocks its toggle.
 App options(backend);options.update(fixture);options.print_options(true,true,false);
 auto option=[&](const char*name){return options.preview_state()["options"][name].get<bool>();};
 options.event("file:demo-file");assert(option("leveling"));
 assert(!option("timelapse"));assert(!options.preview_state()["timelapse_available"].get<bool>());
 options.event("timelapse");assert(!option("timelapse"));
 options.event("leveling");options.update(fixture);assert(!option("leveling"));
 options.print_options(false,true,true);assert(option("timelapse"));
 options.event("timelapse");assert(!option("timelapse"));
 // Start tracks its own receipt; only a matching receipt resolves it, and a
 // printer restart leaves the result unknown.
 {
  FakeBackend sink;auto start=fixture;start["capabilities"]["start_print"]=true;
  App starting(sink);starting.update(start);starting.event("file:demo-file");
  for(int i=0;i<6;++i){starting.event("map:"+std::to_string(i));starting.event("choose:route-0-0");}
  assert(starting.preview_state()["can_start"].get<bool>());
  starting.event("start");assert(sink.requests.size()==1&&sink.requests[0].action=="start_print");
  assert(starting.operation()["state"]=="pending"&&starting.page()=="operation");
  starting.event("start");assert(sink.requests.size()==1);
  start["receipts"]={{"op-1",{{"state","complete"},{"owner","openace"},{"session","other-session"},{"action","start_print"}}}};
  starting.update(start);assert(starting.operation()["state"]=="pending");
  start["receipts"]["op-1"]["session"]="fixture-session";starting.update(start);assert(starting.operation()["state"]=="complete");
  App restarted(sink);start.erase("receipts");restarted.update(start);restarted.event("file:demo-file");
  for(int i=0;i<6;++i){restarted.event("map:"+std::to_string(i));restarted.event("choose:route-0-0");}
  restarted.event("start");start["session"]="new-session";restarted.update(start);assert(restarted.operation()["state"]=="unknown");
 }
 // Malformed elements fail closed.
 ready=fixture;ready["heads"][0]["loaded"]=false;App malformed(backend);malformed.update(ready);assert(malformed.data()["fresh"]==false);
 return 0;
}
