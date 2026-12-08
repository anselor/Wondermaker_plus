// Part of native_lifecycle.cpp (included there, one translation unit).
// Attention alerts (attention_status.hpp, attention_signal.hpp): the status
// projection, one wmp/attention/ack per alert episode on any touch, and Try
// again after a hand-fed Load timed out waiting for filament.
// Fixtures: tests/fixtures/attention/attention_status.json.

struct AttentionWire : Http {
 std::mutex mutex;std::vector<std::pair<std::string,std::string>>posts;
 std::string post(const std::string&path,const std::string&body)override{
  std::lock_guard<std::mutex>lock(mutex);posts.push_back({path,body});
  if(path==AttentionSignal::ack_path)return R"({"result":{"state":"ok"}})";
  return R"({"result":"ok"})";
 }
 std::vector<std::pair<std::string,std::string>> taken(){std::lock_guard<std::mutex>lock(mutex);auto out=posts;posts.clear();return out;}
 std::size_t count(){std::lock_guard<std::mutex>lock(mutex);return posts.size();}
};

static Json attention_fixture(char**argv,const std::string&name){
 std::string path=argv[1];path=path.substr(0,path.rfind("client-preload/"))+"tests/fixtures/attention/attention_status.json";
 std::ifstream in(path);assert(in);Json all;in>>all;assert(all.contains(name));return all.at(name);
}

static void attention_status_tests(char**argv){
 const auto alert=attention_status(attention_fixture(argv,"filament_h2"));
 assert(alert.at("known")==true&&alert.at("active")==true&&alert.at("owners")==Json::array({"filament:h2"})&&alert.at("shake")==true);
 const auto acked=attention_status(attention_fixture(argv,"acked"));
 assert(acked.at("known")==true&&acked.at("active")==false&&acked.at("waits")==Json::array({"filament:h2"}));
 assert(attention_status(attention_fixture(argv,"scrub_shake_off")).at("shake")==false);
 // A malformed or missing record is unknown and never alerting.
 for(const auto&raw:{attention_fixture(argv,"malformed"),Json(),Json::object()}){
  const auto none=attention_status(raw);assert(none.at("known")==false&&none.at("active")==false&&none.at("owners").empty());
 }
 // Projection: wmp_screen.attention (merged into wm_material), else printer.wmp_attention.
 const auto raw=attention_fixture(argv,"filament_h2");
 assert(project(Json{{"wm_material",{{"attention",raw}}}},Json::object(),false,"s").at("attention")==alert);
 assert(project(Json{{"wmp_attention",raw}},Json::object(),false,"s").at("attention")==alert);
 assert(project(Json::object(),Json::object(),false,"s").at("attention").at("known")==false);
 // The polled fallback may ask for printer.wmp_attention.
 assert(wmp_openace::UnifiedLoopbackHttp::allowed_query("/printer/objects/query?webhooks=state&wmp_attention"));
}

static void attention_ack_episode_tests(char**argv){
 const auto inactive=attention_status(attention_fixture(argv,"inactive"));
 const auto alert=attention_status(attention_fixture(argv,"filament_h2"));
 const auto acked=attention_status(attention_fixture(argv,"acked"));
 const auto more=attention_status(attention_fixture(argv,"filament_h2_and_pause"));
 AttentionAck ack;
 // No ack while nothing alerts.
 assert(!ack.step(inactive,false)&&!ack.step(inactive,true)&&!ack.alerting());
 // A touch in the tick the alert first reaches the screen was made before it.
 assert(!ack.step(alert,true)&&ack.alerting());
 // The first touch acks; later touches in the same episode do not.
 assert(ack.step(alert,true));
 assert(!ack.step(alert,true)&&!ack.step(alert,false)&&!ack.step(alert,true));
 // Klipper ends the alert, then alerts again (5 min re-alert): a new episode.
 assert(!ack.step(acked,true)&&!ack.alerting());
 assert(!ack.step(alert,false)&&ack.step(alert,true)&&!ack.step(alert,true));
 // Another wait joins while alerting: a new episode.
 assert(!ack.step(more,false)&&ack.step(more,true)&&!ack.step(more,true));
 // A failed post lets the next touch in the same episode try again.
 ack.failed();assert(ack.step(more,true)&&!ack.step(more,true));
}

