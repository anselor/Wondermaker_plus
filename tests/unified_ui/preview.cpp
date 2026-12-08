// SPDX-License-Identifier: GPL-3.0-or-later
#include "native/preview.hpp"
#include "native/file_tools.hpp"
#include <fstream>
#include <array>
#include "native/loopback_http.hpp"
#include "model.hpp"
#include "print_request.hpp"
#include <cassert>
using namespace wmp_ui;
// Source chooser state as the stock picker presents it: closed, slot list or route list.
static std::string picker_modal(const App&a){const auto s=a.source_picker_state();if(!s["picker_open"].get<bool>())return "";return s["picker_route_source"].get<std::string>().empty()?"sources":"routes";}
int main(){
 // Absent Moonraker metadata: inspect actual commands with bounded storage.
 {
  char path[]="/tmp/wmp-preview-tools-XXXXXX";assert(::mkdtemp(path));const std::string root=path,file="scan #1;*.gcode",full=root+"/"+file;
  auto write=[&](const std::string&text){std::ofstream out(full,std::ios::binary);out<<text;};
  write("; T1 ignored\nSTART_PRINT INITIAL_TOOL=2 BED_TEMP=60\nTEMPERATURE_WAIT SENSOR=extruder\nT3 ; switch\n# T0 ignored\n");
  auto metadata=native::inspect_file_tools(root,file,[]{return true;});assert(metadata["wmp_used_tools"]==Json::array({2,3}));
  int cache_checks=0;assert(native::inspect_file_tools(root,file,[&]{++cache_checks;return true;},metadata)==metadata&&cache_checks==1);
  auto parsed=native::preview_file(file,metadata,"",true);assert(parsed["usage_known"]==true&&parsed["sliced"].size()==2&&parsed["sliced"][0]["material"]=="Unknown");
  assert(!parsed["sliced"][0].contains("filament_used_mm"));
  const std::string start="; EXECUTABLE_BLOCK_END\r\n", end="; CONFIG_BLOCK_START\r\n; filament_type = PLA;PETG;PLA;PETG\r\n; CONFIG_BLOCK_END\r\n";
  auto footer=[&](const std::string& values){return start+"; filament used [mm] = "+values+"\r\n"+end;};
  // A footer does not replace the body scan; the scan remains cancellable.
  write("T1\n;"+std::string(4*1024*1024,'x')+"\nT3\n"+footer("0, 0.01, 0, 96.20"));
  int checks=0;
  {bool failed=false;try{native::inspect_file_tools(root,file,[&]{return ++checks<=2;});}catch(...){failed=true;}assert(failed);}
  auto fast=native::inspect_file_tools(root,file,[]{return true;});
  assert(fast.at("filament_used_mm")==Json::array({0,0.01,0,96.20})&&fast.at("wmp_used_tools")==Json::array({1,3}));
  auto details=fast;details.erase("filament_used_mm");
  details["filament_type"]="PLA;PETG;PLA;PETG;PLA";
  auto merged=native::inspected_preview_metadata(details,fast);
  auto rows=native::preview_file(file,merged,"",true).at("sliced");
  assert(rows.size()==2&&rows[0]["id"]=="1"&&rows[1]["id"]=="3"&&rows[0]["material"]=="PETG");
  for(const auto&invalid:{footer("0,0"),footer("-1,2"),footer("1,"),footer("nan,1"),
       footer("1,2")+"T1\n",start+"; filament used [mm] = 1\n; filament used [mm] = 2\n"+end,
       start+"; filament used [mm] = 0,1\n; filament used [g] = 1,0\n"+end,
       std::string("; filament used [mm] = 0,1\n")+end}){
   write("T2\n"+invalid);
   auto slow=native::inspect_file_tools(root,file,[]{return true;});
   assert(slow.contains("wmp_used_tools"));
   details["size"]=slow["size"];details["modified"]=slow["modified"];
   auto fallback=native::preview_file(file,native::inspected_preview_metadata(details,slow),"",true);
   assert(fallback["sliced"].back()["id"]=="2"&&fallback["sliced"].back()["material"]=="PLA");
  }
  auto refuses=[&](const std::function<bool()>&current){bool failed=false;try{native::inspect_file_tools(root,file,current);}catch(...){failed=true;}assert(failed);};
  write("T9\n");refuses([]{return true;});
  write("START_PRINT INITIAL_TOOL=7\nT12\n");
  const auto virtual_tools=native::inspect_file_tools(root,file,[]{return true;},Json(),31);
  assert(virtual_tools["wmp_used_tools"]==Json::array({7,12}));
  refuses([]{return true;});
  write("START_PRINT INITIAL_TOOL={dynamic}\n");refuses([]{return true;});
  write("G1 X12\n");refuses([]{return true;});
  write("EXCLUDE_OBJECT_DEFINE POLYGON="+std::string(200000,'x')+"\nT0\n");assert(native::inspect_file_tools(root,file,[]{return true;})["wmp_used_tools"]==Json::array({0}));
  write(";"+std::string(200000,'x')+"\nT0\n");int chunks=0;refuses([&]{return ++chunks<2;});
  write("T0\n");bool changed=false;refuses([&]{if(!changed){changed=true;write("T1\nT2\n");}return true;});
  ::unlink(full.c_str());assert(::mkfifo(full.c_str(),0600)==0);refuses([]{return true;});
  ::unlink(full.c_str());::rmdir(root.c_str());
 }

 for(const auto&bad:{"","/absolute.gcode","../escape.gcode","folder/../escape.gcode","folder//file.gcode","bad\nfile.gcode","folder\\file.gcode"})assert(!native::preview_path(bad));
 auto query=native::metadata_query("folder/part #1 & blue.gcode");assert(query=="/server/files/metadata?filename=folder%2Fpart%20%231%20%26%20blue.gcode");assert(wmp_openace::UnifiedLoopbackHttp::allowed_query(query));
 assert(!wmp_openace::UnifiedLoopbackHttp::allowed_query(query+"&evil=1"));
 // Metadata composition rebinds plan revisions and leaves the helper's
 // approval token unchanged.
 {
  auto base=native::project(Json{{"webhooks",{{"state","ready"}}},{"extruder",{{"temperature",250.0},{"target",250.0}}},{"print_stats",{{"state","standby"}}}},Json::object(),false,"session");
  base["heads"][0]["loaded"]={{"state","empty"}};base["capabilities"]["load"]=true;
  const std::string token(64,'a');
  base["procedures"]=Json::array({{{"action","load"},{"head","h0"},{"source","external:h0"},{"description","Reviewed helper procedure"},{"token",token},{"revision",base["revision"]}}});
  Json meta={{"filename","flow.gcode"},{"filament_type","PLA"},{"size",100},{"modified",1.0}};
  auto snapshot=base;native::project_preview(snapshot,"flow.gcode",meta,"");
  assert(snapshot["procedures"][0]["revision"]==snapshot["revision"]);
  assert(snapshot["procedures"][0]["token"]==token);
 }
 Json metadata={{"filename","part.gcode"},{"filament_type",Json::array({"PLA","PETG","ABS"})},{"preset_colours",Json::array({"#ab1234","bad","#FFFFFF"})},{"size",1000},{"modified",10.0}};
 auto used=metadata;used["filament_used_mm"]=Json::array({0,12.5,0});
 auto used_file=native::preview_file("part.gcode",used,"");
 assert(filament_usage_text(used_file["sliced"][0])=="12.50 mm");
 assert(used_file["sliced"].size()==1&&used_file["sliced"][0]["id"]=="1");
 used["filament_used_g"]=Json::array({0.01,0.2,0});
 assert(native::preview_file("part.gcode",used,"")["sliced"].size()==2);
 used["filament_used_mm"]=Json::array({0});bool bad_usage=false;
 try{native::preview_file("part.gcode",used,"");}catch(...){bad_usage=true;}assert(bad_usage);
 Json superbird={{"filament_type",Json::array({"PLA","PLA","PLA","PLA","PLA","PLA","PLA"})},
 {"preset_colours",Json::array({"#FFD700","#00A651","#FF69B4","#FF69B4","#FF69B4","#FF69B4","#05D1F5"})},
 {"filament_used_mm",Json::array({16532.5,0,0,0,0,0,0})}};
 superbird["filament_used_g"]=Json::array({49.31,0,0,0,0,0,0});
 auto single=native::preview_file("Superbird.gcode",superbird,"");assert(single["sliced"].size()==1&&single["sliced"][0]["id"]=="0");
 assert(single["sliced"][0]["filament_used_mm"]==16532.5);
 assert(filament_usage_text(single["sliced"][0])=="49.31 g");
 assert(filament_usage_text(Json::object()).empty());
 // Existing Moonraker cache entries can encode material lists as semicolon
 // strings while retaining array-valued colors and per-tool usage.
 Json locomotive={{"filament_type","PLA;PLA;PLA;PLA"},
  {"preset_colours",Json::array({"#C12E1F","#000000","#0056B8","#0000FF"})},
  {"filament_used_mm",Json::array({0,16637.48,10433.68,0})},
  {"filament_used_g",Json::array({0,50.42,31.62,0})}};
 auto train=native::preview_file("train.gcode",locomotive,"");
 assert(train["sliced"].size()==2);
 assert(train["sliced"][0]["id"]=="1"&&train["sliced"][0]["material"]=="PLA");
 assert(train["sliced"][1]["id"]=="2"&&train["sliced"][1]["material"]=="PLA");
 assert(filament_usage_text(train["sliced"][0])=="50.42 g");
 assert(filament_usage_text(train["sliced"][1])=="31.62 g");
 assert(native::metadata_strings(Json{{"filament_type","PLA;;PETG;"}},"filament_type")==Json::array({"PLA","","PETG",""}));
 for(const auto&bad:std::vector<std::string>{std::string(129,'P'),std::string(32,';')}){
  bool refused=false;try{native::metadata_strings(Json{{"filament_type",bad}},"filament_type");}catch(...){refused=true;}assert(refused);
 }
 // Sparse multicolor usage must retain original sliced IDs and their paired
 // material/color/weight, rather than renumbering the surviving rows.
 auto sparse=superbird;
 sparse["filament_type"][5]="PETG";
 sparse["filament_used_mm"]=Json::array({0,100,0,0,0,200,0});
 sparse["filament_used_g"]=Json::array({0,0.3,0,0,0,0.6,0});
 auto sparse_file=native::preview_file("sparse.gcode",sparse,"");
 assert(sparse_file["sliced"].size()==2);
 assert(sparse_file["sliced"][0]["id"]=="1"&&sparse_file["sliced"][1]["id"]=="5");
 assert(sparse_file["sliced"][0]["color"]=="#00A651");
 assert(sparse_file["sliced"][1]["material"]=="PETG");
 assert(filament_usage_text(sparse_file["sliced"][1])=="0.60 g");
 for(const auto&bad:Json::array({-1,"0.6",true,nullptr})){
  auto broken=sparse;broken["filament_used_g"][5]=bad;
  bool refused=false;try{native::preview_file("sparse.gcode",broken,"");}catch(...){refused=true;}assert(refused);
 }
 auto unused=sparse;
 unused["filament_used_mm"]=Json::array({0,0,0,0,0,0,0});
 unused["filament_used_g"]=Json::array({0,0,0,0,0,0,0});
 auto unused_file=native::preview_file("unused.gcode",unused,"");
 assert(unused_file["sliced"].empty()&&!unused_file["metadata_error"].get<std::string>().empty());
 auto file=native::preview_file("part.gcode",metadata,"");assert(file["sliced"].size()==3&&file["sliced"][1]["id"]=="1"&&file["sliced"][1]["color"]=="#888888");
 auto out=native::project(Json{{"webhooks",{{"state","ready"}}},{"extruder",{{"temperature",20.0},{"target",0.0}}},{"print_stats",{{"state","standby"}}}},Json::object(),false,"session");
 native::project_preview(out,"part.gcode",metadata,"");StubBackend backend;App app(backend);app.update(out);app.event("file:part.gcode");assert(app.page()=="preview");
 auto usage_snapshot=out;native::project_preview(usage_snapshot,"Superbird.gcode",superbird,"");
 App usage_app(backend);usage_app.update(usage_snapshot);usage_app.event("file:Superbird.gcode");
 assert(filament_usage_text(usage_app.preview_state()["rows"][0]["sliced"]).find("49.31 g")!=std::string::npos);
 auto unsupported_snapshot=out;unsupported_snapshot["owner"]="standalone";
 native::project_preview(unsupported_snapshot,"sparse.gcode",sparse,"");
 App unsupported_app(backend);unsupported_app.update(unsupported_snapshot);unsupported_app.event("file:sparse.gcode");
 assert(unsupported_app.preview_state()["reason"]=="Standalone: reslice using tools T0–T3.");
 assert(!unsupported_app.preview_state()["can_start"].get<bool>());
 auto ace_sparse=unsupported_snapshot;ace_sparse["owner"]="openace";
 App ace_sparse_app(backend);ace_sparse_app.update(ace_sparse);ace_sparse_app.event("file:sparse.gcode");
 assert(ace_sparse_app.preview_state()["reason"]=="Choose a source for every sliced filament.");
 auto supported_sparse=unsupported_snapshot;supported_sparse["files"][0]["sliced"][1]["id"]="3";
 App supported_sparse_app(backend);supported_sparse_app.update(supported_sparse);supported_sparse_app.event("file:sparse.gcode");
 assert(supported_sparse_app.preview_state()["reason"]=="Choose a source for every sliced filament.");
 assert(app.preview_state()["rows"][1]["sliced"]["material"]=="PETG");
 assert(!app.preview_state()["can_start"].get<bool>());
 // No usage cannot establish used-tool count: label rows as presets without
 // inventing weights or changing their IDs. Once mapped, retain the warning.
 assert(!file["usage_known"].get<bool>());
 assert(app.preview_state()["reason"]=="Usage unavailable. Choose a source for every preset.");
 assert(used_file["usage_known"].get<bool>());
 auto revision=out["revision"];metadata["modified"]=11.0;
 auto newer=native::project(Json{{"webhooks",{{"state","ready"}}},{"print_stats",{{"state","standby"}}}},Json::object(),false,"session");native::project_preview(newer,"part.gcode",metadata,"");assert(newer["revision"]!=revision);
 bool rejected=false;try{native::preview_file("other.gcode",metadata,"");}catch(...){rejected=true;}assert(rejected);
 file=native::preview_file("part.gcode",Json::object(),"Metadata unavailable");assert(file["sliced"].empty());
 metadata["filament_type"]=Json::array({4});rejected=false;try{native::preview_file("part.gcode",metadata,"");}catch(...){rejected=true;}assert(rejected);

 Json status={{"webhooks",{{"state","ready"}}},{"print_stats",{{"state","standby"}}},{"extruder2",{{"temperature",25.0},{"target",0.0}}},{"save_variables",{{"variables",{{"box_modify_t0",2},{"box_modify_t1",2}}}}},{"wm_material",{{"identities",{{"h2",{{"brand","Generic"},{"material","PLA"},{"color","#abcdef"}}}}}}}};
 status["wm_material"]["session_id"]="session";
 status["wm_material"]["filament_loaded"]["h2"]={{"state","loaded"},{"evidence","sensor"},{"session","session"}};
 metadata["filament_type"]=Json::array({"PLA","PETG"});metadata["preset_colours"]=Json::array({"#123456","#654321"});
 auto standalone=native::project(status,Json::object(),false,"session");native::project_preview(standalone,"part.gcode",metadata,"");
 assert(standalone["routes"].size()==1&&standalone["routes"][0]["id"]=="head:h2");assert(standalone["routes"][0]["sliced_rows"]==Json::array({"0"}));
 App physical(backend);physical.update(standalone);physical.event("file:part.gcode");physical.event("map:0");
 auto chooser=physical.source_picker_state();assert(chooser["picker_editable"]==true);bool source_route=false;
 for(const auto&routes:chooser["picker_choices"])for(const auto&route:routes)if(route["id"]=="head:h2")source_route=true;
 assert(source_route);
 physical.event("choose:head:h2");assert(picker_modal(physical).empty());assert(physical.preview_state()["rows"][0]["route"]["label"]=="Head 3 · External");
 // Cosmetic PLA Matte maps to PLA in both directions without changing identity.
 assert(native::material_key(" pla matte ")==native::material_key("PLA"));
 for(const auto&different:{"PETG","PCTG","PLA-CF","PLA GF","PLA HT"})
  assert(native::material_key(different)!=native::material_key("PLA"));
 auto matte_status=status;matte_status["wm_material"]["identities"]["h2"]["material"]="PLA Matte";
 auto matte=native::project(matte_status,Json::object(),false,"session");native::project_preview(matte,"part.gcode",metadata,"");
 assert(matte["routes"][0]["sliced_rows"]==Json::array({"0"}));
 assert(matte["sources"][0]["identity"]["material"]=="PLA Matte");
 matte_status["wm_material"]["filament_loaded"]["h2"]["state"]="empty";
 auto empty_matte=native::project(matte_status,Json::object(),false,"session");native::project_preview(empty_matte,"part.gcode",metadata,"");
 assert(!empty_matte["routes"][0]["eligible"].get<bool>()&&empty_matte["routes"][0]["sliced_rows"].empty());
 // Head 2 was absent from the previous logical map, but must be selectable.
 status["extruder1"]={{"temperature",25.0},{"target",0.0}};status["wm_material"]["identities"]["h1"]=status["wm_material"]["identities"]["h2"];
 status["wm_material"]["filament_loaded"]["h1"]=status["wm_material"]["filament_loaded"]["h2"];
 status["save_variables"]["variables"]={{"box_modify_t0",2},{"box_modify_t1",2},{"box_modify_t2",2},{"box_modify_t3",2}};
 status["wm_material"]["print_start_protocol"]=1;status["wm_material"]["identity_revision"]=std::string(64,'a');
 auto all_heads=native::project(status,Json::object(),false,"session");
 auto single_metadata=metadata;single_metadata["filament_type"]=Json::array({"PLA"});single_metadata["preset_colours"]=Json::array({"#123456"});
 native::project_preview(all_heads,"part.gcode",single_metadata,"");assert(all_heads["routes"].size()==2);
 auto warning_context=all_heads;warning_context["capabilities"]["start_print"]=true;
 struct ReadyBackend:Backend {std::string unavailable(const std::string&)const override{return "";}Receipt submit(const Request&)override{assert(false);return {};}} ready_backend;
 App missing_usage(ready_backend);missing_usage.update(warning_context);missing_usage.event("file:part.gcode");
 missing_usage.event("map:0");missing_usage.event("choose:head:h1");
 assert(missing_usage.preview_state()["can_start"].get<bool>());
 assert(missing_usage.preview_state()["notice"]=="Usage unavailable; all filament presets are shown.");
 warning_context["fresh"]=false;missing_usage.update(warning_context);
 assert(!missing_usage.preview_state()["can_start"].get<bool>());
 assert(missing_usage.preview_state()["notice"]!="Usage unavailable; all filament presets are shown.");
 auto request=standalone_print_request(all_heads,Json{{"file","part.gcode"},{"routes",{{"0","head:h1"}}},{"options",{{"leveling",true},{"timelapse",false}}}},"check-1");
 assert(request["mapping"]["0"]==1&&request["expected_mapping"]==Json::array({2,2,2,2}));
 // USB copy/review is filesystem-only; starting the resulting local file still
 // observes normal print admission while another print is running or paused.
 for(const auto*state:{"printing","paused"}){
  auto active=all_heads;active["job"]["state"]=state;bool refused=false;
  try{standalone_print_request(active,Json{{"file","part.gcode"},{"routes",{{"0","head:h1"}}},{"options",{{"leveling",true},{"timelapse",false}}}},"check-active");}catch(...){refused=true;}
  assert(refused);
 }

 auto train_snapshot=all_heads;locomotive["size"]=17679715;locomotive["modified"]=1786820072.8051264;
 native::project_preview(train_snapshot,"train.gcode",locomotive,"");
 auto train_request=standalone_print_request(train_snapshot,Json{{"file","train.gcode"},{"routes",{{"1","head:h1"},{"2","head:h2"}}},{"options",{{"leveling",true},{"timelapse",false}}}},"train-check");
 assert(train_request["mapping"]==Json({{"1",1},{"2",2}}));
 // Choosing the second sliced row must not overwrite the first destination.
 {
  auto snapshot=train_snapshot;snapshot["capabilities"]["start_print"]=true;
  App picker(ready_backend);picker.update(snapshot);picker.event("file:train.gcode");
  picker.event("map:1");picker.event("choose:head:h1");
  picker.update(snapshot); // ordinary status refresh between choices
  picker.event("map:2");picker.event("choose:head:h2");
  const auto rows=picker.preview_state()["rows"];Json selected=Json::object();
  for(const auto&row:rows)selected[row["id"].get<std::string>()]=row["route"]["id"];
  auto submitted=standalone_print_request(snapshot,{{"file","train.gcode"},{"routes",selected},{"options",{{"leveling",true},{"timelapse",false}}}},"picker-check");
  assert(submitted["mapping"]==Json({{"1",1},{"2",2}}));
  assert(picker.preview_state()["mapping_summary"]=="T1: Head 2\nT2: Head 3");
  picker.event("start");assert(picker.preview_state().value("material_review",false));
 }
 // New standalone consent is explicit, locally bound, and never a global hold.
 {
  auto raw=status;raw["wm_material"]["print_material_confirmation_protocol"]=1;
  raw["wm_material"]["print_sequence_protocol"]=1;raw["wm_material"]["print_request_sequence"]=42;
  raw["wm_material"]["filament_loaded"]["h1"]["sensor_present"]=true;
  raw["wm_material"]["filament_loaded"]["h1"]["state"]="unknown";
  auto snapshot=native::project(raw,Json::object(),false,"session");
  auto meta=single_metadata;meta["filename"]="part #1;*.gcode";meta["filament_type"]=Json::array({"PETG"});
  native::project_preview(snapshot,"part #1;*.gcode",meta,"");snapshot["capabilities"]["start_print"]=true;
  struct ConsentBackend:Backend {int sent=0;Json arguments;std::string unavailable(const std::string&)const override{return "";}Receipt submit(const Request&r)override{++sent;arguments=r.arguments;return {"consent","pending","Sent"};}} transport;
  App consent(transport);consent.print_options(true,false,true);consent.update(snapshot);consent.event("file:part #1;*.gcode");consent.event("map:0");consent.event("choose:head:h1");
  assert(consent.preview_state().value("can_start",false));consent.event("start");
  assert(transport.sent==0&&consent.preview_state().value("material_review",false));
  const auto warning=consent.preview_state().value("material_warning","");
  assert(warning.find("Head 2: file PETG, loaded ")!=std::string::npos);
  for(unsigned char c:warning)assert(c<128); // controlled punctuation uses stock glyphs

  consent.event("material-review-cancel");assert(!consent.preview_state().value("material_review",true));
  assert(consent.preview_state().value("editable",false));
  consent.event("start");auto changed=snapshot;changed["session"]="restarted";consent.update(changed);consent.event("material-review-confirm");assert(transport.sent==0);
  consent.update(snapshot);
  assert(!consent.preview_state().value("can_start",false)); // Session change retires the old source choice.
  consent.event("map:0");consent.event("choose:head:h1");
  consent.event("start");consent.event("material-review-confirm");assert(transport.sent==1&&transport.arguments["material_confirmation"]==true);
  auto args=transport.arguments;args["material_confirmation"]=false;bool refused=false;
  try{standalone_print_request(snapshot,args,"print_43");}catch(...){refused=true;}assert(refused);
  args["material_confirmation"]=true;auto prepared=standalone_print_request(snapshot,args,"print_43");
  assert(prepared["sequence"]==43&&prepared["id"]=="print_43"&&prepared["sliced_materials"]["0"]=="PETG");
  assert(prepared["file"]["path"]=="part #1;*.gcode");
  snapshot["print_request_sequence"]=43;refused=false;try{standalone_print_request(snapshot,args,"print_43");}catch(...){refused=true;}assert(refused);
  // Missing material names can use explicit per-tool usage, never guessed tools.
  meta.erase("filament_type");meta.erase("preset_colours");meta["filament_used_mm"]=Json::array({0,0,12,0});
  auto known=native::preview_file("part #1;*.gcode",meta,"",true);assert(known["sliced"].size()==1&&known["sliced"][0]["id"]=="2");
  meta.erase("filament_used_mm");assert(native::preview_file("part #1;*.gcode",meta,"",true)["sliced"].empty());
  // Hand-edited file (openace_runout_teal_patch): the usage arrays report slot 0
  // only, while the body starts and prints on T2. The body tool must be mapped.
  {
   char dir[]="/tmp/wmp-preview-teal-XXXXXX";assert(::mkdtemp(dir));const std::string root=dir,name="openace_runout_teal_patch.gcode";
   std::string header="; HEADER_BLOCK_START\n; filament: 1,2,3,4,5,6,7,8,9,10\n; HEADER_BLOCK_END\n";
   std::string body="START_PRINT EXTRUDER_TEMP=220 BED_TEMP=60 INITIAL_TOOL=2\nT2\nG1 X10 Y10 E0.5\n";
   std::string tail="; EXECUTABLE_BLOCK_END\n; filament used [mm] = 16.50,0,0,0,0,0,0,0,0,0\n; filament used [g] = 0.05,0,0,0,0,0,0,0,0,0\n"
    "; CONFIG_BLOCK_START\n; filament_type = PLA;PLA;PLA;PLA;PLA;PLA;PLA;PLA;PLA;PLA\n; CONFIG_BLOCK_END\n";
   {std::ofstream out(root+"/"+name,std::ios::binary);out<<header<<body<<tail;}
   Json moonraker={{"filename",name},{"filament_type","PLA;PLA;PLA;PLA;PLA;PLA;PLA;PLA;PLA;PLA"},
    {"filament_used_mm",Json::array({16.5,0,0,0,0,0,0,0,0,0})},{"filament_used_g",Json::array({0.05,0,0,0,0,0,0,0,0,0})}};
   const auto scanned=native::inspect_file_tools(root,name,[]{return true;});
   moonraker["size"]=scanned["size"];moonraker["modified"]=scanned["modified"];
   // Footer path and trusted-Moonraker path both report the body tool.
   const auto trusted=native::inspect_file_tools(root,name,[]{return true;},Json(),3,native::validated_print_file_revision(root,name,moonraker));
   assert(trusted.value("wmp_footer_checked",false)&&trusted.at("wmp_used_tools")==Json::array({2}));
   assert(scanned.at("wmp_used_tools")==Json::array({2})&&scanned.contains("filament_used_mm"));
   for(const auto&inspected:{scanned,trusted}){
    const auto merged=native::inspected_preview_metadata(moonraker,inspected);
    const auto rows=native::preview_file(name,merged,"",true).at("sliced");
    assert(rows.size()==2&&rows[0]["id"]=="0"&&rows[1]["id"]=="2"&&rows[1]["material"]=="PLA");
    assert(!filament_usage_text(rows[0]).empty()&&filament_usage_text(rows[1]).empty());
    auto teal=snapshot;teal["print_request_sequence"]=50;
    native::project_preview(teal,name,merged,"");teal["capabilities"]["start_print"]=true;
    bool partial=false;
    try{standalone_print_request(teal,{{"file",name},{"routes",{{"0","head:h1"}}},{"options",{{"leveling",true},{"timelapse",false}}},{"material_confirmation",true}},"print_51");}catch(...){partial=true;}
    assert(partial);
    const auto teal_request=standalone_print_request(teal,{{"file",name},{"routes",{{"0","head:h1"},{"2","head:h1"}}},{"options",{{"leveling",true},{"timelapse",false}}},{"material_confirmation",true}},"print_51");
    assert(teal_request["mapping"]==Json({{"0",1},{"2",1}}));
    assert(teal_request["sliced_materials"]==Json({{"0","PLA"},{"2","PLA"}}));
   }
   // PRINT_START spelling is read the same way.
   {std::ofstream out(root+"/"+name,std::ios::binary);out<<"PRINT_START INITIAL_TOOL=3\n"<<tail;}
   assert(native::inspect_file_tools(root,name,[]{return true;}).at("wmp_used_tools")==Json::array({3}));
   // Body and usage agree: rows are unchanged.
   {std::ofstream out(root+"/"+name,std::ios::binary);out<<"START_PRINT INITIAL_TOOL=0\nT0\n"<<tail;}
   const auto agreed=native::inspect_file_tools(root,name,[]{return true;});
   moonraker["size"]=agreed["size"];moonraker["modified"]=agreed["modified"];
   const auto normal=native::preview_file(name,native::inspected_preview_metadata(moonraker,agreed),"",true).at("sliced");
   assert(normal.size()==1&&normal[0]["id"]=="0"&&normal[0]["filament_used_mm"]==16.5);
   // A footer file whose body selects no tool keeps the footer rows.
   {std::ofstream out(root+"/"+name,std::ios::binary);out<<"G1 X1\n"<<tail;}
   const auto implicit=native::inspect_file_tools(root,name,[]{return true;});
   assert(!implicit.contains("wmp_used_tools"));
   moonraker["size"]=implicit["size"];moonraker["modified"]=implicit["modified"];
   assert(native::preview_file(name,native::inspected_preview_metadata(moonraker,implicit),"",true).at("sliced").size()==1);
   ::unlink((root+"/"+name).c_str());::rmdir(dir);
  }
  raw["wm_material"]["filament_loaded"]["h1"]["sensor_present"]=false;
  auto empty=native::project(raw,Json::object(),false,"session");for(const auto&r:empty["routes"])if(r["head"]=="h1")assert(!r["eligible"].get<bool>());
 }
 auto old_revision=all_heads["revision"];status["save_variables"]["variables"]["box_modify_t0"]=1;
 auto changed=native::project(status,Json::object(),false,"session");native::project_preview(changed,"part.gcode",single_metadata,"");assert(changed["revision"]!=old_revision);
 Json ace={{"session_id",1},{"default_tool_map",{{"7",{{"head","h2"},{"unit","ace0"},{"slot",1}}}}},{"management",{{"units",{{"ace0",Json::object()}}},{"source_settings",{{"ace0:1",Json::object()}}},{"identity_settings",{{"ace0:1",{{"values",{{"vendor","Generic"},{"material","PLA"},{"color","#abcdef"}}}}}}}}},{"units",Json::array({{{"id","ace0"},{"name","Rear ACE"}}})},{"devices",{{"units",{{"ace0",{{"connected",true}}}}}}}};
 auto mapped=native::project(status,ace,true,"ignored");native::project_preview(mapped,"part.gcode",metadata,"");assert(mapped["routes"][0]["id"]=="T7");assert(mapped["routes"][0]["source"]=="ace0:1");assert(mapped["routes"][0]["head"]=="h2");assert(mapped["routes"][0]["sliced_rows"]==Json::array({"0"}));
 {
  auto virtual_file=single_metadata;
  virtual_file["wmp_used_tools"]=Json::array({7});
  auto view=mapped;
  native::project_preview(view,"part.gcode",virtual_file,"");
  assert(view["files"][0]["sliced"][0]["id"]=="7"&&view["files"][0]["sliced"][0]["color"]=="#abcdef");
  assert(view["routes"][0]["sliced_rows"]==Json::array({"7"}));
 }
 // openACE tools above T3: rows are the body tools, id = T number.
 {
  Json high=ace;auto&settings=high["management"];
  const std::vector<std::pair<int,std::string>>slots={{0,"#ff0000"},{1,"#abcdef"},{2,"#00ff00"},{3,"#0000ff"}};
  for(const auto&slot:slots){const auto key="ace0:"+std::to_string(slot.first);settings["source_settings"][key]=Json::object();
   settings["identity_settings"][key]={{"values",{{"vendor","Generic"},{"material","PLA"},{"color",slot.second}}}};}
  high["default_tool_map"]=Json::object();
  for(const auto&tool:{std::make_pair("3",0),std::make_pair("6",1),std::make_pair("7",2),std::make_pair("12",3)})
   high["default_tool_map"][tool.first]={{"head","h2"},{"unit","ace0"},{"slot",tool.second}};
  high["blocked_tools"]={{"7","ACE slot is empty."}};high["blocked_codes"]={{"7","slot_empty"}};
  high["capabilities"]["max_virtual_tools"]=32;
  const auto base=native::project(status,high,true,"ignored");
  struct Capture:Backend {Json arguments;std::string unavailable(const std::string&)const override{return "";}Receipt submit(const Request&r)override{arguments=r.arguments;return {"start","pending","Sent"};}};
  // openace_dry_head4_swaps.gcode: two PLA presets, the body selects T3 and T6.
  char dir[]="/tmp/wmp-preview-high-XXXXXX";assert(::mkdtemp(dir));const std::string root=dir,name="openace_dry_head4_swaps.gcode";
  {std::ofstream out(root+"/"+name,std::ios::binary);out<<"; HEADER_BLOCK_START\n; generated by OrcaSlicer 2.6.0-dev\n; filament: 1,2\n; HEADER_BLOCK_END\n"
   "START_PRINT EXTRUDER=220 BED=55 INITIAL_TOOL=3\nT3\nG1 X10 E1\nT6\nG1 X20 E1\nT3\nG1 X30 E1\n"
   "; EXECUTABLE_BLOCK_END\n; filament used [mm] = 120.50,80.25\n; CONFIG_BLOCK_START\n; filament_type = PLA;PLA\n; CONFIG_BLOCK_END\n";}
  const auto inspected=native::inspect_file_tools(root,name,[]{return true;},Json(),31);
  assert(inspected.at("wmp_used_tools")==Json::array({3,6}));
  ::unlink((root+"/"+name).c_str());::rmdir(dir);
  Json meta={{"filename",name},{"size",inspected["size"]},{"modified",inspected["modified"]},{"filament_type","PLA;PLA"},
   {"preset_colours",Json::array({"#FF0000","#00AEEF"})},{"filament_used_mm",Json::array({120.5,80.25})}};
  meta["wmp_used_tools"]=inspected["wmp_used_tools"]; // Runtime::refresh_preview openACE merge
  auto view=base;native::project_preview(view,name,meta,"");view["capabilities"]["start_print"]=true;
  const auto rows=view["files"][0]["sliced"];
  assert(view["files"][0]["metadata_error"]==""&&rows.size()==2&&rows[0]["id"]=="3"&&rows[1]["id"]=="6");
  // No preset 3 or 6: material and colour come from the mapped slot.
  assert(rows[0]["material"]=="PLA"&&rows[0]["color"]=="#ff0000"&&rows[1]["color"]=="#abcdef"&&!rows[0].contains("filament_used_mm"));
  Capture capture;App app(capture);app.print_options(true,false,true);app.update(view);app.event("file:"+name);
  assert(app.preview_state()["reason"]==""&&app.preview_state()["can_start"].get<bool>());
  app.event("start");assert(capture.arguments["routes"]==Json({{"3","T3"},{"6","T6"}}));
  assert(openace_print_request(view,capture.arguments)["pairs"]==Json::array({Json::array({3,3}),Json::array({6,6})}));
  // The user's choice is kept: file T3 printed on virtual T6.
  App chosen(capture);chosen.print_options(true,false,true);chosen.update(view);chosen.event("file:"+name);chosen.event("map:3");chosen.event("choose:T6");chosen.event("start");
  assert(openace_print_request(view,capture.arguments)["pairs"]==Json::array({Json::array({3,6}),Json::array({6,6})}));
  // Preset n describes Tn; T12 has no preset and uses its slot.
  meta["filament_type"]="PLA;PETG";meta["wmp_used_tools"]=Json::array({1,12});
  view=base;native::project_preview(view,name,meta,"");
  assert(view["files"][0]["sliced"][0]["id"]=="1"&&view["files"][0]["sliced"][0]["material"]=="PETG"&&view["files"][0]["sliced"][0]["color"]=="#00AEEF");
  assert(view["files"][0]["sliced"][0]["filament_used_mm"]==80.25);
  assert(view["files"][0]["sliced"][1]["id"]=="12"&&view["files"][0]["sliced"][1]["color"]=="#0000ff");
  App twelve(capture);twelve.update(view);twelve.event("file:"+name);
  assert(twelve.preview_state()["rows"][1]["route"]["id"]=="T12");
  assert(twelve.preview_state()["reason"]=="T1 has no filament assigned.");
  // Blocked T7 and unmapped T5 carry their own reasons; PRINT stays disabled.
  meta["filament_type"]="PLA;PLA";meta["wmp_used_tools"]=Json::array({3,5,7});
  view=base;native::project_preview(view,name,meta,"");view["capabilities"]["start_print"]=true;
  const auto problems=view["files"][0]["sliced"];
  assert(view["files"][0]["metadata_error"]==""&&problems.size()==3&&!problems[0].contains("tool_note"));
  assert(problems[1]["tool_note"]=="No slot"&&problems[1]["tool_problem"]=="T5 has no filament assigned."&&problems[1]["material"]=="Unknown");
  assert(problems[2]["tool_note"]=="Empty"&&problems[2]["tool_problem"]=="Slot 3 is empty.");
  App blocked(capture);blocked.print_options(true,false,true);blocked.update(view);blocked.event("file:"+name);
  assert(blocked.preview_state()["reason"]=="T5 has no filament assigned."&&!blocked.preview_state()["can_start"].get<bool>());
  blocked.event("map:5");blocked.event("choose:T6");
  assert(blocked.preview_state()["reason"]=="Slot 3 is empty."&&!blocked.preview_state()["can_start"].get<bool>());
  blocked.event("map:7");blocked.event("choose:T12");
  assert(blocked.preview_state()["reason"]==""&&blocked.preview_state()["can_start"].get<bool>());
  // Each blocked code in plain words with labels; an unknown code shows
  // nothing raw.
  const std::vector<std::array<std::string,4>>codes={
   {"unit_disconnected","ACE unit is disconnected.",native::ace_unit_name(base["units"],"ace0")+" is not connected.","Offline"},
   {"head_hand_loaded","Unload the hand-fed filament first.","Head 3 has hand-loaded filament; unload it first.","Busy"},
   {"new_code","Tool is blocked.","T7 can't be used right now.","Busy"}};
  for(const auto&code:codes){
   auto coded=high;coded["blocked_tools"]["7"]=code[1];coded["blocked_codes"]["7"]=code[0];
   view=native::project(status,coded,true,"ignored");native::project_preview(view,name,meta,"");view["capabilities"]["start_print"]=true;
   const auto row=view["files"][0]["sliced"][2];
   assert(row["tool_problem"]==code[2]&&row["tool_note"]==code[3]&&row["tool_problem"].get<std::string>().find(code[0])==std::string::npos);
   App app7(capture);app7.print_options(true,false,true);app7.update(view);app7.event("file:"+name);app7.event("map:5");app7.event("choose:T6");
   assert(app7.preview_state()["reason"]==code[2]&&!app7.preview_state()["can_start"].get<bool>());
  }
  assert(native::ace_unit_name(base["units"],"ace0")=="Rear ACE");
  {
   auto lettered=high;lettered["units"][0]["label"]="B";lettered["units"][0]["name"]="ace0";
   lettered["blocked_tools"]["7"]="ACE unit is disconnected.";lettered["blocked_codes"]["7"]="unit_disconnected";
   view=native::project(status,lettered,true,"ignored");native::project_preview(view,name,meta,"");
   assert(view["files"][0]["sliced"][2]["tool_problem"]=="ACE B is not connected.");
  }
  // T40: the openACE scan keeps two-digit body tools; a tool past the
  // published count is its own row, never selectable.
  {
   char tdir[]="/tmp/wmp-preview-t40-XXXXXX";assert(::mkdtemp(tdir));const std::string troot=tdir,tname="t40.gcode";
   {std::ofstream out(troot+"/"+tname,std::ios::binary);out<<"START_PRINT INITIAL_TOOL=3\nT3\nG1 X1 E1\nT40\nG1 X2 E1\n";}
   bool refused=false;try{native::inspect_file_tools(troot,tname,[]{return true;},Json(),31);}catch(const std::exception&){refused=true;}
   assert(refused); // the old openACE limit threw for T40 (whole-file message)
   refused=false;try{native::inspect_file_tools(troot,tname,[]{return true;});}catch(const std::exception&){refused=true;}
   assert(refused); // standalone stays 0-3
   const auto t40=native::inspect_file_tools(troot,tname,[]{return true;},Json(),99);
   assert(t40.at("wmp_used_tools")==Json::array({3,40}));
   ::unlink((troot+"/"+tname).c_str());::rmdir(tdir);
   Json m={{"filename",tname},{"size",t40["size"]},{"modified",t40["modified"]},{"filament_type","PLA"},{"wmp_used_tools",t40["wmp_used_tools"]}};
   view=base;native::project_preview(view,tname,m,"");view["capabilities"]["start_print"]=true;
   const auto row=view["files"][0]["sliced"][1];
   assert(view["files"][0]["metadata_error"]==""&&row["id"]=="40"&&row["out_of_range"]==true&&row["tool_note"]=="No tool");
   assert(row["tool_problem"]=="T40 is outside the 32 tools this printer has.");
   for(const auto&route:view["routes"])for(const auto&allowed:route["sliced_rows"])assert(allowed!="40");
   App app40(capture);app40.print_options(true,false,true);app40.update(view);app40.event("file:"+tname);
   app40.event("map:40");app40.event("choose:T6");
   assert(app40.preview_state()["reason"]=="T40 is outside the 32 tools this printer has."&&!app40.preview_state()["can_start"].get<bool>());
   auto smaller=high;smaller["capabilities"]["max_virtual_tools"]=8;
   view=native::project(status,smaller,true,"ignored");native::project_preview(view,tname,m,"");
   assert(view["files"][0]["sliced"][1]["tool_problem"]=="T40 is outside the 8 tools this printer has.");
  }
  // Unreadable files keep a plain whole-file reason.
  view=base;native::project_preview(view,name,Json::object(),"Unsupported tool command; review the sliced tool selection. Review this file before printing.");
  App range(capture);range.update(view);range.event("file:"+name);
  assert(range.preview_state()["reason"]=="This file uses tools the printer can't map."&&!range.preview_state()["can_start"].get<bool>());
  view=base;native::project_preview(view,name,Json::object(),"File metadata unavailable");
  App unread(capture);unread.update(view);unread.event("file:"+name);
  assert(unread.preview_state()["reason"]=="This file's filament information can't be read."&&!unread.preview_state()["can_start"].get<bool>());
 }
 // openACE Start preparation preserves virtual routing; never translates T7
 // into physical h2 or writes the vendor box_modify map.
 {
  auto context=mapped;context["files"][0]["sliced"]=Json::array({context["files"][0]["sliced"][0]});
  Json args={{"file","part.gcode"},{"routes",{{"0","T7"}}},{"options",{{"leveling",true},{"timelapse",false}}}};
  auto prepared=openace_print_request(context,args);
  assert(prepared["command"]=="SDCARD_PRINT_FILE FILENAME=\"part.gcode\" OPENACE_MAP=\"[[0,7]]\"");
  assert(prepared["pairs"]==Json::array({Json::array({0,7})}));
  assert(prepared["session"]==context["session"]&&prepared["file_identity"]==context["files"][0]["file_identity"]);
  auto refuses=[&](Json state,Json request){bool failed=false;try{(void)openace_print_request(state,request);}catch(const std::exception&){failed=true;}assert(failed);};
  auto invalid=context;invalid["fresh"]=false;refuses(invalid,args);
  invalid=context;invalid["owner"]="standalone";refuses(invalid,args);
  invalid=context;invalid["job"]["state"]="paused";refuses(invalid,args);
  invalid=context;invalid["routes"][0]["eligible"]=false;refuses(invalid,args);
  invalid=context;invalid["sources"]=Json::array();refuses(invalid,args);
  invalid=context;invalid["routes"][0]["tool"]=2;refuses(invalid,args);
  invalid=context;invalid["routes"].push_back(invalid["routes"][0]);refuses(invalid,args);
  invalid=context;invalid["files"][0]["file_identity"]["size"]=0;refuses(invalid,args);
  auto wrong=args;wrong["routes"]["1"]="T7";refuses(context,wrong);
  for(const auto&path:{"../part.gcode","part.gcode;G28","part\nG28","part\".gcode","part#.gcode"}){wrong=args;wrong["file"]=path;refuses(context,wrong);}
  // All 32 sliced indices are supported, sorted numerically rather than by
  // string key; aliases are preserved and may share a destination.
  auto many=context;many["files"][0]["sliced"]=Json::array();many["routes"][0]["sliced_rows"]=Json::array();wrong=args;wrong["routes"]=Json::object();
  for(int i=31;i>=0;--i){auto key=std::to_string(i);many["files"][0]["sliced"].push_back({{"id",key}});many["routes"][0]["sliced_rows"].push_back(key);wrong["routes"][key]="T7";}
  prepared=openace_print_request(many,wrong);assert(prepared["pairs"].size()==32);
  for(int i=0;i<32;++i)assert(prepared["pairs"][i]==Json::array({i,7}));
  many["files"][0]["sliced"][0]["id"]="01";refuses(many,wrong);
 }
 ace["default_tool_map"]["9"]=ace["default_tool_map"]["7"];
 auto two_aliases=native::project(status,ace,true,"ignored");native::project_preview(two_aliases,"part.gcode",metadata,"");
 App aliases(backend);aliases.update(two_aliases);aliases.event("file:part.gcode");aliases.event("map:0");aliases.event("route-source:ace0:1");assert(picker_modal(aliases)=="routes");aliases.event("choose:T9");assert(picker_modal(aliases).empty());
 ace["default_tool_map"].erase("9");
 ace["blocked_tools"]={{"7","head holds hand-loaded filament"}};auto blocked=native::project(status,ace,true,"ignored");native::project_preview(blocked,"part.gcode",metadata,"");assert(!blocked["routes"][0]["eligible"].get<bool>());assert(blocked["routes"][0]["sliced_rows"].empty());assert(mapped["revision"]!=blocked["revision"]);
 ace["blocked_tools"]=Json::object();ace["devices"]["units"]["ace0"]["connected"]=false;auto disconnected=native::project(status,ace,true,"ignored");assert(!disconnected["routes"][0]["eligible"].get<bool>());
 // A new file/routing revision dismisses an open selector and rejects queued taps.
 App changing(backend);changing.update(standalone);changing.event("file:part.gcode");changing.event("map:0");assert(picker_modal(changing)=="sources");
 auto replacement_context=standalone;replacement_context["revision"]="replacement-file";changing.update(replacement_context);assert(picker_modal(changing).empty());
 changing.event("choose:head:h2");assert(changing.preview_state()["rows"][0]["route"].is_null());
 changing.event("map:0");changing.event("choose:head:h2");assert(changing.preview_state()["rows"][0]["route"]["label"]=="Head 3 · External");
 changing.event("map:missing-row");assert(picker_modal(changing).empty());
 // Losing freshness also prevents a selection from an already open chooser.
 changing.event("map:0");replacement_context["fresh"]=false;changing.update(replacement_context);changing.event("choose:head:h2");assert(picker_modal(changing)=="sources");

}
