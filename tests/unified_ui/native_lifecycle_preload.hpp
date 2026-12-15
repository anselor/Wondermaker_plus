// Part of native_lifecycle.cpp (included there, one translation unit).
// Auto-preload (preload_status.hpp, preload_view.hpp, runtime_preload.hpp):
// a head gripping hand-fed filament opens its page in Settings > Filament
// when the screen is free, else the status bar asks; pages per held head,
// saved on leaving; RELEASE and LOAD G-code; one progress view per load.
// Fixtures: tests/fixtures/preload/preload_status.json.

struct PreloadWire : Http {
 std::mutex mutex;std::vector<std::pair<std::string,Json>>posts;std::string refuse;
 std::string post(const std::string&path,const std::string&body)override{
  std::lock_guard<std::mutex>lock(mutex);posts.push_back({path,Json::parse(body)});
  if(!refuse.empty()&&path=="/printer/gcode/script")return Json{{"error",{{"message",refuse}}}}.dump();
  return R"({"result":"ok"})";
 }
 std::vector<std::string> scripts(){
  std::lock_guard<std::mutex>lock(mutex);std::vector<std::string>out;
  for(const auto&p:posts)if(p.first=="/printer/gcode/script"&&p.second.value("script","").compare(0,11,"WMP_PRELOAD")==0)out.push_back(p.second.value("script",""));
  return out;
 }
 std::vector<std::pair<std::string,Json>> taken(){std::lock_guard<std::mutex>lock(mutex);auto out=posts;posts.clear();return out;}
};

static Json preload_fixture(char**argv,const std::string&name){
 std::string path=argv[1];path=path.substr(0,path.rfind("client-preload/"))+"tests/fixtures/preload/preload_status.json";
 std::ifstream in(path);assert(in);Json all;in>>all;assert(all.contains(name));return all.at(name);
}
// Screen data with four hand-fed heads, each with its external source.
static Json preload_data(bool openace,const std::string&job="idle"){
 Json d={{"owner",openace?"openace":"standalone"},{"session","preload-session"},{"fresh",true},{"revision","r1"},
  {"job",{{"state",job}}},{"units",Json::array()},{"routes",Json::array()},{"candidates",Json::array()},{"files",Json::array()},
  {"capabilities",{{"load",true},{"unload",true},{"save_identity",true}}},{"heads",Json::array()},{"sources",Json::array()},
  {"materials",Json::array({"PLA","PETG"})},{"brands",Json::array({"Generic"})},{"identity_revision",std::string(64,'a')}};
 for(unsigned i=0;i<4;++i){
  const auto id="h"+std::to_string(i);
  d["heads"].push_back({{"id",id},{"name",head_label(i)},{"actual",28},{"target",0},{"loaded",{{"state","empty"}}}});
  d["sources"].push_back({{"id","external:"+id},{"kind","external"},{"head",id},{"name",head_label(i)},{"available",true},
   {"identity",{{"brand","Generic"},{"material","PLA"},{"color","#888888"}}}});
 }
 if(openace)d["openace_preload"]=true;
 return d;
}
static Json with_preload(Json data,const Json&scenario){for(auto it=scenario.begin();it!=scenario.end();++it)data[it.key()]=it.value();return data;}

