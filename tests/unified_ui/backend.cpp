// SPDX-License-Identifier: GPL-3.0-or-later
#include "openace_backend.hpp"
#include <cassert>
#include <fstream>
using namespace wmp_ui;
struct ManagementHttp : wmp_openace::HttpPort {
 Json status;int posts=0;std::string sent;
 std::string get(const std::string&)override{return Json{{"result",{{"status",{{"openace",status}}}}}}.dump();}
 std::string post(const std::string&path,const std::string&body)override{assert(path=="/printer/gcode/script");++posts;sent=Json::parse(body).at("script");return "{\"result\":\"ok\"}";}
};
int main(int argc,char**argv){
 assert(argc==2);std::ifstream input(argv[1]);Json raw;input>>raw;
 wmp_openace::UiChannel channel;OpenAceBackend backend(channel);backend.update(raw,"rev",true);
 for(const auto&entry:std::map<std::string,std::string>{{"unit_add_expect_context","adopt"},{"identity_settings","save_identity"},{"version","save_unit"}}){
  auto unsupported=raw;unsupported["management"]["capabilities"].erase(entry.first);
  backend.update(unsupported,"rev",true);
  assert(!backend.unavailable(entry.second).empty());
  assert(backend.submit({entry.second,"rev","openace",Json::object()}).state=="refused");
  assert(backend.unavailable("save_assignments").empty()); // Separate helper mapping contract.
 }
 backend.update(raw,"rev",true);
 Json draft={{"id","external:h0"},{"kind","external"},{"head","h0"},{"identity",{{"brand","Maker Co"},{"material","PLA"},{"color","#334455"}}}};
 Request edit={"save_identity","rev","openace",{{"draft",draft}}};
 auto receipt=backend.submit(edit);assert(receipt.state=="pending");auto q=channel.take();
 assert(q.command.find("OPENACE_SET_FILAMENT HEAD=\"h0\"")!=std::string::npos);
 assert(q.command.find("TEMP=210")!=std::string::npos&&q.command.find("COLOR=334455")!=std::string::npos);assert(q.command.find("VENDOR=\"Maker Co\"")!=std::string::npos);
 assert(backend.submit(edit).state=="refused");channel.settle(q.ticket);
 edit.arguments["draft"]["identity"]["brand"]="Generic";assert(backend.submit(edit).state=="pending");q=channel.take();assert(q.request["fields"]["vendor"]=="Generic");assert(q.command.find("VENDOR=\"Generic\"")!=std::string::npos);channel.settle(q.ticket);edit.arguments["draft"]["identity"]["brand"]="Maker Co";
 edit.arguments["draft"]["identity"]["material"]="ABS";assert(backend.submit(edit).state=="pending");q=channel.take();assert(q.command.find("TEMP=250")!=std::string::npos&&q.command.find("TEMP_MIN=0 TEMP_MAX=0")!=std::string::npos);channel.settle(q.ticket);edit.arguments["draft"]["identity"]["material"]="PLA";
 // Every added built-in material offered by the shared editor has the same
 // service-temperature default as WM+'s standalone policy.
 for(const auto&entry:std::map<std::string,int>{{"PCTG",260},{"PA6",260},{"PA12",260},{"PP",240}}){
  edit.arguments["draft"]["identity"]["material"]=entry.first;
  assert(backend.submit(edit).state=="pending");q=channel.take();
  assert(q.request["fields"]["material"]==entry.first&&q.request["fields"]["nozzle_temp"]==entry.second);
  assert(q.request["fields"]["nozzle_temp_min"]==0&&q.request["fields"]["nozzle_temp_max"]==0);
  channel.settle(q.ticket);
 }
 edit.arguments["draft"]["identity"]["material"]="PLA";
 // Explicit service temperature is metadata only and respects the existing profile range.
 edit.arguments["draft"]["identity"]["nozzle_temp"]=215;
 assert(backend.submit(edit).state=="pending");q=channel.take();
 assert(q.command.find("TEMP=215")!=std::string::npos);
 assert(q.command.find("TEMP_MIN=190 TEMP_MAX=220")!=std::string::npos);
 assert(q.command.find("SET_HEATER_TEMPERATURE")==std::string::npos);channel.settle(q.ticket);
 for(const auto&invalid:Json::array({0,351,180,230,"215"})){
  edit.arguments["draft"]["identity"]["nozzle_temp"]=invalid;assert(backend.submit(edit).state=="refused");
 }
 edit.arguments["draft"]["identity"].erase("nozzle_temp");
 // A missing stored temperature must not erase same-material bounds.
 {
  auto bounded=raw;auto&values=bounded["management"]["identity_settings"]["h0"]["values"];
  values["nozzle_temp"]=0;values["nozzle_temp_min"]=190;values["nozzle_temp_max"]=230;
  backend.update(bounded,"rev",true);edit.arguments["draft"]["identity"]["nozzle_temp"]=210;
  assert(backend.submit(edit).state=="pending");q=channel.take();
  assert(q.command.find("TEMP=210")!=std::string::npos&&q.command.find("TEMP_MIN=190 TEMP_MAX=230")!=std::string::npos);channel.settle(q.ticket);
  values["material"]="Custom PLA";backend.update(bounded,"rev",true);
  edit.arguments["draft"]["identity"]["material"]="Custom PLA";
  assert(backend.submit(edit).state=="pending");q=channel.take();
  assert(q.command.find("TEMP=210")!=std::string::npos&&q.command.find("TEMP_MIN=190 TEMP_MAX=230")!=std::string::npos);channel.settle(q.ticket);
  // A known default outside retained bounds requires a custom value.
  values["material"]="PLA";values["nozzle_temp_max"]=210;backend.update(bounded,"rev",true);
  edit.arguments["draft"]["identity"]["material"]="PLA";edit.arguments["draft"]["identity"].erase("nozzle_temp");
  assert(backend.submit(edit).state=="refused");
  backend.update(raw,"rev",true);
 }
 // A configuration revision that moved since the screen was drawn does not refuse a save.
 edit.revision="old";assert(backend.submit(edit).state=="pending");q=channel.take();channel.settle(q.ticket);edit.revision="rev";
 edit.arguments["draft"]["head"]="h1";assert(backend.submit(edit).state=="pending");q=channel.take();assert(q.command.find("HEAD=\"h1\"")!=std::string::npos&&q.command.find("TEMP=220")!=std::string::npos);channel.settle(q.ticket);
 // ACE addresses use numeric slot from authoritative normalized source, not display index.
 raw["management"]["units"]["ace1"]=Json::object();raw["management"]["source_settings"]["ace1:0"]=Json::object();raw["management"]["identity_settings"]["ace1:0"]=raw["management"]["identity_settings"]["h0"];
 backend.update(raw,"rev",true);edit.arguments["draft"]={{"id","ace1:0"},{"kind","ace"},{"unit","ace1"},{"slot",0},{"identity",draft["identity"]}};
 receipt=backend.submit(edit);assert(receipt.state=="pending");q=channel.take();assert(q.command.find("UNIT=\"ace1\" SLOT=0")!=std::string::npos);channel.settle(q.ticket);
 // openACE clear filament: an unchanged clear colour goes back as RRGGBB00,
 // never the bare RGB that would record white.
 {
  auto clear=edit;auto&identity=clear.arguments["draft"]["identity"];identity["color"]="#FFFFFF";identity["transparent"]=true;
  assert(backend.submit(clear).state=="pending");q=channel.take();
  assert(q.command.find("COLOR=FFFFFF00 ")!=std::string::npos&&q.command==wmp_openace::management_command(raw,q.request));channel.settle(q.ticket);
  identity["color"]="#A0B0C0";assert(backend.submit(clear).state=="pending");q=channel.take();
  assert(q.command.find("COLOR=A0B0C000 ")!=std::string::npos);channel.settle(q.ticket);
  identity.erase("transparent");identity["color"]="#123456";assert(backend.submit(clear).state=="pending");q=channel.take();
  assert(q.command.find("COLOR=123456 ")!=std::string::npos);channel.settle(q.ticket);
  identity["color"]="#FFFFFF";identity["transparent"]=false;assert(backend.submit(clear).state=="pending");q=channel.take();
  assert(q.command.find("COLOR=FFFFFF ")!=std::string::npos);channel.settle(q.ticket);
  identity["transparent"]=nullptr;assert(backend.submit(clear).state=="pending");q=channel.take();
  assert(q.command.find("COLOR=FFFFFF ")!=std::string::npos);channel.settle(q.ticket);
  // Any opacity travels as RRGGBBAA; a solid 8-digit colour goes back as RRGGBB.
  identity.erase("transparent");identity["color"]="#12345680";assert(backend.submit(clear).state=="pending");q=channel.take();
  assert(q.command.find("COLOR=12345680 ")!=std::string::npos);channel.settle(q.ticket);
  identity["color"]="#123456ff";assert(backend.submit(clear).state=="pending");q=channel.take();
  assert(q.command.find("COLOR=123456 ")!=std::string::npos);channel.settle(q.ticket);
  for(const auto*good:{"FFFFFF80","#FFFFFFFF"})
   assert(wmp_openace::management_command(raw,{{"action","set_filament"},{"unit","ace1"},{"slot",0},{"fields",{{"material","PLA"},{"color",good}}}}).find("COLOR=FFFFFF")!=std::string::npos);
  // Other lengths and non-hex digits are refused.
  for(const auto*bad:{"FFFFF","FFFFFFF00","GGGGGG","#FFFFFFF"}){
   bool refused=false;
   try{(void)wmp_openace::management_command(raw,{{"action","set_filament"},{"unit","ace1"},{"slot",0},{"fields",{{"material","PLA"},{"color",bad}}}});}
   catch(const std::runtime_error&){refused=true;}
   assert(refused);
  }
  assert(wmp_openace::management_command(raw,{{"action","set_filament"},{"unit","ace1"},{"slot",0},{"fields",{{"material","PLA"},{"color","#ffffff00"}}}}).find("COLOR=ffffff00 ")!=std::string::npos);
 }
 // Rename with complete assignment inventory only; omitted or changed assignments refuse.
 raw["default_tool_map"]={{"0",{{"unit","ace1"},{"slot",0},{"head","h0"}}},{"1",{{"unit",nullptr},{"slot",nullptr},{"head","h1"}}}};
 backend.update(raw,"rev",true);Request rename={"save_unit","rev","openace",{{"draft",{{"id","ace1"},{"name","Front ACE"},{"assignments",{{"ace1:0","h0"}}}}}}};
 assert(backend.submit(rename).state=="pending");q=channel.take();assert(q.command=="OPENACE_RENAME_UNIT UNIT=\"ace1\" NAME=\"Front ACE\"");channel.settle(q.ticket);
 rename.arguments["draft"]["assignments"]=Json::object();assert(backend.submit(rename).state=="refused");rename.arguments["draft"]["assignments"]={{"ace1:0","h3"}};assert(backend.submit(rename).state=="refused");
 // Adoption retains the observation context; stale contexts cannot be queued.
 auto context=std::string(64,'a');raw["management"]["capabilities"]["unit_add_expect_context"]=1;raw["management"]["add_candidates"]=Json::array({{{"expect_context",context},{"usb_serial","device-test"}}});backend.update(raw,"rev",true);
 Request adopt={"adopt","rev","openace",{{"logical_name","ace2"},{"context",context}}};assert(backend.submit(adopt).state=="pending");q=channel.take();assert(q.command.find("EXPECT_CONTEXT="+context)!=std::string::npos);channel.settle(q.ticket);
 adopt.arguments["context"]=std::string(64,'b');assert(backend.submit(adopt).state=="refused");backend.update(raw,"rev",false);assert(backend.submit(edit).state=="refused");
 // A different ACE is a new unit: no screen action or typed request sends
 // OPENACE_UNIT_ACCEPT, even where a legacy producer still advertises it.
 raw["management"]["capabilities"]["unit_accept_expect_context"]=1;
 raw["management"]["units"]["ace1"]["accept_context"]=context;
 backend.update(raw,"rev",true);
 Request replacement={"accept_replacement","rev","openace",{{"logical_name","ace1"},{"context",context}}};
 assert(backend.submit(replacement).state=="refused"&&!channel.take().ticket);
 {
  bool refused=false;
  try{(void)wmp_openace::management_command(raw,{{"action","unit_accept"},{"unit","ace1"},{"context",context}});}
  catch(const std::runtime_error&){refused=true;}
  assert(refused);
 }
 // The unchanged worker must rebuild the extended typed request at delivery.
 wmp_openace::UiChannel delivery_channel;OpenAceBackend delivering(delivery_channel);ManagementHttp http;http.status=raw;
 wmp_openace::ScreenWorker worker(http,delivery_channel);delivering.update(raw,"delivery-rev",true);
 Request brand_edit={"save_identity","delivery-rev","openace",{{"draft",draft}}};brand_edit.arguments["draft"]["identity"]["brand"]="Generic";
 auto sent_receipt=delivering.submit(brand_edit);assert(sent_receipt.state=="pending");worker.poll(1000);worker.deliver(1000);
 assert(http.posts==1);assert(http.sent.find("VENDOR=\"Generic\"")!=std::string::npos);assert(http.sent.find("TEMP=210")!=std::string::npos);
 assert(delivery_channel.latest()->delivery.outcome==wmp_openace::Delivery::Replied);
 // Preserved profile data changing before delivery must prevent a stale write.
 const Json concurrent_changes={{"nozzle_temp",215},{"bed_temp",65},{"nozzle_temp_min",195},
  {"nozzle_temp_max",225},{"name","Updated spool"},{"line","Updated line"},
  {"color_name","Updated colour name"},{"spool_id",456}};
 std::uint64_t delivery_time=1800;
 for(auto change=concurrent_changes.begin();change!=concurrent_changes.end();++change){
  http.status=raw;
  sent_receipt=delivering.submit(brand_edit);assert(sent_receipt.state=="pending");
  http.status["management"]["identity_settings"]["h0"]["values"][change.key()]=change.value();
  worker.poll(delivery_time);worker.deliver(delivery_time);delivery_time+=800;
  assert(http.posts==1); // No stale whole-identity write reaches openACE.
  assert(delivery_channel.latest()->delivery.outcome==wmp_openace::Delivery::NotSent);
 }
 for(const auto&bad:{std::string("Bad;G28"),std::string("Bad\nG28"),std::string(65,'x')}){brand_edit.arguments["draft"]["identity"]["brand"]=bad;assert(delivering.submit(brand_edit).state=="refused");}

 // Atomic assignments use one WM+ helper command; no series of MAP/UNMAP
 // commands is emitted.
 raw["units"]=Json::array({{{"id","ace1"},{"name","Front ACE"}}});
 raw["capabilities"]["max_virtual_tools"]=32;
 backend.update(raw,"mapping-rev",true);
 Request mapping={"save_assignments","mapping-rev","openace",{{"helper_session","helper"},{"draft",{{"id","ace1"},{"name","Front ACE"},{"assignments",{{"ace1:0","h3"}}}}}}};
 mapping.arguments["edit"]=unit_tool_map_edit(raw,mapping.arguments.at("draft"));
 const auto map_receipt=backend.submit(mapping);if(map_receipt.state!="pending")throw std::runtime_error(map_receipt.message);q=channel.take();
 assert(q.command.find("WMP_TOOL_MAP_APPLY SESSION=helper ID=map-")==0);
 assert(q.command.find("OPENACE_MAP_TOOL")==std::string::npos&&q.command.find('\n')==std::string::npos);
 assert(q.request["edit"]["after"]["0"]["head"]=="h3");
 assert(q.request["edit"]["after"]["1"]==raw["default_tool_map"]["1"]);
 const auto first_request=q.request;channel.settle(q.ticket);
 // The edit is rebuilt from the draft against the current table; a stale
 // screen-side edit neither refuses nor overrides it.
 auto wrong_review=mapping;wrong_review.arguments["edit"]["after"]["0"]["head"]="h2";
 assert(backend.submit(wrong_review).state=="pending");
 {auto rebuilt=channel.take();assert(rebuilt.ticket&&rebuilt.request["edit"]["after"]["0"]["head"]=="h3");channel.settle(rebuilt.ticket);}
 assert(wmp_openace::management_command(raw,first_request)==q.command);
 auto newer=raw;newer["config_revision"]=raw.at("config_revision").get<int>()+1;
 bool refused=false;try{(void)wmp_openace::management_command(newer,first_request);}catch(const std::exception&){refused=true;}assert(refused);
 mapping.arguments["draft"]["name"]="Changed too";assert(backend.submit(mapping).state=="refused");
 Request refresh={"refresh_assignments","mapping-rev","openace",{{"record",{{"id",first_request["id"]},{"session","helper"},{"request",first_request["edit"]},{"state","unknown"},{"readback_allowed",true}}}}};
 assert(backend.submit(refresh).state=="pending");q=channel.take();
 assert(q.command=="WMP_TOOL_MAP_REFRESH SESSION=helper ID="+first_request.at("id").get<std::string>());channel.settle(q.ticket);
 refresh.arguments["record"]["readback_allowed"]=false;assert(backend.submit(refresh).state=="refused");
 // Larger atomic requests do not relax unrelated command queue limits.
 assert(channel.enqueue_management(Json{{"action","unit_rename"}},std::string(385,'x'),100)==0);
 auto oversized=first_request;oversized["extra"]=std::string(33793,'x');
 assert(channel.enqueue_management(oversized,"WMP_TOOL_MAP_APPLY",100)==0);

 auto modern=raw;
 modern.erase("management");
 modern["editor"]={{"slot_assign",1}};
 modern["physical_assignments"]=Json::object();
 Json assignments=Json::object();
 for(int index=0;index<4;++index){
  const auto key="ace1:"+std::to_string(index);
  modern["physical_assignments"][key]=nullptr;
  assignments[key]="h3";
 }
 mapping.arguments["draft"]={{"id","ace1"},{"name","Front ACE"},{"assignments",assignments}};
 mapping.arguments["edit"]=slot_assignment_edit(modern["session_id"],modern["config_revision"],
   modern["default_tool_map"],modern["physical_assignments"],mapping.arguments["draft"]);
 backend.update(modern,"mapping-rev",true);
 const auto adopted_map=backend.submit(mapping);
 if(adopted_map.state!="pending")throw std::runtime_error(adopted_map.message);
 q=channel.take();
 assert(q.request["edit"]["slots"].size()==4&&!q.request["edit"].contains("after"));
 assert(q.command==wmp_openace::management_command(modern,q.request));
 channel.settle(q.ticket);
 modern["config_revision"]=modern["config_revision"].get<int>()+1;
 backend.update(modern,"mapping-rev",true);
 assert(backend.submit(mapping).state=="pending");
 q=channel.take();
 assert(q.request["edit"]["config_revision"]==modern["config_revision"]);
 assert(q.request["edit"]["slots"]==mapping.arguments["edit"]["slots"]);
 channel.settle(q.ticket);
 // An openACE restart since the screen was drawn: the edit is rebuilt for
 // the current session rather than refused.
 modern["session_id"]=modern["session_id"].get<int>()+1;
 backend.update(modern,"mapping-rev",true);
 assert(backend.submit(mapping).state=="pending");
 q=channel.take();assert(q.ticket&&q.command==wmp_openace::management_command(modern,q.request));channel.settle(q.ticket);

 // The openACE editor path (OPENACE_SET_FILAMENT with EXPECT_SESSION) for a
 // slot and a hand-fed head: the same clear rule.
 {
  wmp_openace::UiChannel editor_channel;OpenAceBackend editor_backend(editor_channel);
  const Json editor_raw=Json::parse(R"({"session_id":4,"editor":{"write_fence":1,"session":"4","revision":7,
   "heads":{"h2":{"filament":{}}},
   "units":{"ace0":{"slots":[{"index":1,"filament":{"material":"PLA","color":"#FFFFFF","transparent":true}}]}}}})");
  editor_backend.update(editor_raw,"rev",true);
  Json slot={{"id","ace0:1"},{"kind","ace"},{"unit","ace0"},{"slot",1},{"identity",{{"brand","Generic"},{"material","PLA"},{"color","#FFFFFF"},{"transparent",true},{"nozzle_temp",210}}}};
  Json head={{"id","external:h2"},{"kind","external"},{"head","h2"},{"identity",slot["identity"]}};
  for(auto draft_case:{slot,head}){
   const std::string address=draft_case.value("kind","")=="ace"?"UNIT=\"ace0\" SLOT=1":"HEAD=\"h2\"";
   Request save={"save_identity","rev","openace",{{"draft",draft_case}}};
   assert(editor_backend.submit(save).state=="pending");auto e=editor_channel.take();
   assert(e.command=="OPENACE_SET_FILAMENT "+address+" MATERIAL=\"PLA\" COLOR=FFFFFF00 TEMP=210 VENDOR=\"Generic\" EXPECT_SESSION=4 EXPECT_REVISION=7");editor_channel.settle(e.ticket);
   save.arguments["draft"]["identity"].erase("transparent");save.arguments["draft"]["identity"]["color"]="#00FF00";
   assert(editor_backend.submit(save).state=="pending");e=editor_channel.take();
   assert(e.command.find(" COLOR=00FF00 ")!=std::string::npos);editor_channel.settle(e.ticket);
   save.arguments["draft"]["identity"]["color"]="#FFFFFF";save.arguments["draft"]["identity"]["transparent"]=false;
   assert(editor_backend.submit(save).state=="pending");e=editor_channel.take();
   assert(e.command.find(" COLOR=FFFFFF ")!=std::string::npos);editor_channel.settle(e.ticket);
  }
 }
}
