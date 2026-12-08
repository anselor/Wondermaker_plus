// Part of native_lifecycle.cpp (included there, one translation unit).
// DONE on a failed idle openACE Load/Unload sends
// OPENACE_RECOVER HEAD=<head> CLEAR_PAUSE=1 when openace_ui.attention names
// that head, no openACE job is active and no print is running or paused.

static void openace_done_recover_tests(char**argv){
 std::string root=argv[1];root=root.substr(0,root.find("client-preload/"));
 Json running;{std::ifstream in(root+"tests/fixtures/openace/openace_progress.running.json");assert(in);in>>running;}
 const auto head=running.at("operation").at("head").get<std::string>();
 assert(head=="h1");
 Json attention;{std::ifstream in(root+"tests/fixtures/openace/openace_ui.unload_stuck.json");assert(in);Json ui;in>>ui;attention=ui.at("attention");}
 assert(attention.at("code")=="unload_stuck"&&attention.at("head")==head&&attention.at("resume")==true);
 const auto status=[&](const Json&progress,const std::string&job){
  return Json{{"fresh",true},{"owner","openace"},{"session",progress.at("session")},{"job",{{"state",job}}},
   {"heads",Json::array({{{"id","h0"}},{{"id","h1"}}})},{"sources",Json::array()},
   {"ace_job",{{"active",false}}},{"openace_ui_attention",attention},{"openace_progress",progress}};
 };
 const auto done=[]()->fake::Node*{for(const auto&n:fake::nodes)if(n->live&&n->text=="DONE")return n->parent;return nullptr;};
 // One idle unload that fails with unload_stuck; change() adjusts the failed status.
 const auto run=[&](const std::string&id,const std::function<void(Json&)>&change,const std::string&job){
  std::vector<std::string> sent;
  OpenAceActivity view;view.recover=[&](const std::string&script){sent.push_back(script);return true;};
  auto progress=running;progress["operation"]["id"]=id;progress["operation"]["kind"]="unload";
  view.navigation("main_page");
  view.update(status(progress,job),true,"");assert(view.active());
  progress["operation"]["result"]="failed";progress["operation"]["message"]=attention.at("message");
  auto failed=status(progress,job);change(failed);
  view.update(failed,true,"");
  auto*button=done();assert(button);
  fake::send(button,7);assert(!view.active()); // DONE closes in every case.
  if(auto*again=done())fake::send(again,7);
  view.update(failed,true,"");assert(!view.active());
  if(auto*again=done())fake::send(again,7);
  return sent;
 };
 const auto keep=[](Json&){};
 {const auto sent=run("oa-done-1",keep,"standby");
  assert(sent.size()==1&&sent[0]=="OPENACE_RECOVER HEAD=h1 CLEAR_PAUSE=1");}
 {const auto sent=run("oa-done-2",[](Json&d){d["openace_ui_attention"]["head"]="h2";},"standby");assert(sent.empty());}
 {const auto sent=run("oa-done-3",keep,"paused");assert(sent.empty());}
 {const auto sent=run("oa-done-4",keep,"printing");assert(sent.empty());}
 {const auto sent=run("oa-done-5",[](Json&d){d["openace_ui_attention"]=nullptr;},"standby");assert(sent.empty());}
 {const auto sent=run("oa-done-6",[](Json&d){d.erase("openace_ui_attention");},"standby");assert(sent.empty());}
 {const auto sent=run("oa-done-7",[](Json&d){d["ace_job"]["active"]=true;},"standby");assert(sent.empty());}
 // The script text alone.
 {auto d=status(running,"standby");Json a={{"result","stopped"},{"head","h1"}};
  assert(openace_done_recover(d,a)=="OPENACE_RECOVER HEAD=h1 CLEAR_PAUSE=1");
  a["result"]="complete";assert(openace_done_recover(d,a).empty());
  a["result"]=nullptr;assert(openace_done_recover(d,a).empty());}
}