static void preload_status_tests(char**argv){
 // Every state; heads in head-number order; only held heads get pages.
 auto all=preload_status(with_preload(preload_data(false),preload_fixture(argv,"all_states")));
 assert(all.on&&!all.openace&&all.heads.size()==4&&all.heads[0].head=="h0"&&all.heads[3].head=="h3");
 assert((all.pages()==std::vector<std::string>{"h0","h3"})&&all.running()&&all.current=="h2"&&all.revision==5);
 assert((all.queue==std::vector<std::string>{"h2","h0"})&&all.error("h3")=="Head 4 is not held any more.");
 // Missing key, enabled false, another protocol: nothing.
 assert(!preload_status(preload_data(false)).on);
 assert(!preload_status(with_preload(preload_data(false),preload_fixture(argv,"disabled"))).on);
 assert(!preload_status(with_preload(preload_data(false),preload_fixture(argv,"protocol_2"))).on);
 // openACE heads only with openACE's preload feature.
 auto ace=with_preload(preload_data(true),preload_fixture(argv,"openace_running"));
 assert(preload_status(ace).on&&preload_status(ace).openace);
 ace.erase("openace_preload");assert(!preload_status(ace).on);
 assert(preload_heads_text({"h0","h1","h3"})=="Head 1, 2, 4"&&preload_load_title({"h1"})=="Loading Head 2");
 // Rows in queue order; the heading follows each path's own progress.
 {
  auto data=with_preload(preload_data(false),preload_fixture(argv,"standalone_running"));
  data["heads"][0]["actual"]=150;data["heads"][0]["target"]=220;
  const auto s=preload_status(data);const auto view=preload_progress_view(data,s,{});
  assert(view["steps"].size()==3&&view["steps"][0]["label"]=="Head 1 - Heating"&&view["steps"][0]["state"]=="running");
  assert(view["steps"][1]["label"]=="Head 2 - Waiting"&&view["steps"][2]["label"]=="Head 4 - Waiting");
  assert(view["heading"]=="Head 1 - Heat nozzle"&&view.value("value","").find("150")!=std::string::npos);
  const auto second=with_preload(preload_data(false),preload_fixture(argv,"standalone_second"));
  const auto v2=preload_progress_view(second,preload_status(second),{});
  assert(v2["steps"][0]["label"]=="Head 1 - Loaded"&&v2["steps"][0]["state"]=="complete");
  assert(v2["steps"][1]["label"]=="Head 2 - Purging"&&v2["heading"]=="Head 2 - Purge nozzle"&&!v2.contains("value"));
 }
 {
  auto data=with_preload(preload_data(true),preload_fixture(argv,"openace_running"));
  data["openace_progress"]["session"]=data["session"];
  data["heads"][1]["actual"]=180;data["heads"][1]["target"]=230;
  const auto s=preload_status(data);const auto view=preload_progress_view(data,s,{});
  assert(view["steps"][0]["label"]=="Head 2 - Heating"&&view["steps"][1]["label"]=="Head 3 - Waiting");
  assert(view["heading"]=="Head 2 - Heat nozzle"&&view.value("value","").find("180")!=std::string::npos);
  assert(preload_step(data,s,"h1").operation=="ace-preload-1");
  auto push=with_preload(preload_data(true),preload_fixture(argv,"openace_push"));push["openace_progress"]["session"]=push["session"];
  const auto pv=preload_progress_view(push,preload_status(push),{});
  assert(pv["steps"][0]["label"]=="Head 2 - Loading"&&pv["heading"]=="Head 2 - Feed filament");
  // The openACE activity view leaves a preload load to this view.
  push["openace_progress"]["operation"]["kind"]="select";assert(openace_activity(push).is_null());
 }
 {
  const auto failed=with_preload(preload_data(false),preload_fixture(argv,"standalone_failed"));
  const auto s=preload_status(failed);
  assert(preload_result_text(s,s.queue)=="Filament did not reach the nozzle of Head 2.");
  const auto stopped=preload_status(with_preload(preload_data(false),preload_fixture(argv,"standalone_stopped")));
  assert(preload_result_text(stopped,stopped.queue)=="Stopped.");
  // A head listed in HEADS but no longer held: Klipper's skip line.
  const auto skipped=preload_status(with_preload(preload_data(false),preload_fixture(argv,"standalone_skipped")));
  assert(skipped.skipped.at("h2")=="Head 3 is not held any more."&&skipped.heads[0].fed);
  assert(preload_result_text(skipped,{"h0","h2"})=="Head 3 is not held any more.");
 }
}