// Every touch reaches LVGL unchanged (the inactive time is only read); a touch
// while an alert is active posts one {} to wmp/attention/ack.
static void attention_runtime_ack_tests(char**argv,Port&port){
 AttentionWire wire;wmp_openace::UiChannel channel;Runtime runtime(wire,port,channel);
 runtime.enable_attention(wire);
 auto data=preload_data(false);
 auto publish=[&](const std::string&scenario){data["attention"]=attention_status(attention_fixture(argv,scenario));RuntimeReceiptTest::publish(runtime,data);runtime.gui_step();};
 auto touch=[&]{fake::inactive_ms=0;runtime.gui_step();fake::inactive_ms=3600000;runtime.gui_step();};
 auto settle=[&]{std::this_thread::sleep_for(std::chrono::milliseconds(150));};
 fake::inactive_ms=3600000;
 publish("inactive");touch();touch();settle();assert(wire.count()==0);
 publish("filament_h2");runtime.gui_step();
 touch();assert(test_wait([&]{return wire.count()==1;}));
 touch();touch();settle();
 auto posts=wire.taken();
 assert(posts.size()==1&&posts[0].first=="/printer/wmp/attention/ack"&&posts[0].second=="{}");
 // Klipper took the ack: the wait stays, the alert ends. A re-alert is a new episode.
 publish("acked");touch();settle();assert(wire.count()==0);
 publish("filament_h2");runtime.gui_step();touch();assert(test_wait([&]{return wire.count()==1;}));
 touch();settle();assert(wire.taken().size()==1);
 // The status still shows the alert before Klipper's next update: no second post.
 publish("filament_h2");touch();settle();assert(wire.count()==0);
 fake::inactive_ms=3600000;
}

// A hand-fed Load that timed out: Klipper's message, TRY AGAIN next to DONE,
// one tap sends the same Load again with a new ID and no confirmation.
static void attention_retry_view_tests(char**argv){
 const auto failure=attention_fixture(argv,"insert_timeout");
 for(const bool offered:{true,false}){
  StockFilamentProcedure procedure;auto*parent=fake::make(fake::screen);parent->w=800;parent->h=480;
  Json data={{"owner","standalone"},{"session","attention-session"},{"revision","recipe"},{"identity_revision","identity"},{"fresh",true},
   {"job",{{"state","idle"}}},{"capabilities",{{"load",true},{"unload",true}}},
   {"heads",Json::array({{{"id","h2"},{"loaded",{{"state","empty"}}}}})},
   {"sources",Json::array({{{"id","external:h2"},{"head","h2"},{"available",true},{"name","External"}}})}};
  procedure.submit=[&](FilamentProcedureReview&){return Receipt{failure.at("id"),"pending","Heating nozzle"};};
  std::vector<Json>offers;unsigned serial=8;
  procedure.retry=[&](const Json&offer){offers.push_back(offer);return Receipt{"wm-1-1-"+std::to_string(serial++),"pending","Heating nozzle"};};
  assert(procedure.open(parent,data,"h2","load"));auto*root=parent->children.back();
  auto caption=[&](const std::string&text)->fake::Node*{for(auto*b:root->children)if(!(b->flags&1))for(auto*l:b->children)if(l->text==text)return b;return nullptr;};
  auto*card=root->children.back()->children.front();
  for(auto*b:card->children)for(auto*l:b->children)if(l->text=="Load"){fake::send(b,7);break;}
  assert(procedure.request()==failure.at("id").get<std::string>());
  assert(!caption("TRY AGAIN"));
  auto failed=data;failed["receipts"]={{failure.at("id"),{{"state","failed"},{"message","Operation stopped."}}}};
  failed["filament_operation"]=failure;
  if(!offered)failed["filament_operation"].erase("reason");
  procedure.update(failed);
  assert(caption("DONE"));
  if(!offered){assert(!caption("TRY AGAIN"));fake::del(parent);continue;}
  auto*again=caption("TRY AGAIN");assert(again&&again->h==34&&again->w==144);
  // Next to DONE, in the slot of the hidden CLOSE.
  assert(again->x+again->w+8==caption("DONE")->x);
  bool klipper_text=false;
  for(const auto&n:fake::nodes)if(n->live&&n->text==failure.at("message").get<std::string>())klipper_text=true;
  assert(klipper_text);
  fake::send(again,7);fake::send(again,7);
  assert(offers.size()==1&&offers[0]==failure.at("retry"));
  assert(procedure.request()=="wm-1-1-8"&&!caption("TRY AGAIN")&&!caption("DONE"));
  fake::del(parent);
 }
}

