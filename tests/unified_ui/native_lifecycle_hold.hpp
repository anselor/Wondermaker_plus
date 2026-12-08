// Part of native_lifecycle.cpp (included there, one translation unit).
// RB-15 start-up hold: heater and jog sends go through openACE's hold lend.
struct HoldWire : Http {
 std::mutex gate;std::vector<std::pair<std::string,Json>>posts;std::string reply=R"({"result":{"accepted":true,"reason":""}})";
 std::string post(const std::string&path,const std::string&body)override{
  std::lock_guard<std::mutex>lock(gate);posts.push_back({path,Json::parse(body)});
  if(path=="/printer/openace/hold")return reply;
  return R"({"result":"ok"})";
 }
 void set(const std::string&value){std::lock_guard<std::mutex>lock(gate);reply=value;}
 std::size_t count(){std::lock_guard<std::mutex>lock(gate);return posts.size();}
 std::pair<std::string,Json>at(std::size_t i){std::lock_guard<std::mutex>lock(gate);return posts.at(i);}
};

// openace_ui with a start-up hold on Head 3, reporting the given features.
static Json hold_projection(const std::vector<std::string>&features){
 Json ui={{"session","4"},{"config_revision",2},{"busy",nullptr},{"units",Json::array()},{"heads",Json::array()},
  {"tools",Json::object()},{"attention",nullptr},{"features",features},
  {"job",{{"active",true},{"paused_tool",2},{"resuming",nullptr},
   {"hold",{{"id","fil-1-2"},{"state","holding"},{"macro","START_PRINT"},{"tool",2},{"head","Head 3"},
            {"source","A1"},{"reason","Feed failed."},{"actions",Json::array({"resume","cancel","run"})}}}}}};
 return project(Json{{"extruder2",Json::object()},{"print_stats",{{"state","paused"}}}},openace_ui_projection(ui),true,"session");
}