// The editor's preload header: RELEASE, PREVIOUS, NEXT/LOAD as 128 x 48
// targets, the head indicator and the held line.
static void preload_editor_tests(){
 auto*host=fake::make(fake::screen);host->w=670;host->h=340;
 StockAceFilaments view;std::vector<std::string>actions;view.action=[&](const std::string&id){actions.push_back(id);};view.mount(host);
 const auto find=[&](const std::string&text){
  for(const auto&node:fake::nodes)if(node->live&&node->text==text)
   for(auto*p=node->parent;p;p=p->parent)if(p==host)return node->parent;
  return static_cast<fake::Node*>(nullptr);
 };
 auto data=preload_data(false);
 view.update(data,"",670,340);view.open_load("external:h1");
 PreloadPage page;page.on=true;page.head="h1";page.title="Head 2 \xc2\xb7 2 of 3";page.notice="Filament held in Head 2.";
 page.first=false;page.last=false;
 view.preload(page);view.update(data,"",670,340);
 auto*release=find("RELEASE"),*previous=find("PREVIOUS"),*next=find("NEXT");
 assert(find("Head 2 \xc2\xb7 2 of 3")&&find("Filament held in Head 2.")&&!find("BACK")&&!find("SAVE")&&!find("LOAD"));
 assert(release&&previous&&next&&release->h==48&&next->w==128&&previous->w==128);
 assert(release->x+128+8==previous->x&&previous->x+128+8==next->x&&next->x+128==next->parent->w-12);
 fake::send(next,7);fake::send(previous,7);fake::send(release,7);
 assert((actions==std::vector<std::string>{"preload-next","preload-previous","preload-release"}));actions.clear();
 // First page: PREVIOUS hidden, RELEASE keeps its place.
 page.first=true;page.title="Head 1 \xc2\xb7 1 of 3";view.preload(page);view.update(data,"",670,340);
 assert(!find("PREVIOUS")&&find("RELEASE")->x==release->x);
 // Last page: LOAD in NEXT's place; RELEASING is disabled.
 page.first=false;page.last=true;page.releasing=true;view.preload(page);view.update(data,"",670,340);
 assert(find("LOAD")&&!find("NEXT")&&find("LOAD")->x==next->x&&find("RELEASING")&&(find("RELEASING")->state&128));
 // One head: RELEASE and LOAD only.
 PreloadPage one;one.on=true;one.head="h1";one.single=true;one.title="Head 2 \xc2\xb7 Load filament";one.notice="Filament held in Head 2.";
 view.preload(one);view.update(data,"",670,340);
 assert(find("Head 2 \xc2\xb7 Load filament")&&find("LOAD")&&find("RELEASE")&&!find("PREVIOUS")&&!find("NEXT"));
 assert(find("RELEASE")->x+128+8==find("LOAD")->x&&!(find("LOAD")->state&128));
 // An unknown material cannot load; an edited draft needs its save.
 auto unknown=data;unknown["sources"][1]["identity"]["material"]="Unknown";
 view.discard_drafts();view.update(unknown,"",670,340);view.open_load("external:h1");view.preload(one);view.update(unknown,"",670,340);
 assert(find("LOAD")->state&128);
 view.discard_drafts();view.update(data,"",670,340);view.open_load("external:h1");view.preload(one);view.update(data,"",670,340);
 assert(!(find("LOAD")->state&128));view.colour_draft("external:h1","#ff0000");view.update(data,"",670,340);
 assert(view.draft_changed()&&!(find("LOAD")->state&128));
 // Filament fed to the nozzle is not released.
 one.fed=true;view.preload(one);view.update(data,"",670,340);assert(find("RELEASE")->state&128);one.fed=false;
 // No header target overlaps a body control: one head, a middle page and
 // the last page, with every standalone row (appearance, extra colours).
 {
  auto rows=data;rows["sources"][1]["identity"]["appearance"]="gradient";
  rows["sources"][1]["identity"]["additional_colors"]=Json::array({"#00ff00","#0000ff"});
  const auto overlap=[&](const std::vector<std::string>&actions,int height=48){
   auto*pane=find(actions.front())->parent;
   std::vector<fake::Node*>targets;for(const auto&a:actions){auto*n=find(a);assert(n&&n->parent==pane&&n->h==height);targets.push_back(n);}
   unsigned controls=0;
   for(auto*c:pane->children){
    if(!c->live||(c->flags&1)||std::find(targets.begin(),targets.end(),c)!=targets.end())continue;
    ++controls;
    for(auto*t:targets)assert(!(c->x<t->x+t->w&&t->x<c->x+c->w&&c->y<t->y+t->h&&t->y<c->y+c->h));
   }
   assert(controls>10&&find("Extra colours"));
  };
  view.discard_drafts();view.update(rows,"",670,340);view.open_load("external:h1");
  view.preload(one);view.update(rows,"",670,340);overlap({"RELEASE","LOAD"});
  page.releasing=false;view.preload(page);view.update(rows,"",670,340);overlap({"RELEASE","PREVIOUS","LOAD"});
  auto middle=page;middle.last=false;view.preload(middle);view.update(rows,"",670,340);overlap({"RELEASE","PREVIOUS","NEXT"});
  // The plain editor's 34 px header actions sit above its Brand field too.
  view.preload(PreloadPage());view.update(rows,"",670,340);
  overlap({"BACK","NEXT"},34);
  view.discard_drafts();view.update(data,"",670,340);view.open_load("external:h1");view.preload(one);view.update(data,"",670,340);
 }
 // Off: the plain Load editor again.
 view.preload(PreloadPage());view.update(data,"",670,340);
 assert(find("NEXT")&&find("BACK")&&!find("RELEASE"));
 view.discard_drafts();fake::del(host);
}