// The retry goes through the same request path as Load: exact G-code.
static void attention_retry_payload_tests(char**argv,Port&port){
 const auto failure=attention_fixture(argv,"insert_timeout");
 for(const Json&source:{Json(),Json("external:h2")}){
  AttentionWire wire;wmp_openace::UiChannel channel;Runtime runtime(wire,port,channel);
  auto data=preload_data(false);data["printer_state"]="ready";data["capabilities"]["load"]=true;
  data["session"]="attention-session";data["filament_operation"]=failure;
  RuntimeReceiptTest::publish(runtime,data);RuntimeReceiptTest::standalone_observe(runtime,data);
  auto offer=failure.at("retry");offer["source"]=source;
  const auto receipt=RuntimeReceiptTest::filament_retry(runtime,offer);
  assert(receipt.state=="pending"&&!receipt.id.empty()&&receipt.id!=failure.at("id").get<std::string>());
  RuntimeReceiptTest::deliver_tool(runtime,wire);
  const auto posts=wire.taken();assert(posts.size()==1&&posts[0].first=="/printer/gcode/script");
  const auto expected="WMP_FILAMENT_SEQUENCE HEAD=2 ACTION=load ID="+receipt.id+(source.is_null()?std::string():" SOURCE=external:h2");
  assert(Json::parse(posts[0].second).at("script")==expected);
 }
}