static void hold_lend_tests(){
 HoldWire wire;Http status;Port clock;clock.now=10000;wmp_openace::UiChannel channel;Runtime runtime(status,clock,channel);
 runtime.enable_background(wire,wire,wire);
 auto*page=fake::make(fake::screen);auto*content=fake::make(page);content->w=670;content->h=340;
 StockFilamentWidgets widgets;widgets.content=content;widgets.count=4;
 for(auto&slot:widgets.slots){slot.card=fake::make(content);slot.number=fake::make(slot.card);slot.colour=fake::make(slot.card);slot.material=fake::make(slot.card);slot.material_label=fake::make(slot.material);}
 RuntimeReceiptTest::attach(runtime,widgets,page,fake::make(content),fake::make(content));
 Json state={{"fresh",true},{"owner","openace"},{"session","ace"},{"revision","rev"},
  {"print_helper_session","helper"},{"extruder_service_session","helper"},{"job",{{"state","paused"}}},
  {"capabilities",{{"step",true}}},{"step_reverse",true},{"attachment",{{"state","attached"},{"head","h2"}}},
  {"heads",Json::array({{{"id","h2"},{"can_extrude",true}}})}};
 // An int-2 openACE reports step_message and start_hold: its hold is read.
 state["openace_hold"]=hold_projection({"feed_unit","step_message","start_hold"}).at("openace_hold");
 RuntimeReceiptTest::tool_context(runtime,state,clock.now);
 auto settle=[&](const std::string&sentinel,std::size_t posts){
  test_wait([&]{return wire.count()==posts&&RuntimeReceiptTest::off_message(runtime)!=sentinel;});
 };
 // Heater target in a hold: SET_HEATER_TEMPERATURE through the lend, success shows nothing.
 RuntimeReceiptTest::set_off_message(runtime,"sentinel");
 assert(RuntimeReceiptTest::temperature(runtime,Json::object(),220));settle("sentinel",1);
 assert(wire.at(0).first=="/printer/openace/hold");
 assert(wire.at(0).second==Json::parse(R"({"id":"fil-1-2","action":"run","command":"SET_HEATER_TEMPERATURE","params":{"HEATER":"extruder2","TARGET":"220"}})"));
 assert(RuntimeReceiptTest::off_message(runtime).empty()&&RuntimeReceiptTest::tool_notice(runtime).empty());
 // Retract on the held head: OPENACE_JOG with a signed MM.
 RuntimeReceiptTest::tool_action(runtime,"step:10");
 RuntimeReceiptTest::set_off_message(runtime,"sentinel");
 RuntimeReceiptTest::tool_action(runtime,"retract");settle("sentinel",2);
 assert(wire.at(1).second==Json::parse(R"({"id":"fil-1-2","action":"run","command":"OPENACE_JOG","params":{"HEAD":"h2","MM":"-10"}})"));
 assert(RuntimeReceiptTest::off_message(runtime).empty()&&RuntimeReceiptTest::tool_receipt(runtime).empty());
 // A refusal shows its reason; a Klipper error after an accepted run shows the error.
 wire.set(R"({"result":{"accepted":false,"reason":"the start-up hold is busy; try again"}})");
 RuntimeReceiptTest::tool_action(runtime,"extrude");settle("",3);
 assert(wire.at(2).second["params"]==Json::parse(R"({"HEAD":"h2","MM":"10"})"));
 assert(RuntimeReceiptTest::off_message(runtime)=="Head 3 extrude was refused: the start-up hold is busy; try again");
 wire.set(R"({"result":{"accepted":true,"reason":"","error":"Extrude below minimum temp"}})");
 RuntimeReceiptTest::set_off_message(runtime,"");
 assert(RuntimeReceiptTest::temperature(runtime,Json::object(),0));settle("",4);
 assert(RuntimeReceiptTest::off_message(runtime)=="Head 3 heater change failed: Extrude below minimum temp");
 // Transport failure and a non-JSON reply are plain lines.
 wire.set("not json");RuntimeReceiptTest::set_off_message(runtime,"");
 RuntimeReceiptTest::tool_action(runtime,"extrude");settle("",5);
 assert(RuntimeReceiptTest::off_message(runtime)=="Head 3 extrude could not be confirmed. Check the head.");
 wire.set(R"({"result":{"accepted":true,"reason":""}})");
 // The id comes from the snapshot current at the press.
 state["openace_hold"]["id"]="fil-1-3";RuntimeReceiptTest::tool_context(runtime,state,clock.now);
 RuntimeReceiptTest::set_off_message(runtime,"sentinel");
 assert(RuntimeReceiptTest::temperature(runtime,Json::object(),215));settle("sentinel",6);
 assert(wire.at(5).second["id"]=="fil-1-3"&&wire.at(5).second["params"]["TARGET"]=="215");
 // Another head is held: the jog and other G-code controls refuse locally, nothing is posted.
 state["openace_hold"]["head"]="Head 1";RuntimeReceiptTest::tool_context(runtime,state,clock.now);
 for(const auto*action:{"extrude","retract","take-dock","load","unload","nozzle"}){
  RuntimeReceiptTest::tool_action(runtime,action);
  assert(RuntimeReceiptTest::tool_notice(runtime)=="Head 1 is held at start-up. Press Resume or Stop.");
 }
 assert(wire.count()==6&&RuntimeReceiptTest::tool_receipt(runtime).empty()&&!RuntimeReceiptTest::nozzle_active(runtime));
 // Stock heater commands go through the lend: the bed on its own key, results as a screen notice.
 assert(runtime.route_stock_heater("M140 S60"));test_wait([&]{return wire.count()==7;});
 assert(wire.at(6).first=="/printer/openace/hold");
 assert(wire.at(6).second==Json::parse(R"({"id":"fil-1-3","action":"run","command":"SET_HEATER_TEMPERATURE","params":{"HEATER":"heater_bed","TARGET":"60"}})"));
 assert(runtime.route_stock_heater("SET_HEATER_TEMPERATURE HEATER=extruder1 TARGET=200"));test_wait([&]{return wire.count()==8;});
 assert(wire.at(7).second["params"]==Json::parse(R"({"HEATER":"extruder1","TARGET":"200"})"));
 assert(!runtime.route_stock_heater("G28")&&!runtime.route_stock_heater("SET_HEATER_TEMPERATURE HEATER=chamber TARGET=40"));
 wire.set(R"({"result":{"accepted":false,"reason":"the start-up hold is busy; try again"}})");
 assert(runtime.route_stock_heater("M140 S0"));
 test_wait([&]{return !RuntimeReceiptTest::maintenance_refusal(runtime).empty();});
 assert(wire.count()==9&&RuntimeReceiptTest::maintenance_refusal(runtime)=="Bed heater change was refused: the start-up hold is busy; try again");
 RuntimeReceiptTest::clear_refusal(runtime);wire.set(R"({"result":{"accepted":true,"reason":""}})");
 // A WM+ filament edit sent as OPENACE_SET_FILAMENT goes through the lend with its own words.
 const Json raw={{"session_id",4},{"editor",{{"write_fence",1},{"session","4"},{"revision",7},
  {"heads",{{"h2",{{"filament",Json::object()}}}}}}}};
 const Json draft={{"kind","external"},{"head","h2"},
  {"identity",{{"material","PLA"},{"color","#11AA55"},{"brand","Generic"},{"nozzle_temp",215}}}};
 RuntimeReceiptTest::set_off_message(runtime,"sentinel");
 auto receipt=RuntimeReceiptTest::ace_submit(runtime,raw,{"save_identity","rev","openace",{{"draft",draft}}});
 assert(receipt.state=="complete"&&receipt.id.empty());settle("sentinel",10);
 assert(wire.at(9).second==Json::parse(R"({"id":"fil-1-3","action":"run","command":"OPENACE_SET_FILAMENT","params":
  {"HEAD":"h2","MATERIAL":"PLA","COLOR":"11AA55","TEMP":"215","VENDOR":"Generic","EXPECT_SESSION":"4","EXPECT_REVISION":"7"}})"));
 // A value the lend cannot carry is refused here.
 auto spaced=draft;spaced["identity"]["brand"]="Polymaker Pro";
 receipt=RuntimeReceiptTest::ace_submit(runtime,raw,{"save_identity","rev","openace",{{"draft",spaced}}});
 assert(receipt.state=="refused"&&receipt.message=="Filament settings change was not sent: VENDOR cannot be sent to the held print.");
 // Other edits and the dryer are refused during the hold; nothing is posted.
 const std::string refusal="openACE is holding the print at start-up. Press Resume or Stop first.";
 receipt=RuntimeReceiptTest::ace_held(runtime,"OPENACE_RENAME_UNIT UNIT=\"ace0\" NAME=\"Left\"");
 assert(receipt.state=="refused"&&receipt.message==refusal);
 receipt=RuntimeReceiptTest::settings_submit(runtime,{"save_identity","rev","openace",{{"draft",draft}}});
 assert(receipt.state=="refused"&&receipt.message==refusal);
 runtime.enable_dryer(wire);
 assert(!RuntimeReceiptTest::dryer(runtime)&&RuntimeReceiptTest::tool_notice(runtime)==refusal);
 assert(wire.count()==10);
 // An openACE without start_hold: its hold is not projected, Resume retries as
 // before, and the heater and the jog use their usual G-code paths.
 auto older=hold_projection({"feed_unit"});
 assert(!older.contains("openace_hold")&&older["openace_step_message"]==false);
 older["fresh"]=true;older["recovery_tool_retry"]={{"message",""}};assert(resume_command_for(older)=="WMP_RECOVERY_RETRY_TOOL");
 state.erase("openace_hold");RuntimeReceiptTest::tool_context(runtime,state,clock.now);
 assert(!runtime.route_stock_heater("M140 S60")&&RuntimeReceiptTest::ace_held(runtime,"OPENACE_DRY UNIT=ace0").state.empty());
 assert(RuntimeReceiptTest::settings_submit(runtime,{"save_identity","rev","openace",{{"draft",draft}}}).message!=refusal);
 state["job"]["state"]="idle";RuntimeReceiptTest::tool_context(runtime,state,clock.now);
 RuntimeReceiptTest::set_off_message(runtime,"sentinel");
 assert(RuntimeReceiptTest::temperature(runtime,Json::object(),210));settle("sentinel",11);
 assert(wire.at(10).first=="/printer/gcode/script"&&wire.at(10).second["script"]=="SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=210");
 RuntimeReceiptTest::tool_action(runtime,"extrude");assert(!RuntimeReceiptTest::tool_receipt(runtime).empty());
 HoldWire jog;RuntimeReceiptTest::deliver_tool(runtime,jog);
 assert(jog.count()==1&&jog.at(0).first=="/printer/gcode/script"&&
        jog.at(0).second["script"].get<std::string>().compare(0,37,"WMP_EXTRUDER_SERVICE HEAD=2 MM=10 ID=")==0);
 fake::del(page);
}
