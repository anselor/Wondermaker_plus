// Part of native_lifecycle.cpp (included there, one translation unit).
// A start-up load inside print preparation shows one panel: the preparation
// list with openACE's step line and one STOP in its header, which ends the
// print. Outside a print the openACE activity view opens with its own STOP.
struct PostLog : Http {
 std::vector<std::pair<std::string,Json>>posts;
 std::string post(const std::string&path,const std::string&body)override{posts.push_back({path,Json::parse(body)});return R"({"result":"ok"})";}
};
static void prep_activity_tests(char**argv,Port&port){
 std::string root=argv[1];root=root.substr(0,root.find("client-preload/"));
 Json running;{std::ifstream in(root+"tests/fixtures/openace/openace_progress.running.json");in>>running;}
 running["operation"]["message"]="Feeding A2 to Head 2";running["operation"]["step"]="feed";
 const auto session=running.at("session");
 auto status=[&](const std::string&job,bool preparing){
  Json data={{"fresh",true},{"owner","openace"},{"session",session},{"job",{{"state",job}}},{"openace_step_message",true},
   {"heads",Json::array({{{"id","h0"}},{{"id","h1"}}})},
   {"sources",Json::array({{{"id","ace0:1"},{"unit","ace0"},{"slot",1},{"label","A2"},{"kind","ace"}}})},
   {"openace_progress",running}};
  if(preparing)data["print_preparation"]={{"active",true},{"id","job-1"},{"phase","initial_tool"},
   {"steps",Json::array({{{"phase","homing"},{"label","Home printer"}},{{"phase","initial_tool"},{"label","Select initial tool"}},
    {{"phase","nozzle"},{"label","Heat print nozzle"}}})},
   {"initial_tool",{{"session",session},{"tool",2},{"previous","old"}}}};
  return data;
 };
 // Earlier tests and runtimes leave their views on the fake screen: count
 // only nodes created since baseline.
 auto baseline=fake::nodes.size();
 const auto shown=[&baseline](const std::string&text){
  std::vector<fake::Node*>out;
  for(auto i=baseline;i<fake::nodes.size();++i){const auto&n=fake::nodes[i];if(!n->live||n->text!=text||(n->flags&1))continue;
   bool visible=true;for(auto*p=n->parent;p;p=p->parent)if(p->flags&1)visible=false;
   if(visible)out.push_back(n.get());
  }
  return out;
 };
 const auto key="openace:"+running["operation"].value("id","");
 PostLog wire;
 {
  wmp_openace::UiChannel channel;Runtime runtime(wire,port,channel);
  std::vector<std::string>stock,commands;
  runtime.set_stock_navigation([&](const char*name){stock.push_back(name);});
  runtime.set_calibration_sender([&](const std::string&command){commands.push_back(command);return true;});
  runtime.print_preparation_navigation("main_page");
  RuntimeReceiptTest::publish(runtime,status("printing",true));runtime.gui_step();
  // One panel: no openACE activity view or print-page card, no second STOP.
  assert(!RuntimeReceiptTest::activity_shown(runtime));
  assert(shown("Loading A2 into Head 2…").empty()&&shown("Swapping Head 2 to A2…").empty());
  assert(shown("Preparing print").size()==1&&shown("STOP").size()==1&&shown("CLOSE").size()==1);
  // openACE's step sentence is the preparation's step line.
  assert(shown("Load filament - Head 2").size()==1&&shown("Feeding A2 to Head 2").size()==1);
  // STOP sits in the header ActionBar: top of the preparation view, left of CLOSE.
  auto*stop=shown("STOP")[0]->parent,*close=shown("CLOSE")[0]->parent,*shell=stop->parent;
  assert(close->parent==shell&&stop->y==0&&close->y==0&&stop->h>=48);
  assert(stop->x+ActionBar::default_width+ActionBar::gap==close->x&&close->x+close->w<=shell->w);
  assert(shell->parent==fake::screen&&shell->x==90&&shell->y==110);
  // The status bar entry for the load returns to print preparation.
  assert(RuntimeReceiptTest::running(runtime).find(key));
  RuntimeReceiptTest::open_running(runtime,key);
  assert(!stock.empty()&&stock.back()=="main_page");
  RuntimeReceiptTest::publish(runtime,status("printing",true));runtime.gui_step();
  assert(!RuntimeReceiptTest::activity_shown(runtime)&&shown("STOP").size()==1&&shown("Preparing print").size()==1);
  // CLOSE leaves VIEW PROGRESS; the load still opens no second panel.
  fake::send(close,7);runtime.gui_step();
  assert(shown("Preparing print").empty()&&!RuntimeReceiptTest::activity_shown(runtime)&&shown("STOP").empty());
  RuntimeReceiptTest::open_running(runtime,key);
  RuntimeReceiptTest::publish(runtime,status("printing",true));runtime.gui_step();
  assert(shown("Preparing print").size()==1&&shown("STOP").size()==1&&!RuntimeReceiptTest::activity_shown(runtime));
  // STOP takes the print-cancel path: CANCEL_PRINT, no openACE abort.
  fake::send(shown("STOP")[0]->parent,7);
  assert(commands==std::vector<std::string>{"CANCEL_PRINT"});
  RuntimeReceiptTest::deliver_standalone(runtime,wire);assert(wire.posts.empty());
  // After preparation, a print's tool change shows the print-page card again.
  RuntimeReceiptTest::publish(runtime,status("printing",false));runtime.gui_step();
  assert(RuntimeReceiptTest::activity_shown(runtime)&&shown("STOP").size()==1&&shown("Preparing print").empty());
 }
 {
  // Outside a print: the activity view opens; its STOP sends the openACE abort.
  baseline=fake::nodes.size();
  wmp_openace::UiChannel channel;Runtime runtime(wire,port,channel);
  std::vector<std::string>commands;runtime.set_calibration_sender([&](const std::string&command){commands.push_back(command);return true;});
  RuntimeReceiptTest::publish(runtime,status("standby",false));runtime.gui_step();
  assert(RuntimeReceiptTest::activity_shown(runtime)&&shown("Loading A2 into Head 2…").size()==1&&shown("STOP").size()==1);
  fake::send(shown("STOP")[0]->parent,7);
  RuntimeReceiptTest::deliver_standalone(runtime,wire);
  assert(commands.empty()&&wire.posts.size()==1&&wire.posts[0].first=="/printer/openace/abort");
  assert(wire.posts[0].second.value("id","")==running["operation"].value("id","")&&wire.posts[0].second.value("intent","")=="stop");
  // A failed load offers DONE to close the view.
  auto failed=status("standby",false);failed["openace_progress"]["operation"]["result"]="failed";
  failed["openace_progress"]["operation"]["message"]="Filament did not reach Head 2.";
  RuntimeReceiptTest::publish(runtime,failed);runtime.gui_step();
  assert(shown("DONE").size()==1);fake::send(shown("DONE")[0]->parent,7);
  assert(!RuntimeReceiptTest::activity_shown(runtime));
 }
}