static void preload_runtime_tests(char**argv,Port&port){
 // Earlier tests leave nodes on the fake top layer: hide them while these
 // run (a visible one is a stock popup).
 std::vector<fake::Node*>top;for(auto*n:fake::top->children)if(!(n->flags&1)){n->flags|=1;top.push_back(n);}
 struct Bench {
  PreloadWire wire;wmp_openace::UiChannel channel;Runtime runtime;fake::Node*page=nullptr;unsigned navigation=0;
  Bench(Port&port):runtime(wire,port,channel){
   runtime.enable_background(wire,wire,wire);
   runtime.set_stock_navigation([this](const char*name){
    if(std::string(name)!="filament_page")return;
    ++navigation;if(page)fake::del(page);
    page=fake::make(fake::screen);auto*content=fake::make(page);content->w=670;content->h=340;
    StockFilamentWidgets w;w.content=content;w.count=4;
    for(auto&slot:w.slots){slot.card=fake::make(content);slot.number=fake::make(slot.card);slot.colour=fake::make(slot.card);slot.material=fake::make(slot.card);slot.material_label=fake::make(slot.material);}
    RuntimeReceiptTest::attach(runtime,w,page,fake::make(content),fake::make(content));
   });
  }
  ~Bench(){if(page)fake::del(page);}
  void step(const Json&data){RuntimeReceiptTest::settings_observe(runtime,data);RuntimeReceiptTest::publish(runtime,data);runtime.gui_step();runtime.gui_step();}
  fake::Node*find(const std::string&text){
   if(!page)return nullptr;
   for(const auto&n:fake::nodes)if(n->live&&n->text==text&&!(n->flags&1)){
    bool inside=false,shown=true;for(auto*p=n->parent;p;p=p->parent){if(p==page)inside=true;if(p->flags&1)shown=false;}
    if(inside&&shown)return n->parent;
   }
   return nullptr;
  }
  bool contains(const std::string&text){
   for(const auto&n:fake::nodes)if(n->live&&n->text.find(text)!=std::string::npos&&find(n->text))return true;
   return false;
  }
  void tap(const std::string&text){auto*n=find(text);assert(n&&!(n->state&128));fake::send(n,7);}
  std::vector<std::string> scripts(std::size_t count){
   test_wait([&]{return wire.scripts().size()>=count;});return wire.scripts();
  }
 };
 const auto source=[](Bench&b){const auto s=RuntimeReceiptTest::ace_source(b.runtime);return s.is_object()?s.value("id",""):std::string();};

 {// Idle: a gripped head opens its page in Settings > Filament.
  Bench b(port);
  auto data=with_preload(preload_data(false),preload_fixture(argv,"one_gripped"));
  b.step(data);b.runtime.gui_step();
  assert(b.navigation==1&&source(b)=="external:h1");
  assert(b.find("Head 2 \xc2\xb7 Load filament")&&b.find("Filament held in Head 2.")&&b.find("RELEASE")&&b.find("LOAD"));
  const auto*entry=RuntimeReceiptTest::running(b.runtime).find("preload-heads");
  assert(entry&&entry->label=="Filament in Head 2"&&entry->state==RunningState::attention&&entry->icon=="filament");
  // RELEASE sends at once and waits for the head to change.
  b.tap("RELEASE");
  assert((b.scripts(1)==std::vector<std::string>{"WMP_PRELOAD_RELEASE HEAD=1"}));
  b.runtime.gui_step();assert(b.find("RELEASING")&&(b.find("RELEASING")->state&128));
  // The head lets go: no pages left, back to the overview with a notice.
  auto released=data;released["preload"]["heads"][0]["state"]="released";released["preload"]["revision"]=2;
  b.step(released);
  assert(!b.find("RELEASE")&&!b.find("RELEASING")&&source(b).empty());
  assert(RuntimeReceiptTest::tool_notice(b.runtime)=="Head 2 released.");
  assert(!RuntimeReceiptTest::running(b.runtime).find("preload-heads"));
 }
 {// WM-74: the hand-fed head editor's Colour swatch opens the picker.
  Bench b(port);b.page=nullptr;
  auto data=with_preload(preload_data(false),preload_fixture(argv,"one_gripped"));
  b.step(data);b.runtime.gui_step();assert(source(b)=="external:h1");
  fake::Node*swatch=nullptr;
  for(const auto&n:fake::nodes)if(n->live&&n->w==88&&n->h==48)for(auto*p=n->parent;p;p=p->parent)if(p==b.page)swatch=n.get();
  assert(swatch&&!(swatch->state&128));fake::send(swatch,7);b.runtime.gui_step();
  auto*modal=static_cast<fake::Node*>(b.runtime.stock_picker_modal());
  if(!modal)std::fprintf(stderr,"tool notice: %s\n",RuntimeReceiptTest::tool_notice(b.runtime).c_str());
  assert(modal&&modal->live);
 }
 {// WM-76: only a new status publication is observed; with nothing held and
  // no load under way the view keeps no copy of the status.
  Bench b(port);
  auto data=with_preload(preload_data(false),preload_fixture(argv,"one_gripped"));
  b.step(data);b.runtime.gui_step();
  const auto&flow=RuntimeReceiptTest::preload(b.runtime);const auto seen=flow.observed();
  for(int i=0;i<20;++i)b.runtime.gui_step();
  assert(flow.observed()==seen);
  auto released=data;released["preload"]["heads"][0]["state"]="released";released["preload"]["revision"]=2;
  b.step(released);assert(flow.observed()>seen&&!flow.open()&&!flow.holds_status());
 }
 {// Busy: a print runs, so only the status bar asks; tapping it opens the page.
  Bench b(port);
  auto data=with_preload(preload_data(false,"printing"),preload_fixture(argv,"one_gripped"));
  b.step(data);
  assert(b.navigation==0);
  const auto*entry=RuntimeReceiptTest::running(b.runtime).find("preload-heads");
  assert(entry&&entry->state==RunningState::attention&&RuntimeReceiptTest::running(b.runtime).badge()=="attention");
  RuntimeReceiptTest::open_running(b.runtime,"preload-heads");b.step(data);b.runtime.gui_step();
  assert(b.navigation==1&&b.find("Head 2 \xc2\xb7 Load filament"));
  // Leaving the tab closes the page; the entry stays while the head holds.
  b.page->flags|=1;b.step(data);
  assert(!RuntimeReceiptTest::preload_open(b.runtime)&&RuntimeReceiptTest::running(b.runtime).find("preload-heads"));
 }
 {// A stock popup on the top layer keeps the page from opening by itself.
  Bench b(port);auto*popup=fake::make(fake::top);
  b.step(with_preload(preload_data(false),preload_fixture(argv,"one_gripped")));
  assert(b.navigation==0&&RuntimeReceiptTest::running(b.runtime).find("preload-heads"));
  fake::del(popup);
 }
 {// Pages: by head id, saved on leaving, LOAD of every page, progress, Stop.
  Bench b(port);
  auto data=with_preload(preload_data(false),preload_fixture(argv,"three_gripped"));
  b.step(data);b.runtime.gui_step();
  assert(b.find("Head 1 \xc2\xb7 1 of 3")&&b.find("NEXT")&&!b.find("PREVIOUS")&&source(b)=="external:h0");
  b.tap("NEXT");b.runtime.gui_step();
  assert(b.find("Head 2 \xc2\xb7 2 of 3")&&b.find("PREVIOUS")&&source(b)=="external:h1");
  // Another head is gripped: the indicator changes, the page does not.
  auto four=data;four["preload"]["heads"].push_back({{"head","h2"},{"state","gripped"},{"error",""},{"since",101}});four["preload"]["revision"]=2;
  b.step(four);assert(b.find("Head 2 \xc2\xb7 2 of 4")&&source(b)=="external:h1");
  auto three=four;three["preload"]["heads"][0]["state"]="released";three["preload"]["revision"]=3;
  b.step(three);assert(b.find("Head 2 \xc2\xb7 1 of 3")&&!b.find("PREVIOUS")&&source(b)=="external:h1");
  // An edited page saves on NEXT and stays until the save is accepted.
  RuntimeReceiptTest::preload_colour(b.runtime,"external:h1","#ff0000");b.runtime.gui_step();
  b.tap("NEXT");b.runtime.gui_step();
  const auto receipt=RuntimeReceiptTest::edit_receipt(b.runtime);
  assert(!receipt.empty()&&source(b)=="external:h1"&&b.find("Head 2 \xc2\xb7 1 of 3"));
  auto saved=three;saved["sources"][1]["identity"]["color"]="#ff0000";
  saved["receipts"][receipt]={{"state","complete"},{"message","Saved"}};
  RuntimeReceiptTest::settings_readback(b.runtime,saved,b.wire); // the save delivered and read back
  b.step(saved);b.runtime.gui_step();
  assert(RuntimeReceiptTest::edit_receipt(b.runtime).empty()&&source(b)=="external:h2"&&b.find("Head 3 \xc2\xb7 2 of 3"));
  // A refused save keeps the page.
  RuntimeReceiptTest::preload_colour(b.runtime,"external:h2","#00ff00");b.runtime.gui_step();
  b.tap("NEXT");b.runtime.gui_step();
  const auto second=RuntimeReceiptTest::edit_receipt(b.runtime);
  assert(!second.empty());
  auto refused=saved;refused["receipts"]={{second,{{"state","refused"},{"message","Settings are locked."}}}};
  b.step(refused);b.runtime.gui_step();
  assert(RuntimeReceiptTest::edit_receipt(b.runtime).empty()&&source(b)=="external:h2"&&b.find("Head 3 \xc2\xb7 2 of 3"));
  // PREVIOUS with an edit that is not saved stays too, with the draft and
  // the reason on the page.
  b.tap("PREVIOUS");b.runtime.gui_step();
  {
   const auto third=RuntimeReceiptTest::edit_receipt(b.runtime);
   if(third.empty())assert(b.contains(RuntimeReceiptTest::tool_notice(b.runtime)));
   else{
    auto locked=saved;locked["receipts"]={{third,{{"state","refused"},{"message","Settings are locked."}}}};
    b.step(locked);b.runtime.gui_step();assert(b.contains("Settings are locked."));
   }
  }
  assert(source(b)=="external:h2"&&b.find("Head 3 \xc2\xb7 2 of 3")&&RuntimeReceiptTest::draft_changed(b.runtime));
  RuntimeReceiptTest::discard_draft(b.runtime);b.step(saved);b.runtime.gui_step();
  // PREVIOUS (unchanged) moves at once; NEXT twice reaches LOAD.
  b.tap("PREVIOUS");b.runtime.gui_step();assert(source(b)=="external:h1");
  b.tap("NEXT");b.runtime.gui_step();b.tap("NEXT");b.runtime.gui_step();
  assert(source(b)=="external:h3"&&b.find("Head 4 \xc2\xb7 3 of 3")&&b.find("LOAD")&&!b.find("NEXT"));
  b.tap("LOAD");
  assert((b.scripts(1)==std::vector<std::string>{"WMP_PRELOAD_LOAD HEADS=h1,h2,h3"}));
  b.runtime.gui_step();
  assert(RuntimeReceiptTest::preload_progress(b.runtime)&&b.find("Loading Head 2, 3, 4"));
  // Running: rows in queue order, the current head's step as the heading.
  auto running=with_preload(preload_data(false),preload_fixture(argv,"standalone_running"));
  running["preload"]["revision"]=7;running["heads"][0]["actual"]=150;running["heads"][0]["target"]=220;
  b.step(running);
  assert(b.find("Loading Head 1, 2, 4")&&b.find("1. Head 1 - Heating")&&b.find("2. Head 2 - Waiting")&&b.find("3. Head 4 - Waiting"));
  assert(b.find("Head 1 - Heat nozzle")&&b.find("STOP")&&!b.find("RELEASE"));
  const auto*load=RuntimeReceiptTest::running(b.runtime).find("preload");
  assert(load&&load->label=="Loading Head 1, 2, 4"&&load->state==RunningState::running);
  assert(!RuntimeReceiptTest::running(b.runtime).find("preload-heads"));
  // STOP: the filament procedure running now.
  b.wire.taken();b.tap("STOP");RuntimeReceiptTest::deliver_standalone(b.runtime,b.wire);
  auto posts=b.wire.taken();assert(posts.size()==1&&posts[0].first=="/printer/wmp/filament/cancel");
  b.step(running);assert(b.find("STOPPING"));
  // A cancel that lands between two heads is ignored by Klipper and the next
  // head starts: the pressed STOP goes out again for that head.
  b.step(with_preload(preload_data(false),preload_fixture(argv,"standalone_second")));
  RuntimeReceiptTest::deliver_standalone(b.runtime,b.wire);
  posts=b.wire.taken();assert(posts.size()==1&&posts[0].first=="/printer/wmp/filament/cancel"&&b.find("STOPPING"));
  // All loaded: the view closes without a word.
  b.step(with_preload(preload_data(false),preload_fixture(argv,"standalone_complete")));
  assert(!RuntimeReceiptTest::preload_progress(b.runtime)&&!b.find("Loading Head 1, 2, 4")&&!b.find("DONE"));
  assert(!RuntimeReceiptTest::running(b.runtime).find("preload")&&RuntimeReceiptTest::tool_notice(b.runtime)!="Head 4 released.");
 }
 {// Loaded, but a listed head was skipped: its line, then DONE.
  Bench b(port);
  b.step(with_preload(preload_data(false),preload_fixture(argv,"standalone_running")));
  RuntimeReceiptTest::open_running(b.runtime,"preload");b.step(with_preload(preload_data(false),preload_fixture(argv,"standalone_running")));
  assert(RuntimeReceiptTest::preload_progress(b.runtime));
  b.step(with_preload(preload_data(false),preload_fixture(argv,"standalone_skipped")));
  assert(b.contains("Head 3 is not held any more.")&&b.find("DONE"));
  b.tap("DONE");b.runtime.gui_step();assert(!RuntimeReceiptTest::preload_open(b.runtime));
 }
 {// An edit that cannot be saved (unknown material) keeps PREVIOUS on the page.
  Bench b(port);
  auto data=with_preload(preload_data(false),preload_fixture(argv,"three_gripped"));
  data["sources"][1]["identity"]["material"]="Unknown";
  b.step(data);b.runtime.gui_step();b.tap("NEXT");b.runtime.gui_step();
  assert(source(b)=="external:h1");
  RuntimeReceiptTest::preload_colour(b.runtime,"external:h1","#ff0000");b.runtime.gui_step();
  b.tap("PREVIOUS");b.step(data);
  assert(source(b)=="external:h1"&&b.find("Head 2 \xc2\xb7 2 of 3")&&RuntimeReceiptTest::draft_changed(b.runtime));
  assert(RuntimeReceiptTest::edit_receipt(b.runtime).empty()&&b.contains("Loading requires a known filament material."));
 }
 {// A failed load: one line per head until DONE; the held heads get their
  // pages back and a failed head's own page retries it alone.
  Bench b(port);
  b.step(with_preload(preload_data(false,"printing"),preload_fixture(argv,"standalone_running")));
  assert(RuntimeReceiptTest::running(b.runtime).find("preload")&&b.navigation==0);
  b.step(with_preload(preload_data(false,"printing"),preload_fixture(argv,"standalone_failed")));
  const auto*failed=RuntimeReceiptTest::running(b.runtime).find("preload");
  assert(failed&&failed->state==RunningState::failed&&RuntimeReceiptTest::running(b.runtime).badge()=="failed");
  RuntimeReceiptTest::open_running(b.runtime,"preload");
  const auto idle_failed=with_preload(preload_data(false),preload_fixture(argv,"standalone_failed"));
  b.step(idle_failed);b.runtime.gui_step();
  assert(b.find("Load Head 1, 2, 4")&&b.find("Filament did not reach the nozzle of Head 2.")&&b.find("DONE"));
  assert(!RuntimeReceiptTest::running(b.runtime).find("preload"));
  b.tap("DONE");b.runtime.gui_step();b.runtime.gui_step();
  assert(source(b)=="external:h1"&&b.find("Head 2 \xc2\xb7 1 of 2")&&b.find("LOAD")&&b.contains("Filament held in Head 2.\nFilament did not reach the nozzle of Head 2."));
  b.tap("LOAD");
  assert((b.scripts(1)==std::vector<std::string>{"WMP_PRELOAD_LOAD HEADS=h1"}));
  // Klipper's refusal comes back to the page as written.
  b.runtime.gui_step();
  b.wire.refuse="Head 2 is not held any more.";
  auto pages=idle_failed;pages["preload"]["load"]["state"]="idle";pages["preload"]["revision"]=10;b.step(pages);
  assert(b.find("LOAD"));b.tap("LOAD");b.scripts(2);
  test_wait([&]{b.step(pages);return b.contains("Head 2 is not held any more.");});
  assert(!RuntimeReceiptTest::preload_progress(b.runtime)&&b.find("LOAD"));
 }
 {// openACE: the load is openACE's load_direct; its activity view stays
  // out, and STOP aborts that operation.
  Bench b(port);
  auto running=with_preload(preload_data(true),preload_fixture(argv,"openace_running"));
  running["openace_progress"]["session"]=running["session"];
  b.step(running);RuntimeReceiptTest::open_running(b.runtime,"preload");b.step(running);b.runtime.gui_step();
  assert(b.find("Loading Head 2, 3")&&b.find("1. Head 2 - Heating")&&b.find("Head 2 - Heat nozzle"));
  assert(!RuntimeReceiptTest::activity_shown(b.runtime));
  b.wire.taken();b.tap("STOP");RuntimeReceiptTest::deliver_standalone(b.runtime,b.wire);
  auto posts=b.wire.taken();
  assert(posts.size()==1&&posts[0].first=="/printer/openace/abort"&&posts[0].second["id"]=="ace-preload-1"&&posts[0].second["intent"]=="stop");
  // openACE holds the stop for a pull-back: STOP NOW stops at once.
  auto held=running;held["openace_progress"]["operation"]["stopping"]=true;b.step(held);
  assert(b.find("Stopping after the pull-back")&&!b.find("Stopping after the tip"));
  // During tip shaping openACE finishes the tip first (status contract, Stop row).
  auto tip=held;tip["openace_progress"]["operation"]["step"]="tip_shape";b.step(tip);
  assert(b.find("Stopping after the tip")&&!b.find("Stopping after the pull-back"));
  b.step(held);
  b.tap("STOP NOW");RuntimeReceiptTest::deliver_standalone(b.runtime,b.wire);
  posts=b.wire.taken();assert(posts.size()==1&&posts[0].second["id"]=="ace-preload-1"&&!posts[0].second.contains("intent"));
  auto failed=with_preload(preload_data(true),preload_fixture(argv,"openace_failed"));
  b.step(failed);assert(b.find("Filament did not reach Head 2.")&&b.find("DONE"));
 }
 {// Pause: only the paused head opens, and the pause prompt's LOAD opens it.
  Bench b(port);
  auto paused=with_preload(preload_data(false,"paused"),preload_fixture(argv,"one_gripped"));
  paused["paused_filament"]={{"head","h0"}};
  b.step(paused);assert(b.navigation==0&&RuntimeReceiptTest::running(b.runtime).find("preload-heads"));
  paused["paused_filament"]={{"available",true},{"head","h1"},{"origin",{{"head","h1"},{"session","preload-session"},{"id",std::string(32,'a')}}}};
  b.step(paused);
  assert(b.navigation==0&&RuntimeReceiptTest::pause_prompt(b.runtime)); // the alert stays on top
  RuntimeReceiptTest::pause_load(b.runtime,1);b.step(paused);b.runtime.gui_step();
  assert(b.navigation==1&&source(b)=="external:h1"&&b.find("Head 2 \xc2\xb7 Load filament"));
 }
 {// Feature off: nothing opens and nothing is listed.
  for(const char*name:{"disabled","protocol_2"}){
   Bench b(port);b.step(with_preload(preload_data(false),preload_fixture(argv,name)));
   assert(b.navigation==0&&!RuntimeReceiptTest::running(b.runtime).find("preload-heads"));
  }
  Bench b(port);auto ace=with_preload(preload_data(true),preload_fixture(argv,"one_gripped"));ace.erase("openace_preload");
  b.step(ace);assert(b.navigation==0&&RuntimeReceiptTest::running(b.runtime).empty());
 }
 for(auto*n:top)if(n->live)n->flags&=~1U;
}

static void preload_tests(char**argv,Port&port){
 preload_status_tests(argv);
 preload_editor_tests();
 preload_runtime_tests(argv,port);
}