// The alert settings on About WonderMaker+: "Flash the case light to get
// attention" above "Shake the head to get attention", each shown while
// Klipper publishes its value, reflecting it; a tap sends the opposite.
static void attention_settings_tests(char**argv,Port&port){
 const std::string light_title="Flash the case light to get attention",shake_title="Shake the head to get attention";
 // Projection of the case-light setting: wmp_case_light.attention_enabled.
 assert(project(Json{{"wmp_case_light",{{"enabled",true},{"policy_version",2},{"attention_enabled",false}}}},Json::object(),false,"s").at("case_light_attention")==false);
 assert(project(Json{{"wmp_case_light",{{"enabled",true},{"policy_version",2}}}},Json::object(),false,"s").at("case_light_attention").is_null());
 assert(wmp_openace::UnifiedLoopbackHttp::allowed_query("/printer/objects/query?webhooks=state&wmp_case_light=enabled,policy_version,attention_enabled"));
 StockDiagnostics diagnostics;auto*about=fake::make(fake::screen);about->w=800;about->h=480;
 auto*sidebar=fake::make(about);sidebar->w=800;sidebar->h=480;
 auto*content=fake::make(about);content->w=670;content->h=340;
 auto*list=fake::make(content);list->w=670;list->h=314;
 for(int i=0;i<6;++i){auto*row=fake::make(list);row->w=670;row->h=56;row->y=i*57;}
 std::vector<std::string>sent;diagnostics.send=[&](const std::string&script){sent.push_back(script);return true;};
 auto data=preload_data(false);data["attention"]=attention_status(Json());data["case_light_attention"]=Json();
 diagnostics.created(about);diagnostics.update(data);
 auto find=[&](const std::string&text)->fake::Node*{for(const auto&n:fake::nodes)if(n->live&&n->text==text&&!(n->flags&1))for(auto*p=n->parent;p;p=p->parent)if(p==content)return n->parent;return nullptr;};
 fake::send(find("WonderMaker+"),7);assert(find("About WonderMaker+"));
 // Neither value published: no settings.
 assert(!find(light_title)&&!find(shake_title));
 // Only the shake published: its row alone, under the text.
 data["attention"]=attention_status(attention_fixture(argv,"inactive"));diagnostics.update(data);
 fake::Node*text=nullptr;for(const auto&n:fake::nodes)if(n->live&&n->text.find("Version:")==0)text=n.get();
 assert(!find(light_title)&&find(shake_title)&&find(shake_title)->y>=text->y+text->h);
 // Both: case light first, the shake row below it, same size.
 data["case_light_attention"]=true;diagnostics.update(data);
 auto*light=find(light_title);auto*shake=find(shake_title);
 assert(light&&shake&&light->y>=text->y+text->h&&shake->y==light->y+light->h+8);
 assert(light->w==shake->w&&light->h==shake->h&&light->h>=64&&light->x==shake->x);
 // Titles in MyriadPro_Regular_22; the caption sweep measures them in their own box.
 for(auto*row:{light,shake})for(auto*l:row->children)if(l->is_label&&!l->text.empty()){
  assert(l->font_address==MyriadPro_Regular_22&&l->w>0&&l->x+l->w<=row->w);fake::caption_sweep.caption(row,l);
 }
 auto on=[&](fake::Node*row){for(auto*ring:row->children)for(auto*dot:ring->children)return !(dot->flags&1);return false;};
 assert(on(light)&&on(shake));
 // A tap sends the opposite and shows it until status catches up.
 fake::send(light,7);assert(sent==std::vector<std::string>({"SET_CASE_LIGHT_ATTENTION ENABLE=0"})&&!on(light)&&on(shake));
 diagnostics.update(data);assert(!on(light));
 data["case_light_attention"]=false;diagnostics.update(data);assert(!on(light));
 fake::send(shake,7);assert(sent.back()=="SET_ATTENTION_SHAKE ENABLE=0"&&!on(shake));
 data["attention"]=attention_status(attention_fixture(argv,"scrub_shake_off"));diagnostics.update(data);assert(!on(shake));
 fake::send(shake,7);fake::send(light,7);
 assert((sent==std::vector<std::string>({"SET_CASE_LIGHT_ATTENTION ENABLE=0","SET_ATTENTION_SHAKE ENABLE=0","SET_ATTENTION_SHAKE ENABLE=1","SET_CASE_LIGHT_ATTENTION ENABLE=1"})));
 assert(on(light)&&on(shake));
 // Saved elsewhere: the rows follow status.
 data["case_light_attention"]=false;data["attention"]=attention_status(attention_fixture(argv,"inactive"));
 diagnostics.update(data);diagnostics.update(data);
 data["case_light_attention"]=true;diagnostics.update(data);assert(on(light)&&on(shake));
 data["case_light_attention"]=false;data["attention"]=attention_status(attention_fixture(argv,"scrub_shake_off"));diagnostics.update(data);
 assert(!on(light)&&!on(shake));
 // The case light no longer published: only the shake row, moved up to its place.
 const int top=light->y;data["case_light_attention"]=Json();diagnostics.update(data);
 assert(!find(light_title)&&find(shake_title)&&find(shake_title)->y==top);
 fake::del(about);
 // The runtime sends each command through the command worker.
 AttentionWire wire;wmp_openace::UiChannel channel;Runtime runtime(wire,port,channel);
 runtime.enable_background(wire,wire,wire);
 for(const auto*script:{"SET_CASE_LIGHT_ATTENTION ENABLE=1","SET_ATTENTION_SHAKE ENABLE=0"}){
  assert(RuntimeReceiptTest::send_setting(runtime,script));
  assert(test_wait([&]{return wire.count()==1;}));
  const auto posts=wire.taken();
  assert(posts[0].first=="/printer/gcode/script"&&Json::parse(posts[0].second).at("script")==script);
 }
}

static void attention_tests(char**argv,Port&port){
 attention_status_tests(argv);
 attention_ack_episode_tests(argv);
 attention_runtime_ack_tests(argv,port);
 attention_retry_view_tests(argv);
 attention_retry_payload_tests(argv,port);
 attention_settings_tests(argv,port);
}
