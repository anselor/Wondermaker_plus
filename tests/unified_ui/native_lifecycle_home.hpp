// Part of native_lifecycle.cpp (included there, one translation unit).
// Home, standalone runtime, clearance, jog and print cancel controls.

static void home_tests(Json&data,Http&http,Port&port,fake::Node*&retained){
 wmp_openace::UiChannel channel;Runtime runtime(http,port,channel);assert(runtime.initialize());runtime.worker_step(1000);
 assert(http.queries.size()==2);
 assert(http.queries[0]=="/printer/objects/list");
 for(const auto*field:{"material_change_prompt","manual_flow","unit_discovery","unit_settings"})assert(http.queries[1].find(field)!=std::string::npos);
 std::vector<std::string> handoffs;runtime.set_stock_navigation([&](const char*name){handoffs.push_back(name);});
 // Retired preview ID and malformed IDs must neither allocate an opaque shell
 // nor hand off to a guessed stock page. They cannot overwrite a valid request.
 const auto no_shell_allocations=fake::nodes.size();
 for(int request:{8,5,6,13,99,-2}){runtime.request(request);runtime.gui_step();assert(!runtime.active());}
 assert(fake::nodes.size()==no_shell_allocations&&handoffs.empty());
 runtime.request(7);runtime.request(8);runtime.gui_step();assert(handoffs.size()==1&&handoffs.back()=="filament_page");
 // Both Home tool entries and ACE Filament navigation hand off to stock pages.
 runtime.request(1);runtime.gui_step();assert(!runtime.active()&&handoffs.back()=="filament_page");
 const auto before_ace_navigation=handoffs.size();runtime.request(7);runtime.gui_step();
 assert(!runtime.active()&&handoffs.size()==before_ace_navigation+1&&fake::screen->children.empty());

 // Reopening the same pathname must fetch again inside the normal five-second
 // cache window. A lookup completed for an earlier review cannot seed the next.
 {
  Http wire;wire.ace=http.ace;Port clock;wmp_openace::UiChannel c;
  Runtime r(wire,clock,c);assert(r.initialize());
  auto count_metadata=[&](){unsigned count=0;for(const auto&q:wire.queries)if(q.find("/server/files/metadata?")==0)++count;return count;};
  assert(r.prepare_stock_preview("folder/part.gcode",false,false,true));
  r.worker_step(clock.now);assert(count_metadata()==1);
  clock.now+=700;r.worker_step(clock.now);
  assert(!RuntimeReceiptTest::status(r)["files"][0].value("metadata_loading",true));
  assert(r.prepare_stock_preview("folder/part.gcode",false,false,true));
  clock.now+=700;r.worker_step(clock.now);assert(count_metadata()==2);
  assert(RuntimeReceiptTest::status(r)["files"][0].value("metadata_loading",false));
  clock.now+=700;r.worker_step(clock.now);
  assert(!RuntimeReceiptTest::status(r)["files"][0].value("metadata_loading",true));
  // Simulate navigation during a metadata response, on the same pathname.
  assert(r.prepare_stock_preview("folder/part.gcode",false,false,true));
  wire.on_get=[&](const std::string&q){if(q.find("/server/files/metadata?")==0){assert(r.prepare_stock_preview("folder/part.gcode",false,false,true));}};
  clock.now+=700;r.worker_step(clock.now);assert(count_metadata()==3);
  wire.on_get=nullptr;
  clock.now+=700;r.worker_step(clock.now);assert(count_metadata()==4);
  assert(RuntimeReceiptTest::status(r)["files"][0].value("metadata_loading",false));
  clock.now+=700;r.worker_step(clock.now);
  assert(!RuntimeReceiptTest::status(r)["files"][0].value("metadata_loading",true));
 }

 // Standalone Filament must call the real page constructor path, not create
 // another opaque replacement root. This test also rejects command dispatch.
 Http standalone_http;standalone_http.ace_present=false;
 wmp_openace::UiChannel standalone_channel;
 Runtime standalone_runtime(standalone_http,port,standalone_channel);
 assert(standalone_runtime.initialize());unsigned stock_calls=0;
 retained=fake::make(fake::screen);retained->text="stock sidebar";
 const auto initial_children=fake::screen->children.size();
 standalone_runtime.set_stock_navigation([&](const char*name){assert(std::string(name)=="filament_page");++stock_calls;});
 const auto stale_navigation_before=wmp_openace::screen_diagnostics().navigation_stale.load();
 const auto navigation_before=wmp_openace::screen_diagnostics().navigation_requests.load();
 standalone_runtime.request(7);standalone_runtime.gui_step(); // no ownership observation yet
 assert(stock_calls==0&&!standalone_runtime.active()&&fake::screen->children.size()==initial_children);
 assert(wmp_openace::screen_diagnostics().navigation_stale.load()==stale_navigation_before+1);
 assert(wmp_openace::screen_diagnostics().navigation_requests.load()==navigation_before+1);
 assert(wmp_openace::screen_diagnostics().navigation_page.load()==7);
 assert(wmp_openace::screen_diagnostics().navigation_at.load()==port.now);
 standalone_runtime.gui_step();RuntimeReceiptTest::close_maintenance_notice(standalone_runtime);
 port.now=4200;standalone_runtime.worker_step(4200);
 assert(standalone_http.queries.size()==2);
 for(const auto&q:standalone_http.queries){
  assert(q.find("openace=")==std::string::npos);
  assert(q.find("configfile")==std::string::npos&&q.find("save_variables")==std::string::npos);
 }
 standalone_runtime.request(7);standalone_runtime.gui_step();
 assert(stock_calls==1&&!standalone_runtime.active());
 assert(fake::screen->children.size()==initial_children&&retained->live);

 // Standalone picker choices use the existing typed settings receipt; closing
 // one without a selection does not submit a save or destroy another editor.
 {
  Http wire;wire.ace_present=false;Port clock;clock.now=10000;
  wire.extra_status={{"wm_material",{{"identity_writable",true},{"identity_revision",std::string(64,'a')}}}};
  wmp_openace::UiChannel channel;Runtime r(wire,clock,channel);r.worker_step(clock.now);
  auto*page=fake::make(fake::screen);
  assert(RuntimeReceiptTest::open_standalone_colour(r,page));
  auto*modal=static_cast<fake::Node*>(r.stock_picker_modal());assert(modal);
  fake::Node*cancel=nullptr;for(auto*child:modal->children)for(auto*label:child->children)if(label->text=="CANCEL")cancel=child;
  assert(cancel);fake::send(cancel,7);assert(!RuntimeReceiptTest::identity_active(r)&&!RuntimeReceiptTest::pending(r,false));
  assert(RuntimeReceiptTest::open_standalone_colour(r,page));modal=static_cast<fake::Node*>(r.stock_picker_modal());
  fake::Node*family=nullptr;for(auto*child:modal->children)for(auto*caption:child->children)if(caption->text=="Green")family=child;
  assert(family);fake::send(family,7);assert(!RuntimeReceiptTest::pending(r,false));
  fake::Node*green=nullptr;for(auto*child:modal->children)if(child->background_color==0xff00b140U&&child->y==280)green=child;
  assert(green);fake::send(green,7);assert(!r.stock_picker_modal());
  assert(RuntimeReceiptTest::pending(r,false));
  const auto edit=RuntimeReceiptTest::edit_operation(r);
  assert(edit.at("arguments").at("draft").at("identity").at("color")=="#00b140");
  fake::del(page);
 }
 // A new status reply is fresh even when earlier polling work was slow.
 // It must still expire two seconds after receipt, and failed queries fail closed.
 {
  Http slow;slow.ace_present=false;Port clock;clock.now=10000;
  wmp_openace::UiChannel c;Runtime r(slow,clock,c);
  slow.on_get=[&](const std::string&){clock.now+=800;};
  r.worker_step(10000);assert(clock.now==11600);
  assert(RuntimeReceiptTest::status(r).value("fresh",false));
  clock.now+=2001;assert(!RuntimeReceiptTest::status(r).value("fresh",false));
  const auto queued=c.enqueue("OPENACE_CONFIRM_CHANGE TOOL=0 CONFIRM=1 EXPECT_CONTEXT="+std::string(64,'a'));assert(queued);
  const auto failures=wmp_openace::screen_diagnostics().status_failures.load();
  slow.on_get=[&](const std::string&){clock.now+=1000;throw wmp_openace::HttpFailure(wmp_openace::HttpFailureKind::Deadline,"private diagnostic detail");};
  r.worker_step(clock.now);assert(!RuntimeReceiptTest::status(r).value("fresh",false));
  assert(c.latest()->delivery.ticket==queued&&c.latest()->delivery.outcome==wmp_openace::Delivery::NotSent);
  assert(wmp_openace::screen_diagnostics().status_failures.load()==failures+1);
  assert(wmp_openace::screen_diagnostics().status_failure_stage.load()==2);
  assert(wmp_openace::screen_diagnostics().status_failure_kind.load()==1);
  assert(wmp_openace::screen_diagnostics().status_failure_poll_ms.load()==1000);
  slow.queries.clear();clock.now+=1000;slow.on_get={};r.worker_step(clock.now);
  assert(RuntimeReceiptTest::status(r).value("fresh",false));
  assert(slow.queries.size()==1&&slow.queries.front().find("/printer/objects/query?")==0);
 }

 // Without a ready helper session, periodic discovery still finds a newly
 // installed helper even if its brief restart state was not sampled.
 {
  Http wire;wire.ace_present=false;Port clock;clock.now=10000;
  wmp_openace::UiChannel c;Runtime r(wire,clock,c);r.worker_step(clock.now);
  assert(wire.queries.size()==2);wire.queries.clear();
  clock.now+=700;r.worker_step(clock.now);assert(wire.queries.size()==1);
  wire.queries.clear();clock.now+=30000;r.worker_step(clock.now);
  assert(wire.queries.size()==2&&wire.queries[0]=="/printer/objects/list");
 }
 // Cache configuration discovery only. Every poll still requests live status,
 // and errors/session/owner changes must invalidate discovery before dispatch.
 {
  Http wire;wire.ace_present=false;Port clock;clock.now=10000;
  wire.extra_status={{"wm_material",{{"session_id","first"},{"afc_metadata",{{"owner","standalone"}}}}}};
  wmp_openace::UiChannel c;Runtime r(wire,clock,c);r.worker_step(clock.now);
  assert(wire.queries.size()==2);wire.queries.clear();
  clock.now+=700;r.worker_step(clock.now);
  assert(wire.queries.size()==1&&wire.queries[0].find("/printer/objects/query?")==0);
  assert(RuntimeReceiptTest::status(r).value("fresh",false));
  for(auto kind:{wmp_openace::HttpFailureKind::Deadline,wmp_openace::HttpFailureKind::Connection,wmp_openace::HttpFailureKind::Io}){
   wire.on_get=[kind](const std::string&){throw wmp_openace::HttpFailure(kind,"transport unavailable");};
   clock.now+=700;r.worker_step(clock.now);assert(!RuntimeReceiptTest::status(r).value("fresh",false));
   wire.on_get={};wire.queries.clear();clock.now+=700;r.worker_step(clock.now);
   assert(wire.queries.size()==1&&wire.queries[0].find("/printer/objects/query?")==0);
   assert(RuntimeReceiptTest::status(r).value("fresh",false));
  }
  wire.queries.clear();clock.now+=30000;r.worker_step(clock.now);
  assert(wire.queries.size()==1&&wire.queries[0].find("/printer/objects/query?")==0);
  wire.queries.clear();clock.now+=300000;r.worker_step(clock.now);
  assert(wire.queries.size()==1&&RuntimeReceiptTest::status(r).value("fresh",false));
  wire.extra_status["wm_material"]["session_id"]="restarted";
  wire.queries.clear();clock.now+=700;r.worker_step(clock.now);
  assert(RuntimeReceiptTest::status(r).value("fresh",false));
  assert(wire.queries.size()==3&&wire.queries[1]=="/printer/objects/list");
  assert(RuntimeReceiptTest::status(r).value("session","")=="restarted");
  wire.queries.clear();clock.now+=700;r.worker_step(clock.now);
  assert(wire.queries.size()==1&&RuntimeReceiptTest::status(r).value("fresh",false));
  // A failed rediscovery still invalidates current status; no retry loop.
  wire.extra_status["wm_material"]["session_id"]="again";
  wire.on_get=[](const std::string&path){if(path=="/printer/objects/list")throw std::runtime_error("discovery failed");};
  wire.queries.clear();clock.now+=700;r.worker_step(clock.now);
  assert(!RuntimeReceiptTest::status(r).value("fresh",false)&&wire.queries.size()==2);
  wire.on_get={};wire.queries.clear();clock.now+=700;r.worker_step(clock.now);
  assert(wire.queries.size()==2&&RuntimeReceiptTest::status(r).value("fresh",false));
  wire.extra_status["wm_material"]["afc_metadata"]["owner"]="openace";
  wire.queries.clear();clock.now+=700;r.worker_step(clock.now);
  assert(!RuntimeReceiptTest::status(r).value("fresh",false));
  wire.ace_present=true;wire.ace={{"session_id",42}};wire.queries.clear();clock.now+=700;r.worker_step(clock.now);
  assert(wire.queries.size()==2&&wire.queries[1].find("openace=")!=std::string::npos);
  assert(RuntimeReceiptTest::status(r).value("fresh",false));
  wire.ace_present=false;wire.extra_status["wm_material"]["afc_metadata"]["owner"]="standalone";
  wire.queries.clear();clock.now+=700;r.worker_step(clock.now);
  assert(!RuntimeReceiptTest::status(r).value("fresh",false));
  wire.queries.clear();clock.now+=700;r.worker_step(clock.now);
  assert(wire.queries.size()==2&&wire.queries[1].find("openace=")==std::string::npos);
  assert(RuntimeReceiptTest::status(r).value("fresh",false));
  wire.on_get=[](const std::string&){throw std::runtime_error("status transport failed");};
  clock.now+=700;r.worker_step(clock.now);
  assert(!RuntimeReceiptTest::status(r).value("fresh",false));
  wire.on_get={};wire.queries.clear();clock.now+=700;r.worker_step(clock.now);
  assert(wire.queries.size()==2&&RuntimeReceiptTest::status(r).value("fresh",false));
  wire.extra_status["webhooks"]={{"state","startup"}};
  clock.now+=700;r.worker_step(clock.now);
  wire.extra_status["webhooks"]={{"state","ready"}};
  wire.queries.clear();clock.now+=700;r.worker_step(clock.now);
  assert(wire.queries.size()==2&&RuntimeReceiptTest::status(r).value("fresh",false));
 }

 // Leaving a preview must stop its periodic metadata/roots requests. Hidden
 // file work must not consume the printer-status freshness budget forever.
 {
  Http wire;wire.ace_present=false;Port clock;clock.now=10000;
  wmp_openace::UiChannel c;Runtime r(wire,clock,c);
  assert(r.prepare_stock_preview("folder/part.gcode",false,false,true));
  r.worker_step(clock.now);
  bool metadata=false;for(const auto&q:wire.queries)if(q.find("/server/files/metadata?")==0)metadata=true;
  assert(metadata);
  RuntimeReceiptTest::preview_tick(r); // closed page, no outstanding submission
  assert(!RuntimeReceiptTest::preview_session(r));
  wire.queries.clear();clock.now+=6000;r.worker_step(clock.now);
  for(const auto&q:wire.queries)assert(q.find("/server/files/")!=0);
  assert(RuntimeReceiptTest::status(r).value("fresh",false));
 }

 // Preview I/O must follow status publication, including the first lookup.
 // Cached metadata becomes visible on the next poll without renewing the age
 // of printer evidence when a file request takes too long.
 {
  Http wire;wire.ace_present=false;Port clock;clock.now=10000;
  wmp_openace::UiChannel c;Runtime r(wire,clock,c);r.worker_step(clock.now);
  assert(r.prepare_stock_preview("folder/part.gcode",false,false,true));
  clock.now+=2001;bool looked_up=false;
  wire.on_get=[&](const std::string&q){if(q.find("/server/files/metadata?")!=0)return;
   looked_up=true;assert(RuntimeReceiptTest::status(r).value("fresh",false));
   clock.now+=2001;assert(!RuntimeReceiptTest::status(r).value("fresh",false));
  };
  r.worker_step(clock.now);assert(looked_up);
  assert(!RuntimeReceiptTest::status(r).value("fresh",false));
  wire.on_get={};r.worker_step(clock.now);
  auto current=RuntimeReceiptTest::status(r);assert(current.value("fresh",false));
  assert(current.at("files").at(0).at("sliced").size()==2);
  clock.now+=5000;wire.on_get=[&](const std::string&q){if(q.find("/server/files/metadata?")!=0)return;
   const auto during=RuntimeReceiptTest::status(r);assert(during.value("fresh",false));
   assert(during.at("files").at(0).at("sliced").size()==2);
   throw std::runtime_error("file lookup timeout");
  };
  r.worker_step(clock.now);assert(RuntimeReceiptTest::status(r).value("fresh",false));
  clock.now+=700;wire.on_get={};r.worker_step(clock.now);
  current=RuntimeReceiptTest::status(r);assert(current.value("fresh",false));
  assert(!current.at("files").at(0).value("metadata_error","").empty());
 }

 // Missing metadata is recoverable through read-only file inspection.
 for(int mode=0;mode<3;++mode){
  struct Missing:Http{std::string root;Json metadata;std::string get(const std::string&path)override{
   if(path.find("/server/files/metadata?")==0){
    if(metadata.is_null())throw std::runtime_error("No slicer metadata");
    return Json{{"result",metadata}}.dump();
   }
   if(path=="/server/files/roots")return Json{{"result",Json::array({{{"name","gcodes"},{"path",root}}})}}.dump();
   return Http::get(path);
  }} wire;wire.ace_present=false;wire.extra_status={{"wm_material",{{"print_material_confirmation_protocol",1}}}};
  char directory[]="/tmp/wmp-native-inspect-XXXXXX";assert(::mkdtemp(directory));wire.root=directory;
  const auto path=wire.root+"/no-metadata.gcode";{std::ofstream file(path);file<<"START_PRINT INITIAL_TOOL=0\nG1 X10\n";
   if(mode)file<<"; EXECUTABLE_BLOCK_END\n; filament used [mm] = 0,12.34\n; CONFIG_BLOCK_START\n; CONFIG_BLOCK_END\n";
  }
  if(mode){
   struct stat st{};assert(!::stat(path.c_str(),&st));
   wire.metadata={{"filename","no-metadata.gcode"},{"size",st.st_size},{"modified",double(st.st_mtim.tv_sec)+double(st.st_mtim.tv_nsec)/1.e9},
                  {"filament_type","PLA;PETG"},{"preset_colours","#abcdef;#aabbcc"}};
   if(mode==2)wire.metadata["filament_used_mm"]=Json::array({3,0});
  }
  Port clock;clock.now=10000;wmp_openace::UiChannel c;Runtime r(wire,clock,c);
  assert(r.prepare_stock_preview("no-metadata.gcode",false,false,true));r.worker_step(clock.now);clock.now+=700;r.worker_step(clock.now);
  const auto file=RuntimeReceiptTest::status(r).at("files").at(0);assert(file.value("metadata_error","").empty());
  // Mode 1: the body selects T0 while the footer reports only T1; both are rows.
  assert(file.at("sliced").size()==(mode==1?2u:1u));
  const auto& row=file["sliced"][mode==1?1:0];
  assert(row["id"]==(mode==1?"1":"0")&&row["material"]==(mode==1?"PETG":mode==2?"PLA":"Unknown"));
  if(mode==1)assert(row["color"]=="#aabbcc"&&row["filament_used_mm"]==12.34);
  if(mode==1)assert(file["sliced"][0]["id"]=="0"&&file["sliced"][0]["material"]=="PLA"&&!file["sliced"][0].contains("filament_used_mm"));
  assert(file["file_identity"]["size"].get<int>()>0);::unlink(path.c_str());::rmdir(directory);
 }

 // Native Maintenance entry, Measure and Stop transport.
 {
  struct BedWire:Http{std::atomic<unsigned>calls{0};std::string script;
   std::string post(const std::string&path,const std::string&body)override{
    assert(path=="/printer/gcode/script");script=Json::parse(body).at("script");++calls;
    return "{\"result\":\"ok\"}";
   }
  } command;
  struct BedStop:Http{std::atomic<unsigned>calls{0};Json sent;
   std::string post(const std::string&path,const std::string&body)override{
    assert(path=="/printer/wmp/calibration/cancel");sent=Json::parse(body);++calls;
    return R"({"result":{"state":"requested"}})";
   }
  } cancel;
  Http wire,preview,off;Port clock;wmp_openace::UiChannel channel;Runtime bed(wire,clock,channel);
  bed.enable_background(command,preview,off);bed.enable_calibration_cancel(cancel);
  const std::string session(32,'a');
  auto ready=data;
  ready.update(Json{{"fresh",true},{"owner","standalone"},{"job",{{"state","idle"}}},
                    {"bed_level",{{"protocol",1},{"result",Json::object()}}},
                    {"calibration_session",session},{"calibration_attempt_protocol",1},{"calibration_cancel_protocol",2}});
  for(auto key:{"filament_operation","toolhead_operation","operation"})ready.erase(key);
  RuntimeReceiptTest::adoption_status(bed,ready,Json::object(),clock.now);
  auto*container=fake::make(fake::screen);auto*back=fake::make(container);
  fake::bind(back,reinterpret_cast<void(*)(void*)>(maintenance_event),7,reinterpret_cast<void*>(1));
  bed.install_bed_level_entry();
  auto find=[](fake::Node*where,const std::string&value)->fake::Node*{
   for(const auto&node:fake::nodes)if(node->live&&node->text==value)
    for(auto*p=node->parent;p;p=p->parent)if(p==where)return node.get();
   return nullptr;
  };
  assert(find(container,"BED LEVEL"));
  fake::send(find(container,"BED LEVEL")->parent,7);
  auto*panel=fake::sys->children.back();
  assert(find(panel,"MEASURE")&&command.calls==0);
  fake::send(find(panel,"MEASURE")->parent,7);
  test_wait([&]{return command.calls!=0;});
  assert(command.calls==1&&bed.stock_calibration_reserved());
  const auto request=RuntimeReceiptTest::calibration_request(bed);
  assert(command.script=="_WMP_BED_LEVEL SESSION="+session+" REQUEST="+request+" SEQUENCE=0");
  ready["bed_level"]["result"]={{"session",session},{"request",request},{"state","measuring"},{"point",2}};
  RuntimeReceiptTest::adoption_status(bed,ready,Json::object(),clock.now);bed.update_bed_level(ready);
  assert(find(panel,"Measuring screw 2 of 4")&&find(panel,"STOP"));
  fake::send(find(panel,"STOP")->parent,7);
  test_wait([&]{return cancel.calls!=0;});
  assert(cancel.calls==1&&cancel.sent==Json({{"request",request}}));
  auto foreign=ready;foreign["bed_level"]["result"].update(Json{{"request",std::string(32,'f')},{"state","stopped"}});
  bed.update_bed_level(foreign);assert(bed.stock_calibration_reserved());
  ready["bed_level"]["result"]["state"]="stopped";
  test_wait([&]{return !bed.stock_calibration_reserved();},[&]{bed.update_bed_level(ready);std::this_thread::yield();});
  assert(!bed.stock_calibration_reserved()&&find(panel,"CLOSE")&&find(panel,"MEASURE"));
  fake::send(find(panel,"CLOSE")->parent,7);assert(!panel->live);
  fake::del(container);
  StockBedLevel results;
  assert(results.create(fake::sys));
  panel=fake::sys->children.back();
  const auto rows=Json::array({
   {{"corner",0},{"reference",true},{"repeatability",0.012}},
   {{"corner",1},{"turns","00:00"},{"repeatability",0.0}},
   {{"corner",2},{"direction","CW"},{"turns","00:15"},{"repeatability",0.031}},
   {{"corner",3},{"direction","CCW"},{"turns","00:08"}}
  });
  results.update({{"state","complete"},{"fresh",true},{"rows",rows}});
  assert(find(panel,"Front right\nReference\nProbe spread 0.012 mm"));
  assert(find(panel,"Front left\nNo adjustment\nProbe spread 0.000 mm"));
  assert(find(panel,"Rear left\nClockwise 00:15\nProbe spread 0.031 mm"));
  assert(find(panel,"Rear right\nCounter-clockwise 00:08"));
  results.update({{"state","complete"},{"fresh",false},{"rows",rows}});
  assert(find(panel,"Front right")&&!find(panel,"Front right\nReference\nProbe spread 0.012 mm"));
  results.update({{"state","failed"},{"fresh",true},{"unstable",Json::array({
   {{"corner",1},{"repeatability",0.10}}
  })}});
  assert(find(panel,"Front left\nInconsistent readings\nProbe spread 0.100 mm"));
  assert(find(panel,"Rear left")&&!find(panel,"Rear left\nClockwise 00:15\nProbe spread 0.031 mm"));
  results.dismiss();
 }
 // Paused dock recovery sends only the explicitly confirmed XY action.
 {
  struct DockWire:Http{
   std::atomic<unsigned> calls{0};
   std::string script;
   std::string post(const std::string&path,const std::string&body)override{
    assert(path=="/printer/gcode/script");script=Json::parse(body).at("script");
    ++calls;throw std::runtime_error("Loopback response timed out");
   }
  } command;
  Http wire,preview,off;Port clock;wmp_openace::UiChannel channel;Runtime dock(wire,clock,channel);
  dock.enable_background(command,preview,off);
  const std::string request(32,'a');
  Json data={{"fresh",true},{"owner","standalone"},{"job",{{"state","paused"}}},
    {"toolchange_pause",{{"dock_rehome",{{"state","needs_clearance"},{"request",request},{"head","h2"}}}}}};
  RuntimeReceiptTest::adoption_status(dock,data,Json::object(),clock.now);
  RuntimeReceiptTest::dock_notice(dock,data);
  auto find_confirm=[](){
   for(const auto&node:fake::nodes)if(node->live&&node->text=="REHOME X/Y")return node->parent;
   return static_cast<fake::Node*>(nullptr);
  };
  assert(find_confirm()&&command.calls==0);
  auto stale=data;stale["fresh"]=false;
  RuntimeReceiptTest::dock_notice(dock,stale);
  assert(!find_confirm()&&command.calls==0);
  auto&offer=data["toolchange_pause"]["dock_rehome"];offer.erase("request"); // Klipper part 2: no request id.
  RuntimeReceiptTest::adoption_status(dock,data,Json::object(),clock.now);
  RuntimeReceiptTest::dock_notice(dock,data);
  auto*confirm=find_confirm();assert(confirm);
  fake::send(confirm,7);
  test_wait([&]{return command.calls!=0;});
  assert(command.calls==1&&command.script=="_WMP_DOCK_REHOME_XY");
  // The result is keyed on its state, not a request id (Klipper part 2 sends
  // none): an earlier fault's result present at the press is not this one.
  const auto success=[](){
   for(const auto&node:fake::nodes)if(node->live&&node->text=="X and Y rehomed. Use Resume to retry the tool change.")return true;
   return false;
  };
  RuntimeReceiptTest::dock_notice(dock,data);assert(!success());
  auto receipt=data;
  auto& result=receipt["toolchange_pause"]["dock_rehome_result"];
  result={{"state","complete"}};
  RuntimeReceiptTest::dock_notice(dock,receipt);
  assert(success()&&command.calls==1);
  RuntimeReceiptTest::close_dock_notice(dock);
  // Part 2 results are {state} only: a failure that matches the result shown
  // before the press is still reported once the run was seen running.
  {
   const auto failed=[](){for(const auto&node:fake::nodes)if(node->live&&node->text=="XY rehoming failed. The print remains paused.")return true;return false;};
   auto again=data;again["toolchange_pause"]["dock_rehome"]["head"]="h1";
   again["toolchange_pause"]["dock_rehome_result"]={{"state","failed"}};
   RuntimeReceiptTest::adoption_status(dock,again,Json::object(),clock.now);RuntimeReceiptTest::dock_notice(dock,again);
   auto*retry=find_confirm();assert(retry);fake::send(retry,7);
   test_wait([&]{return command.calls>=2;});
   assert(command.calls==2);
   RuntimeReceiptTest::dock_notice(dock,again);assert(!failed()); // The old result.
   auto running=again;running["toolchange_pause"]["dock_rehome_result"]={{"state","running"}};
   RuntimeReceiptTest::dock_notice(dock,running);assert(!failed());
   RuntimeReceiptTest::dock_notice(dock,again);assert(failed());
  }
  RuntimeReceiptTest::close_dock_notice(dock);
 }
 // Standalone Home controls use the same bound Cancel transport, with no
 // vendor status-loop worker or synchronous LVGL motion dispatch.
 for(unsigned action=10;action<=14;++action){
  struct HomeWire:Http{std::atomic<unsigned>calls{0};std::string script;bool fail=false;
   std::string post(const std::string&path,const std::string&body)override{assert(path=="/printer/gcode/script");script=Json::parse(body).at("script");++calls;if(fail)throw std::runtime_error("connection lost");return "{\"result\":\"ok\"}";}
  } command;
  struct CancelWire:Http{std::atomic<unsigned>calls{0};Json sent;
   std::string post(const std::string&path,const std::string&body)override{assert(path=="/printer/wmp/calibration/cancel");sent=Json::parse(body);++calls;return R"({"result":{"state":"requested"}})";}
  } cancel;
  struct StopWire:Http{std::atomic<unsigned>calls{0};Json sent;
   std::string post(const std::string&path,const std::string&body)override{
    assert(path=="/printer/wmp/bed_clearance/stop");sent=Json::parse(body);++calls;return "{}";
   }
  } off;
  Http wire,preview;Port clock;wmp_openace::UiChannel ch;Runtime home(wire,clock,ch);
  home.enable_background(command,preview,off);home.enable_calibration_cancel(cancel);
  auto ready=data;ready["fresh"]=true;ready["owner"]="standalone";ready["job"]={{"state","idle"}};
  const std::string session(32,'a');ready["calibration_session"]=session;ready["calibration_failed"]="";ready["calibration_active"]=false;
  ready["calibration_attempt_protocol"]=1;ready["calibration_cancel_protocol"]=2;ready["homing_operation_protocol"]=1;ready["calibration_attempt"]=Json::object();
  if(action==14)ready["bed_clearance_protocol"]=1;
  for(auto key:{"filament_operation","toolhead_operation","operation"})ready.erase(key);
  RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);
  auto*button=fake::make(fake::screen);fake::Event click{button,7,reinterpret_cast<void*>(action)};
  wmp_openace::runtime.store(&home);
  auto external=ready;external["owner"]="openace";RuntimeReceiptTest::adoption_status(home,external,Json::object(),clock.now);
  const auto delegated=fake::home_events;wmp_openace::original_home_event.store(+[](void*){++fake::home_events;});
  wmp_openace::unified_home_event(&click);assert(fake::home_events==delegated+1&&!home.home_active()&&command.calls==0);
  external["fresh"]=false;RuntimeReceiptTest::adoption_status(home,external,Json::object(),clock.now);
  wmp_openace::unified_home_event(&click);assert(fake::home_events==delegated+1&&!home.home_active()&&command.calls==0);
  wmp_openace::original_home_event.store(nullptr);RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);
  button->flags|=1;wmp_openace::unified_home_event(&click);assert(!home.home_active()&&command.calls==0);button->flags&=~1U;
  button->state|=128;wmp_openace::unified_home_event(&click);assert(!home.home_active()&&command.calls==0);button->state&=~128U;
  wmp_openace::unified_home_event(&click);wmp_openace::runtime.store(nullptr);
  assert(home.home_active()&&home.stock_calibration_reserved());
  test_wait([&]{return RuntimeReceiptTest::home_delivered(home);});
  assert(RuntimeReceiptTest::home_delivered(home)&&command.calls==1);
  const auto request=RuntimeReceiptTest::calibration_request(home);
  const char*encoded[]={"4732382058","4732382059","47323820582059","473238205a","473238"};
  assert(command.script=="_WMP_HOME_COMMAND HEX="+std::string(encoded[action-10])+" SESSION="+session+" REQUEST="+request+" SEQUENCE=0"+(action==14?" CLEARANCE_RECOVERY=1":""));
  home.update_home();assert(home.stock_calibration_reserved()); // HTTP success is not result authority.
  unsigned layouts=0;for(const auto&node:fake::nodes)layouts+=node->layout_updates;
  for(unsigned tick=0;tick<10;++tick){home.update_home();}
  unsigned after_layouts=0;for(const auto&node:fake::nodes)after_layouts+=node->layout_updates;
  assert(layouts==after_layouts); // Unchanged Home status does not rebuild widgets.
  auto*root=fake::sys->children.back();fake::Node*cancel_button=nullptr;
  for(auto*n:root->children)if(!n->children.empty()&&n->children[0]->text=="CANCEL")cancel_button=n;
  assert(cancel_button);fake::send(cancel_button,7);
  test_wait([&]{return cancel.calls.load()!=0;});
  assert(cancel.calls==1&&cancel.sent==Json({{"request",request}}));
  assert(!home.begin_home(action)&&command.calls==1);RuntimeReceiptTest::close_maintenance_notice(home);
  ready["calibration_attempt"]={{"protocol",1},{"session",session},{"request",request},{"operation","home"},{"state","failed"},{"error","Homing cancelled"},{"cancel_requested",true},{"cancel_cleanup",{{"state","complete"},{"offsets","not_needed"},{"park","held"},{"error",""}}}};
  auto stale=ready;stale["fresh"]=false;RuntimeReceiptTest::adoption_status(home,stale,Json::object(),clock.now);home.update_home();assert(!RuntimeReceiptTest::home_terminal(home));
  auto foreign=ready;foreign["calibration_attempt"]["request"]=std::string(32,'f');RuntimeReceiptTest::adoption_status(home,foreign,Json::object(),clock.now);home.update_home();assert(!RuntimeReceiptTest::home_terminal(home)&&home.stock_calibration_reserved());
  RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);home.update_home();assert(RuntimeReceiptTest::home_terminal(home)&&!home.stock_calibration_reserved());
  if(action==14){
   const auto recovery_ticket=std::string(32,'d');
   ready["calibration_attempt"]["cancel_requested"]=false;
   ready["bed_clearance"]={{"ticket",recovery_ticket},{"request",request},{"state","blocked"},{"sequence",0},{"raised_mm",0.},{"target_mm",0.}};
   RuntimeReceiptTest::close_home(home);
   RuntimeReceiptTest::waiting_home(home,session,request);
   RuntimeReceiptTest::deliver_home(home);
   RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);
   home.update_home();
   auto*panel=fake::sys->children.back();
   auto find_action=[&](const char*label)->fake::Node*{
    for(auto*n:panel->children)if(!(n->flags&1)&&!n->children.empty()&&n->children[0]->text==label)return n;
    return nullptr;
   };
   assert(find_action("RAISE BED")&&find_action("CLOSE"));
   fake::send(find_action("RAISE BED"),7);
   assert(find_action("START LIFT")&&find_action("BACK")&&command.calls==1);
   bool warning_found=false;
   for(const auto&node:fake::nodes)if(node->live&&node->text.find("Warning: Z is unhomed.")==0){
    for(auto*parent=node->parent;parent;parent=parent->parent)if(parent==panel)
     warning_found=node->text.find("Keep hands clear")!=std::string::npos
      &&node->text.find("ready to tap STOP")!=std::string::npos;
   }
   assert(warning_found);
   fake::send(find_action("BACK"),7);
   assert(find_action("RAISE BED"));
   auto wait_calls=[](const std::atomic<unsigned>&calls,unsigned count){
    test_wait([&]{return calls>=count;});
    assert(calls==count);
   };
   const auto publish=[&](const char*state,int sequence,double raised,double target){
    auto&receipt=ready["bed_clearance"];
    receipt.update(Json{{"state",state},{"sequence",sequence},{"raised_mm",raised},{"target_mm",target}});
    RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);
    home.update_home();
   };
   fake::send(find_action("RAISE BED"),7);
   fake::send(find_action("START LIFT"),7);
   wait_calls(command.calls,2);
   assert(command.script=="_WMP_RAISE_BED_CLEARANCE TICKET="+recovery_ticket+
          " CONFIRM=1 CLEAR_MM=150.000000 SEQUENCE=0");
   publish("probe_already_triggered",1,0.,150.);
   assert(find_action("RETRY LIFT")&&!find_action("HOME Z"));
   fake::send(find_action("RETRY LIFT"),7);
   assert(find_action("START LIFT"));
   fake::send(find_action("BACK"),7);
   publish("probe_unsettled",1,0.,150.);
   assert(find_action("RETRY LIFT")&&find_action("CLOSE")&&!find_action("HOME Z"));
   {bool unsettled_text=false;
    for(const auto&node:fake::nodes)if(node->live&&node->text=="The bed sensor would not settle. Restart and try again, or raise the bed from Fluidd.")unsettled_text=true;
    assert(unsettled_text);}
   fake::send(find_action("RETRY LIFT"),7);
   assert(find_action("START LIFT"));
   fake::send(find_action("BACK"),7);
   publish("raising",1,20.,150.);
   assert(find_action("STOP"));
   fake::send(find_action("STOP"),7);
   wait_calls(off.calls,1);
   assert(off.sent==Json::object()); // Klipper stops the lift running now.
   publish("stopping",1,20.,150.);
   assert(!find_action("STOP")&&!find_action("HOME Z"));
   publish("clear",1,22.,150.);
   assert(find_action("RAISE MORE")&&find_action("HOME Z"));
   fake::send(find_action("RAISE MORE"),7);
   fake::send(find_action("START LIFT"),7);
   wait_calls(command.calls,3);
   assert(command.script=="_WMP_RAISE_BED_CLEARANCE TICKET="+recovery_ticket+
          " CONFIRM=1 CLEAR_MM=128.000000 SEQUENCE=1");
   publish("contact",2,24.,150.);
   assert(!find_action("RAISE MORE")&&find_action("HOME Z"));
   fake::send(find_action("HOME Z"),7);
   assert(find_action("BACK"));
   fake::send(find_action("HOME Z"),7);
   wait_calls(command.calls,4);
   assert(command.script=="_WMP_HOME_Z_BOTTOM RECOVERY_TICKET="+recovery_ticket+" CONFIRM=1 SEQUENCE=2");
   publish("homing",3,24.,150.);
   assert(!find_action("DONE"));
   ready["z_reference_valid"]=true;
   publish("homed",3,24.,150.);
   assert(find_action("DONE"));
   fake::send(find_action("DONE"),7);
   assert(!home.home_active());
   ready["fresh"]=false;
   ready["printer_state"]="shutdown";
   ready["platform_stall_recovery_pending"]=true;
   ready["bed_clearance"]=Json::object();
   RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);
   home.update_home();
   panel=fake::sys->children.back();
   assert(find_action("RESTART")&&!find_action("RAISE BED")&&command.calls==4);
   fake::send(find_action("RESTART"),7);
   wait_calls(command.calls,5);
   assert(command.script=="FIRMWARE_RESTART");
   ready["fresh"]=true;
   ready["printer_state"]="ready";
   ready["calibration_session"]=std::string(32,'e');
   ready["platform_stall_recovery_pending"]=false;
   ready["bed_clearance"]={{"origin","platform_stall"},{"ticket",std::string(32,'f')},
                          {"state","blocked"},{"sequence",0},{"raised_mm",0.}};
   RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);
   home.update_home();
   panel=fake::sys->children.back();
   assert(find_action("RAISE BED")&&!find_action("RESTART")&&command.calls==5);
   fake::send(find_action("RAISE BED"),7);
   fake::send(find_action("START LIFT"),7);
   wait_calls(command.calls,6);
   assert(command.script=="_WMP_RAISE_BED_CLEARANCE TICKET="+std::string(32,'f')+
          " CONFIRM=1 CLEAR_MM=25.000000 SEQUENCE=0");
   publish("clear",1,25.,25.);
   assert(find_action("RAISE MORE"));
   fake::send(find_action("RAISE MORE"),7);
   fake::send(find_action("START LIFT"),7);
   wait_calls(command.calls,7);
   assert(command.script=="_WMP_RAISE_BED_CLEARANCE TICKET="+std::string(32,'f')+
          " CONFIRM=1 CLEAR_MM=125.000000 SEQUENCE=1");
   publish("contact",2,27.,150.);
   fake::send(find_action("CLOSE"),7);
   home.update_home();
   assert(!home.home_active()&&command.calls==7);
   fake::del(button);
   continue;
  }
  assert(cancel_button->children[0]->text=="DONE");fake::send(cancel_button,7);assert(!home.home_active());
  if(action<=12){
   RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);
   if(action==10)command.fail=true;
   assert(home.begin_home(action));
   test_wait([&]{return RuntimeReceiptTest::home_delivered(home);});
   assert(RuntimeReceiptTest::home_delivered(home)&&command.calls==2);
   const auto again_request=RuntimeReceiptTest::calibration_request(home);
   ready["calibration_attempt"]={{"protocol",1},{"session",session},{"request",again_request},{"operation","home"},{"state",action==11?"failed":"complete"},{"error",action==11?"Endstop did not trigger":""}};
   ready["calibration_attempt"]=calibration_attempt_result(ready["calibration_attempt"]);
   assert(!ready["calibration_attempt"].empty());
   if(action==12){ready["calibration_session"]=std::string(32,'c');ready["calibration_attempt"]=Json::object();}
   RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);home.update_home();
   assert(RuntimeReceiptTest::home_terminal(home)&&!home.stock_calibration_reserved());
   if(action==10){
    assert(!home.home_active());home.update_home();assert(!home.home_active()&&command.calls==2);
   }else{
    auto*result_root=fake::sys->children.back();fake::Node*done=nullptr;bool text_found=false;
    const std::string expected=action==11?"Endstop did not trigger":"Klipper restarted.";
    for(const auto&node:fake::nodes)if(node->live)for(auto*p=node->parent;p;p=p->parent)if(p==result_root){if(node->text=="DONE")done=node->parent;if(node->text.find(expected)==0)text_found=true;}
    assert(done&&text_found);home.update_home();assert(command.calls==2);fake::send(done,7);assert(!home.home_active());
   }
  }
  fake::del(button);
 }
 // A fresh backend-owned raw Home is observed without sending a second
 // command. The existing Cancel transport controls it.
 {
  struct RawCancel:Http{std::atomic<unsigned>calls{0};Json sent;
   std::string post(const std::string&path,const std::string&body)override{assert(path=="/printer/wmp/calibration/cancel");sent=Json::parse(body);++calls;return R"({"result":{"state":"requested"}})";}
  } cancel;
  Http wire;unsigned commands=0;wire.on_post=[&]{++commands;};Port clock;wmp_openace::UiChannel ch;Runtime home(wire,clock,ch);home.enable_calibration_cancel(cancel);
  auto ready=data;ready["fresh"]=true;ready["owner"]="standalone";ready["homing_raw_protocol"]=1;ready["calibration_cancel_protocol"]=2;
  const std::string session(32,'a'),request(32,'b');ready["calibration_session"]=session;
  Json attempt={{"protocol",1},{"session",session},{"request",request},{"operation","home"},{"state","pending"},{"error",""},{"home_axes","Y"},{"home_origin","raw"}};
  ready["calibration_attempt"]=calibration_attempt_result(attempt);assert(ready["calibration_attempt"]["home_axes"]=="Y");
  for(unsigned invalid=0;invalid<6;++invalid){
   auto bad=ready;if(invalid==0)bad["fresh"]=false;else if(invalid==1)bad["owner"]="openace";else if(invalid==2)bad["homing_raw_protocol"]=0;
   else if(invalid==3)bad["calibration_attempt"]["request"]=std::string(31,'b');else if(invalid==4)bad["calibration_session"]=std::string(32,'c');else bad["calibration_attempt"]["state"]="complete";
   RuntimeReceiptTest::adoption_status(home,bad,Json::object(),clock.now);home.update_home();assert(!home.home_active()&&commands==0);
  }
  RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);RuntimeReceiptTest::reserve_calibration(home,true);home.update_home();assert(!home.home_active());RuntimeReceiptTest::reserve_calibration(home,false);
  home.update_home();assert(home.home_active()&&home.stock_calibration_reserved()&&commands==0);
  auto*root=fake::sys->children.back();fake::Node*action=nullptr;bool title=false;
  for(const auto&node:fake::nodes)if(node->live)for(auto*p=node->parent;p;p=p->parent)if(p==root){if(node->text=="CANCEL")action=node->parent;if(node->text=="Home Y")title=true;}
  assert(action&&title);fake::send(action,7);
  test_wait([&]{return cancel.calls.load()!=0;});
  assert(cancel.calls==1&&cancel.sent==Json({{"request",request}})&&commands==0);
  attempt["state"]="failed";attempt["error"]="Homing cancelled";attempt["cancel_requested"]=true;attempt["cancel_cleanup"]={{"state","complete"},{"offsets","not_needed"},{"park","held"},{"error",""}};
  ready["calibration_attempt"]=calibration_attempt_result(attempt);RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);home.update_home();
  assert(RuntimeReceiptTest::home_terminal(home)&&!home.stock_calibration_reserved()&&action->children[0]->text=="DONE");
  // A second console Home replaces an old result pane immediately, so the
  // current motion has CANCEL even if DONE was never pressed for the last run.
  auto next=attempt;next["request"]=std::string(32,'c');next["state"]="pending";next["error"]="";next["home_axes"]="X";next.erase("cancel_requested");next.erase("cancel_cleanup");
  ready["calibration_attempt"]=calibration_attempt_result(next);RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);home.update_home();
  assert(!RuntimeReceiptTest::home_terminal(home)&&home.stock_calibration_reserved()&&RuntimeReceiptTest::calibration_request(home)==std::string(32,'c'));
  auto older=attempt;older["state"]="pending";ready["calibration_attempt"]=calibration_attempt_result(older);RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);home.update_home();assert(RuntimeReceiptTest::calibration_request(home)==std::string(32,'c'));
  next["state"]="complete";ready["calibration_attempt"]=calibration_attempt_result(next);RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);home.update_home();assert(RuntimeReceiptTest::home_terminal(home));
  assert(!home.home_active()&&commands==0);
  // A newly published foreign Home replaces a lost-response local wait.
  // Control follows the live Home immediately, rather than waiting for that
  // old connection to time out.
  RuntimeReceiptTest::waiting_home(home,session,std::string(32,'d'));
  next["request"]=std::string(32,'e');next["state"]="pending";
  ready["calibration_attempt"]=calibration_attempt_result(next);RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);home.update_home();
  assert(RuntimeReceiptTest::calibration_request(home)==std::string(32,'e')&&RuntimeReceiptTest::home_delivered(home)&&!RuntimeReceiptTest::home_terminal(home)&&commands==0);
  next["state"]="complete";ready["calibration_attempt"]=calibration_attempt_result(next);RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);home.update_home();assert(RuntimeReceiptTest::home_terminal(home));RuntimeReceiptTest::close_home(home);
 }
 // Worker shutdown cancels queued work, rejects new work, and joins the one
 // already executing task without dropping its completion.
 {
  std::mutex gate;std::condition_variable wake;bool entered=false,release=false;int finished=0,queued=0;
  {BoundedWorker worker;assert(worker.submit(0,[&]{std::unique_lock<std::mutex>lock(gate);entered=true;wake.notify_all();wake.wait(lock,[&]{return release;});++finished;}));
   {std::unique_lock<std::mutex>lock(gate);assert(wake.wait_for(lock,test_wait_deadline,[&]{return entered;}));}
   assert(worker.submit(1,[&]{++queued;}));assert(worker.submit(2,[&]{++queued;}));worker.request_stop();assert(!worker.submit(0,[&]{++queued;}));
   {std::lock_guard<std::mutex>lock(gate);release=true;}wake.notify_all();
  }
  assert(finished==1&&queued==0);
 }

 // Production background transports isolate blocked command and preview work.
 {
  struct Delayed:Http{
   std::mutex gate;std::condition_variable changed;bool entered=false,released=false,block_get=false;std::vector<std::string>scripts;
   std::string post(const std::string&,const std::string&body)override{
    std::unique_lock<std::mutex>lock(gate);scripts.push_back(Json::parse(body).at("script"));entered=true;changed.notify_all();changed.wait(lock,[&]{return released;});return "{\"result\":\"ok\"}";
   }
   std::string get(const std::string&path)override{if(block_get&&path.find("/server/files/metadata?")==0){std::unique_lock<std::mutex>lock(gate);entered=true;changed.notify_all();changed.wait(lock,[&]{return released;});}return Http::get(path);}
   void wait(){std::unique_lock<std::mutex>lock(gate);assert(changed.wait_for(lock,test_wait_deadline,[&]{return entered;}));}
   void release(){std::lock_guard<std::mutex>lock(gate);released=true;changed.notify_all();}
  } commands,preview,off;
  preview.block_get=true;off.released=true;
  Http status;status.ace_present=false;Port clock;clock.now=10000;
  status.extra_status={{"wm_material",{{"session_id","before"},{"heater_settings",{{"extruder",{{"min_temp",0},{"max_temp",290}}}}}}}};
  wmp_openace::UiChannel c;Runtime r(status,clock,c);r.worker_step(clock.now);
  clock.now+=2855;assert(RuntimeReceiptTest::status(r).value("status_age_ms",0)==2855);assert(!RuntimeReceiptTest::status(r).value("fresh",true));assert(RuntimeReceiptTest::status(r).value("display_fresh",false));
  clock.now+=1146;assert(!RuntimeReceiptTest::status(r).value("display_fresh",true));r.worker_step(clock.now);
  r.enable_background(commands,preview,off);
  assert(RuntimeReceiptTest::queue_temperature(r).state=="pending");
  clock.now+=700;r.worker_step(clock.now);commands.wait();
  assert(r.prepare_stock_preview("folder/first.gcode",false,false,true));clock.now+=700;r.worker_step(clock.now);preview.wait();
  for(int i=0;i<5;++i){clock.now+=700;r.worker_step(clock.now);assert(RuntimeReceiptTest::status(r).value("fresh",false));}
  assert(commands.scripts.size()==1);
  // Old status/history and an occupied command connection never prevent Off.
  clock.now+=5000;assert(!RuntimeReceiptTest::status(r).value("fresh",false));
  assert(RuntimeReceiptTest::heater_off(r,2));off.wait();assert(off.scripts[0]=="SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=0");
  // A target goes over the same heater transport, whatever the status age.
  assert(RuntimeReceiptTest::temperature(r,Json::object(),210));
  test_wait([&]{std::lock_guard<std::mutex>lock(off.gate);return off.scripts.size()==2;});
  {std::lock_guard<std::mutex>lock(off.gate);assert(off.scripts.size()==2&&off.scripts[1]=="SET_HEATER_TEMPERATURE HEATER=extruder2 TARGET=210");}
  auto context=RuntimeReceiptTest::status(r);context["fresh"]=true;RuntimeReceiptTest::pending_app(r,context);
  assert(r.prepare_stock_preview("folder/second.gcode",false,false,true));
  assert(RuntimeReceiptTest::app_operation(r)["id"]=="previous-start");
  status.extra_status["wm_material"]["session_id"]="after";clock.now+=700;r.worker_step(clock.now);
  assert(!RuntimeReceiptTest::app_preview(r).value("can_start",true));RuntimeReceiptTest::preview_back(r);
  assert(r.prepare_stock_preview("folder/third.gcode",false,false,true));
  assert(RuntimeReceiptTest::app_operation(r)["id"]=="previous-start");
  commands.release();preview.release();assert(RuntimeReceiptTest::finish_preview(r)!="folder/first.gcode");
 }

 // Publish received status before waiting on a command RPC. A blocked command
 // must not conceal a fresh observation, nor extend its two-second lifetime.
 {
  Http wire;wire.ace_present=false;Port clock;clock.now=10000;
  wire.extra_status={{"wm_material",{{"heater_settings",{{"extruder",{{"min_temp",0},{"max_temp",290}}}}}}}};
  wmp_openace::UiChannel c;Runtime r(wire,clock,c);r.worker_step(clock.now);
  assert(RuntimeReceiptTest::queue_temperature(r).state=="pending");
  clock.now+=2001;wire.on_get=[&](const std::string&){clock.now+=100;};
  bool posted=false;wire.on_post=[&]{posted=true;
   assert(RuntimeReceiptTest::status(r).value("fresh",false));
   clock.now+=2001;assert(!RuntimeReceiptTest::status(r).value("fresh",false));
  };
  r.worker_step(clock.now);assert(posted);
  assert(!RuntimeReceiptTest::status(r).value("fresh",false));
 }

 // A reconnected native screen tracks the helper's live movement; it does
 // not enqueue another movement to reconstruct its progress indicator.
 {
  Http wire;Port clock;clock.now=10000;wmp_openace::UiChannel channel;Runtime runtime(wire,clock,channel);
  auto state=data;state["fresh"]=true;state["owner"]="openace";state["session"]="ui-session";state["extruder_service_session"]="helper";
  state["extruder_service"]={{"id","live-step"},{"session","helper"},{"head","h2"},{"requested_mm",10},{"state","running"}};
  RuntimeReceiptTest::tool_context(runtime,state,clock.now);RuntimeReceiptTest::update_tool(runtime);
  assert(RuntimeReceiptTest::tool_receipt(runtime)=="live-step");
  state["extruder_service"].update({{"state","complete"},{"settled_mm",10},{"motion_settled",true},{"assist_cleanup","confirmed"}});
  RuntimeReceiptTest::tool_context(runtime,state,clock.now);RuntimeReceiptTest::update_tool(runtime);
  assert(RuntimeReceiptTest::tool_receipt(runtime).empty());
 }

 // Repeated jog taps are dispatched in order, only after confirmed motion,
 // for either owner.
 for(const auto*owner:{"openace","standalone"}){
  Http wire;Port clock;clock.now=10000;wmp_openace::UiChannel channel;Runtime runtime(wire,clock,channel);
  struct JogWire : Http {
   std::vector<std::string> scripts;
   std::string post(const std::string&path,const std::string&body)override{
    assert(path=="/printer/gcode/script");scripts.push_back(Json::parse(body).at("script"));return R"({"result":"ok"})";
   }
  } jog_wire;
  auto*page=fake::make(fake::screen);auto*content=fake::make(page);content->w=670;content->h=340;
  StockFilamentWidgets widgets;widgets.content=content;widgets.count=4;
  for(auto&slot:widgets.slots){slot.card=fake::make(content);slot.number=fake::make(slot.card);slot.colour=fake::make(slot.card);slot.material=fake::make(slot.card);slot.material_label=fake::make(slot.material);}
  RuntimeReceiptTest::attach(runtime,widgets,page,fake::make(content),fake::make(content));
  Json state={{"fresh",true},{"owner",owner},{"session","ace"},{"revision","rev"},
   {"print_helper_session","helper"},{"extruder_service_session","helper"},{"job",{{"state","idle"}}},
   {"capabilities",{{"step",true}}},{"step_reverse",true},{"attachment",{{"state","attached"},{"head","h2"}}},
   {"heads",Json::array({{{"id","h2"},{"can_extrude",true}}})}};
  RuntimeReceiptTest::tool_context(runtime,state,clock.now);
  RuntimeReceiptTest::tool_action(runtime,"extrude");
  const auto first=RuntimeReceiptTest::tool_receipt(runtime);assert(!first.empty());
  RuntimeReceiptTest::tool_action(runtime,"retract");
  RuntimeReceiptTest::tool_action(runtime,"extrude");
  RuntimeReceiptTest::deliver_tool(runtime,jog_wire);
  RuntimeReceiptTest::deliver_tool(runtime,jog_wire);
  assert(jog_wire.scripts.size()==1&&jog_wire.scripts[0].find(" MM=")!=std::string::npos);
  const int mm=std::stoi(jog_wire.scripts[0].substr(jog_wire.scripts[0].find(" MM=")+4));assert(mm>0);
  state["extruder_service"]={{"id",first},{"session","helper"},{"head","h2"},{"requested_mm",mm},
   {"state","complete"},{"settled_mm",mm},{"motion_settled",true}};
  RuntimeReceiptTest::tool_context(runtime,state,clock.now);RuntimeReceiptTest::update_tool(runtime);
  const auto second=RuntimeReceiptTest::tool_receipt(runtime);assert(!second.empty()&&second!=first);
  RuntimeReceiptTest::deliver_tool(runtime,jog_wire);
  assert(jog_wire.scripts.size()==2&&jog_wire.scripts[1].find(" MM=-"+std::to_string(mm)+" ")!=std::string::npos);
  state["extruder_service"].update({{"id",second},{"requested_mm",-mm},{"state","refused"}});
  RuntimeReceiptTest::tool_context(runtime,state,clock.now);RuntimeReceiptTest::update_tool(runtime);
  RuntimeReceiptTest::deliver_tool(runtime,jog_wire);
  assert(jog_wire.scripts.size()==2&&RuntimeReceiptTest::tool_receipt(runtime).empty());
  // A movement this screen did not start: a tap waits for it, then runs.
  state["extruder_service"]={{"id","console"},{"session","helper"},{"head","h2"},{"requested_mm",5},{"state","running"}};
  RuntimeReceiptTest::tool_context(runtime,state,clock.now);RuntimeReceiptTest::update_tool(runtime);
  RuntimeReceiptTest::tool_action(runtime,"extrude");
  RuntimeReceiptTest::deliver_tool(runtime,jog_wire);assert(jog_wire.scripts.size()==2);
  state["extruder_service"].update({{"state","complete"},{"settled_mm",5},{"motion_settled",true}});
  RuntimeReceiptTest::tool_context(runtime,state,clock.now);RuntimeReceiptTest::update_tool(runtime);
  assert(!RuntimeReceiptTest::tool_receipt(runtime).empty()&&RuntimeReceiptTest::tool_receipt(runtime)!="console");
  RuntimeReceiptTest::deliver_tool(runtime,jog_wire);assert(jog_wire.scripts.size()==3&&jog_wire.scripts[2].find(" MM="+std::to_string(mm)+" ")!=std::string::npos);
  fake::del(page);
 }

 // A remembered Toolhead request does not stop a filament edit, and its
 // published result still settles it.
 RuntimeReceiptTest::pending(standalone_runtime,true,"step-old");
 assert(standalone_runtime.begin_stock_edit(0,"brand"));
 RuntimeReceiptTest::pending(standalone_runtime,true,"step-old");
 RuntimeReceiptTest::observe(standalone_runtime,"step-old");
 standalone_runtime.request(7);standalone_runtime.gui_step();
 assert(!RuntimeReceiptTest::pending(standalone_runtime,true));
 RuntimeReceiptTest::pending(standalone_runtime,false,"identity-new");
 RuntimeReceiptTest::observe(standalone_runtime,"identity-new");
 standalone_runtime.request(1);standalone_runtime.gui_step();
 assert(!RuntimeReceiptTest::pending(standalone_runtime,false));
 RuntimeReceiptTest::pending(standalone_runtime,true,"step-new");
 RuntimeReceiptTest::observe(standalone_runtime,"step-new");
 standalone_runtime.request(7);standalone_runtime.gui_step();
 assert(!RuntimeReceiptTest::pending(standalone_runtime,true));
 const auto before_identity_page=stock_calls;
 standalone_runtime.request(11);standalone_runtime.gui_step();
 assert(stock_calls==before_identity_page); // fixture has only physical h0
 standalone_runtime.request(9);standalone_runtime.gui_step();
 assert(stock_calls==before_identity_page+1&&!standalone_runtime.active());
 assert(fake::screen->children.size()==initial_children);
 const auto calls_before_stale=stock_calls;
 port.now=7201;standalone_runtime.request(7);standalone_runtime.gui_step(); // stale observation
 assert(stock_calls==calls_before_stale+1&&!standalone_runtime.active()&&fake::screen->children.size()==initial_children); // Read-only known-owner page remains reachable.

 // Explicit routing fixture for adoption/identity checks below. This used
 // to be initialized incidentally by the removed prototype-preview test.
 http.ace["management"]["units"]={{"ace0",Json::object()}};
 http.ace["management"]["source_settings"]={{"ace0:0",Json::object()}};
 http.ace["default_tool_map"]={{"0",{{"head","h0"},{"unit","ace0"},{"slot",0}}}};
 // Native adoption confirmation reaches the typed backend queue, never HTTP.
 Http adoption_http;adoption_http.ace=http.ace;
 const auto device_context=std::string(64,'c');
 adoption_http.ace["management"]["capabilities"]["unit_add_expect_context"]=1;
 adoption_http.ace["management"]["add_candidates"]=Json::array({{{"expect_context",device_context},{"usb_serial","native-test-device"}}});
 wmp_openace::UiChannel adoption_channel;Runtime adoption_runtime(adoption_http,port,adoption_channel);
 auto adoption_status=project(Json{{"webhooks",{{"state","ready"}}},{"print_stats",{{"state","standby"}}}},adoption_http.ace,true,"wm-screen-process");
 assert(adoption_status["capabilities"]["adopt"]==true);const auto candidate=adoption_status["candidates"][0];
 RuntimeReceiptTest::adoption_status(adoption_runtime,adoption_status,adoption_http.ace,port.now);
 assert(RuntimeReceiptTest::adopt(adoption_runtime,candidate,adoption_status).state=="pending");
 auto adoption_request=adoption_channel.take();assert(adoption_request.request["action"]=="unit_add");
 assert(adoption_request.command.find("EXPECT_CONTEXT="+device_context)!=std::string::npos);adoption_channel.settle(adoption_request.ticket);
 auto changed_adoption=adoption_status;changed_adoption["job"]["state"]="paused";
 RuntimeReceiptTest::adoption_status(adoption_runtime,changed_adoption,adoption_http.ace,port.now);
 assert(RuntimeReceiptTest::adopt(adoption_runtime,candidate,adoption_status).state=="refused");
 changed_adoption=adoption_status;changed_adoption["revision"]="different";
 RuntimeReceiptTest::adoption_status(adoption_runtime,changed_adoption,adoption_http.ace,port.now);
 assert(RuntimeReceiptTest::adopt(adoption_runtime,candidate,adoption_status).state=="refused");

 // Exercise the production save/readback-to-Load continuation with actual
 // runtime/backend admission. No worker runs, so no printer RPC is issued.
 for(const auto*scenario:{"unchanged","cancelled","new_pause","file_position","session","identity_not_read_back","calibration","recovery_hold"}){
  Http load_http;wmp_openace::UiChannel load_channel;Runtime load_runtime(load_http,port,load_channel);
  auto*page=fake::make(fake::screen);auto*content=fake::make(page);content->w=670;content->h=340;
  StockFilamentWidgets widgets;widgets.content=content;widgets.count=4;
  for(auto&slot:widgets.slots){slot.card=fake::make(content);slot.number=fake::make(slot.card);slot.colour=fake::make(slot.card);slot.material=fake::make(slot.card);slot.material_label=fake::make(slot.material);}
  RuntimeReceiptTest::attach(load_runtime,widgets,page,fake::make(content),fake::make(content));
  Json origin={{"fresh",true},{"owner","standalone"},{"session","paused-test"},{"revision","rev"},
   {"job",{{"state","paused"}}},{"capabilities",{{"load",true}}},
   {"heads",Json::array({{{"id","h2"},{"loaded",{{"state","empty"}}}}})},
   {"sources",Json::array({{{"id","external:h2"},{"kind","external"},{"head","h2"},{"available",true},
    {"identity",{{"brand","Sunlu"},{"material","PLA"},{"color","#ffaaaa"}}}}})},
   {"procedures",Json::array({{{"head","h2"},{"source","external:h2"},{"action","load"},{"revision","rev"},{"token",std::string(64,'a')},{"description","Load and purge Head 3"}}})},
   {"paused_filament",{{"available",true},{"head","h2"},{"origin",{{"head","h2"},{"session","paused-test"},{"id",std::string(32,'a')},{"file_position",120}}}}}};
  auto current=origin;const std::string scenario_name=scenario;
  if(scenario_name=="cancelled")current["job"]["state"]="idle";
  if(scenario_name=="new_pause")current["paused_filament"]["origin"]["id"]=std::string(32,'b');
  if(scenario_name=="file_position")current["paused_filament"]["origin"]["file_position"]=121;
  if(scenario_name=="session")current["session"]="restarted";
  if(scenario_name=="identity_not_read_back")current["sources"][0]["identity"]["color"]="#aaaaaa";
  if(scenario_name=="calibration")current["calibration_active"]=true;
  if(scenario_name=="recovery_hold")current["managed_operation_hold"]=true;
  // A completed save continues to the Load confirm; anything that changed
  // meanwhile only matters through live status on the confirm. A printer
  // restart leaves the save unconfirmed instead.
  RuntimeReceiptTest::saved_load(load_runtime,origin,current);
  assert(RuntimeReceiptTest::procedure_active(load_runtime)==(scenario_name!="session"));
  const auto receipt=RuntimeReceiptTest::tool_receipt(load_runtime);assert(receipt.empty()); // Confirm only, no automatic Load.
  RuntimeReceiptTest::update_identity(load_runtime);assert(RuntimeReceiptTest::tool_receipt(load_runtime)==receipt);
  fake::del(page);
 }

 // Standalone saves use the shared source editor too: an unknown metadata
 // result must not leave the printer globally busy after the editor is closed.
 for(bool lost_reply:{false,true}){
  Http wire;wire.on_post=[&]{if(lost_reply)throw std::runtime_error("lost settings response");};
  wmp_openace::UiChannel channel;Runtime r(wire,port,channel);
  Json current={{"fresh",true},{"owner","standalone"},{"session","same-session"},{"revision","rev"},
   {"identity_revision",std::string(64,'a')},{"job",{{"state","idle"}}},
   {"capabilities",{{"save_identity",true}}},
   {"heads",Json::array({{{"id","h0"},{"loaded",{{"state","empty"}}}}})},
   {"sources",Json::array({{{"id","external:h0"},{"kind","external"},{"head","h0"},{"available",true},
    {"identity",{{"brand","Generic"},{"material","PLA"},{"color","#ffffff"}}}}})}};
  auto draft=current["sources"][0];draft["identity"]["color"]="#123456";
  RuntimeReceiptTest::submit_identity(r,current,draft,wire);
  assert(RuntimeReceiptTest::pending(r,false));
  assert(r.stock_maintenance_allowed()); // Metadata receipt is not a machine lock.
  RuntimeReceiptTest::update_identity(r);
  assert(!RuntimeReceiptTest::pending(r,false));
  assert(RuntimeReceiptTest::edit_operation(r)["state"]=="unknown");
  assert(RuntimeReceiptTest::edit_operation(r)["load_after_save"]==false);
  assert(r.stock_maintenance_allowed());
  assert(!RuntimeReceiptTest::procedure_active(r)&&RuntimeReceiptTest::tool_receipt(r).empty());
 }

 // A Brand save from the shared editor on a standard filament: the editor
 // sends additional_colors=[], Klipper stores the profile without it. The
 // confirmed save must release the editor so another head can be edited.
 {
  Http wire;wire.on_post=[]{};wmp_openace::UiChannel channel;Runtime r(wire,port,channel);
  Json data={{"fresh",true},{"owner","standalone"},{"session","brand-session"},{"revision","rev"},
   {"identity_revision",std::string(64,'a')},{"job",{{"state","idle"}}},
   {"capabilities",{{"save_identity",true}}},
   {"heads",Json::array({{{"id","h0"},{"loaded",{{"state","empty"}}}},{{"id","h1"},{"loaded",{{"state","empty"}}}}})},
   {"sources",Json::array({{{"id","external:h0"},{"kind","external"},{"head","h0"},{"available",true},
     {"identity",{{"brand","Generic"},{"material","PLA"},{"color","#ffffff"}}}},
    {{"id","external:h1"},{"kind","external"},{"head","h1"},{"available",true},
     {"identity",{{"brand","Generic"},{"material","PETG"},{"color","#000000"}}}}})}};
  RuntimeReceiptTest::adoption_status(r,data,Json::object(),port.now);
  RuntimeReceiptTest::editor_save(r,data,"external:h0",
   {{"brand","Sunlu"},{"material","PLA"},{"color","#ffffff"},{"additional_colors",Json::array()}});
  assert(RuntimeReceiptTest::pending(r,false));
  assert(RuntimeReceiptTest::editor_reason(r)=="Filament identity save is pending.");
  auto saved=data;saved["identity_revision"]=std::string(64,'b');
  saved["sources"][0]["identity"]={{"brand","Sunlu"},{"material","PLA"},{"color","#ffffff"}};
  RuntimeReceiptTest::settings_readback(r,saved,wire);
  RuntimeReceiptTest::settings_readback(r,saved,wire);
  RuntimeReceiptTest::update_identity(r);
  assert(!RuntimeReceiptTest::pending(r,false));
  assert(RuntimeReceiptTest::edit_operation(r)["state"]=="complete");
  assert(RuntimeReceiptTest::editor_reason(r)!="Filament identity save is pending.");
  // Head 2 opens for editing and saves.
  RuntimeReceiptTest::adoption_status(r,saved,Json::object(),port.now);
  assert(r.begin_stock_edit(1,"brand"));
  RuntimeReceiptTest::editor_save(r,saved,"external:h1",
   {{"brand","Sunlu"},{"material","PETG"},{"color","#000000"},{"additional_colors",Json::array()}});
  assert(RuntimeReceiptTest::pending(r,false));
 }

 // A prior-session settings save must neither block maintenance forever nor
 // resume a deferred Load, even when no old receipt survives in fresh status.
 for(const auto*owner:{"standalone","openace"})for(const auto*action:{"save_identity","save_unit"}){
  Http wire;wmp_openace::UiChannel channel;Runtime r(wire,port,channel);
  Json origin={{"fresh",true},{"owner",owner},{"session","old-session"},{"job",{{"state","idle"}}}};
  RuntimeReceiptTest::pending_edit(r,origin,action);
  RuntimeReceiptTest::adoption_status(r,origin,Json::object(),port.now);
  RuntimeReceiptTest::update_identity(r);assert(r.stock_maintenance_allowed());
  auto changed=origin;changed["session"]="new-session";
  RuntimeReceiptTest::adoption_status(r,changed,Json::object(),port.now-3000);
  RuntimeReceiptTest::update_identity(r);assert(RuntimeReceiptTest::pending(r,false)); // stale evidence cannot release it
  auto unknown=changed;unknown["owner"]="unknown";
  RuntimeReceiptTest::adoption_status(r,unknown,Json::object(),port.now);
  RuntimeReceiptTest::update_identity(r);assert(RuntimeReceiptTest::pending(r,false));
  RuntimeReceiptTest::adoption_status(r,changed,Json::object(),port.now);
  RuntimeReceiptTest::update_identity(r);
  assert(!RuntimeReceiptTest::pending(r,false)&&r.stock_maintenance_allowed());
  assert(RuntimeReceiptTest::edit_operation(r)["state"]=="unknown");
  assert(RuntimeReceiptTest::edit_operation(r)["load_after_save"]==false);
  assert(!RuntimeReceiptTest::procedure_active(r)&&RuntimeReceiptTest::tool_receipt(r).empty());
  // Ownership changes are also a boundary, even if the session text matches.
  RuntimeReceiptTest::pending_edit(r,origin,action);
  changed=origin;changed["owner"]=std::string(owner)=="openace"?"standalone":"openace";
  RuntimeReceiptTest::adoption_status(r,changed,Json::object(),port.now);
  RuntimeReceiptTest::update_identity(r);assert(!RuntimeReceiptTest::pending(r,false));
  assert(RuntimeReceiptTest::edit_operation(r)["load_after_save"]==false);
  // Genuine current calibration holds still refuse maintenance.
  changed["calibration_active"]=true;
  RuntimeReceiptTest::adoption_status(r,changed,Json::object(),port.now);assert(!r.stock_maintenance_allowed());
 }

 // Closing the original stock colour picker leaves an ACE draft saveable;
 // neither cancel nor choosing an unsupported swatch dispatches a request.
 const auto colour_source=adoption_status.at("sources").at(0).at("id").get<std::string>();
 RuntimeReceiptTest::ace_colour_draft(adoption_runtime,adoption_status,colour_source);
 auto*colour_modal=fake::make(fake::screen);RuntimeReceiptTest::picker(adoption_runtime,colour_modal);
 adoption_runtime.stock_picker_cancel();
 assert(RuntimeReceiptTest::identity_active(adoption_runtime));
 assert(adoption_runtime.stock_picker_modal()==nullptr);
 adoption_runtime.stock_colour_pick(20);
 assert(RuntimeReceiptTest::identity_active(adoption_runtime));
 fake::del(colour_modal);

 // Old probe pages/actions open review only; malformed and stale taps do nothing.
}
