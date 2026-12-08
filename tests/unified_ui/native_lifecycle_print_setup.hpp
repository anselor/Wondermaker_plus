// Part of native_lifecycle.cpp (included there, one translation unit).
// Print setup opened from a Local file tap or the completion Re-print.

struct PrintSetupPreview {
 fake::Node*page=nullptr,*content=nullptr,*start=nullptr,*cancel=nullptr;StockPreviewWidgets widgets;
 explicit PrintSetupPreview(const std::string&path){
  page=fake::make(fake::screen);fake::make(page);widgets.page=page;
  content=fake::make(page);content->w=670;content->h=400;widgets.content=content;
  widgets.title=fake::make(content);static_cast<fake::Node*>(widgets.title)->text=path;
  auto*panel=fake::make(content);panel->w=389;
  for(auto&source:widgets.sources)source=fake::make(panel);
  for(auto&destination:widgets.destinations)destination=fake::make(panel);
  for(unsigned i=0;i<3;++i){widgets.options[i]=fake::make(content);fake::bind(widgets.options[i],reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(i));}
  start=fake::make(content);cancel=fake::make(content);fake::make(cancel)->text="Cancel";
  fake::bind(start,reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(4));
  fake::bind(cancel,reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(3));
  fake::bind(content,reinterpret_cast<void(*)(void*)>(preview_refresh_event),30,nullptr);
 }
 bool shows(const std::string&text)const{for(const auto&node:fake::nodes)if(node->live&&node->parent==content&&node->text==text)return true;return false;}
};

// A paired printer with an unresolved openACE operation opens a Local file
// read-only: Start is disabled with a plain reason, Cancel still closes, and
// Start enables in place once the operation settles.
static void openace_local_preview_during_operation(Http&http,Port&port,const Json&preview_fixture){
 const std::string path="folder/native.gcode";
 const std::string wait="Wait for the current openACE operation to finish.";
 auto paired=preview_fixture;paired["owner"]="openace";paired["files"][0]["id"]=path;
 assert(mode_of(paired).openace());
 for(const bool delivery:{false,true}){
  wmp_openace::UiChannel channel;Runtime r(http,port,channel);assert(r.initialize());
  RuntimeReceiptTest::adoption_status(r,paired,http.ace,port.now);
  RuntimeReceiptTest::prior_operation(r,paired,delivery?"unknown":"pending",delivery);
  assert(r.prepare_stock_preview(path,false,false,true));
  PrintSetupPreview preview(path);
  assert(r.stock_preview_created(preview.widgets,"stock-white.bin")&&r.active());
  RuntimeReceiptTest::adoption_status(r,paired,http.ace,port.now);RuntimeReceiptTest::preview_tick(r);
  auto state=RuntimeReceiptTest::app_preview(r);
  assert(state.value("rows",Json::array()).size()==6);
  assert(!state.value("can_start",true)&&state.value("reason","")==wait);
  assert((preview.start->state&128)&&!(preview.cancel->state&128)&&preview.shows(wait)&&!preview.shows("Starting print..."));
  fake::send(preview.start,7);
  assert(RuntimeReceiptTest::app_operation(r).value("id","")=="previous-start");
  assert(RuntimeReceiptTest::app_operation(r).value("state","")==(delivery?"unknown":"pending"));
  if(delivery){fake::send(preview.cancel,7);assert(!r.active()&&!preview.content->live);fake::del(preview.page);continue;}
  // The prior request settles; the open preview enables Start without reopening.
  auto settled=paired;settled["receipts"]={{"previous-start",{{"state","refused"},{"owner","openace"},{"session",paired.value("session","")},{"action","start_print"},{"message","Not started"}}}};
  RuntimeReceiptTest::adoption_status(r,settled,http.ace,port.now);RuntimeReceiptTest::preview_tick(r);
  state=RuntimeReceiptTest::app_preview(r);
  assert(r.active()&&preview.content->live);
  assert(state.value("reason","")!=wait&&state.value("editable",false));
  fake::del(preview.page);
 }
 // Standalone keeps its existing reasons.
 auto standalone=paired;standalone["owner"]="standalone";
 wmp_openace::UiChannel channel;Runtime r(http,port,channel);assert(r.initialize());
 RuntimeReceiptTest::adoption_status(r,standalone,http.ace,port.now);
 RuntimeReceiptTest::prior_operation(r,standalone,"pending",false);
 assert(r.prepare_stock_preview(path,false,false,true));
 PrintSetupPreview preview(path);assert(r.stock_preview_created(preview.widgets,"stock-white.bin"));
 RuntimeReceiptTest::adoption_status(r,standalone,http.ace,port.now);RuntimeReceiptTest::preview_tick(r);
 const auto state=RuntimeReceiptTest::app_preview(r);
 assert(!state.value("can_start",true)&&state.value("reason","")!="Wait for the current openACE operation to finish.");
 fake::del(preview.page);
}

// The same preview against a backend that admits Start: Start stays disabled
// and sends nothing while the earlier operation is unresolved, then enables
// in the open preview when its receipt settles.
static void openace_preview_start_enables_when_operation_settles(const Json&preview_fixture){
 struct OpenBackend:Backend{unsigned submissions=0;std::string unavailable(const std::string&)const override{return "";}Receipt submit(const Request&)override{++submissions;return {"next-start","pending","Queued"};}} backend;
 const std::string path="folder/native.gcode";
 auto paired=preview_fixture;paired["owner"]="openace";paired["fresh"]=true;paired["files"][0]["id"]=path;
 App app(backend);app.print_options(false,false,true);app.update(paired);
 const_cast<Json&>(app.operation())={{"id","previous-start"},{"action","start_print"},{"owner","openace"},{"session",paired.value("session","")},{"state","pending"}};
 app.loading_preview(path);app.event("file:"+path);
 StockPreviewPage page(app);PrintSetupPreview preview(path);
 assert(page.attach(preview.widgets,"stock-white.bin"));
 assert(app.preview_state().value("reason","")=="Wait for the current openACE operation to finish.");
 assert((preview.start->state&128)&&!(preview.cancel->state&128));
 fake::send(preview.start,7);assert(backend.submissions==0&&page.active());
 auto settled=paired;settled["receipts"]={{"previous-start",{{"state","refused"},{"owner","openace"},{"session",paired.value("session","")},{"action","start_print"},{"message","Not started"}}}};
 app.update(settled);
 // Rows are read-only while the operation is unresolved; map them now.
 const auto rows=app.preview_state().at("rows");
 for(const auto&row:rows)if(row.at("route").is_null()){app.event("map:"+row.value("id",""));app.event("choose:route-0-0");}
 page.tick(true);
 assert(app.preview_state().value("can_start",false)&&!(preview.start->state&128)&&page.active());
 fake::send(preview.start,7);assert(backend.submissions==1&&app.operation().value("id","")=="next-start");
 // Only a Start sent from this preview shows admission progress.
 page.tick();assert(preview.shows("Starting print..."));
 page.close();fake::del(preview.page);
}

// Re-print fills the last WM+ print's mapping only while the completion
// record, the file revision and every row's route, source, head and filament
// still match. Otherwise it falls back to auto-colour. Nothing starts until
// the normal Start.
static void reprint_reuses_last_mapping(const Json&preview_fixture){
 struct OpenBackend:Backend{unsigned submissions=0;Request last;std::string unavailable(const std::string&)const override{return "";}Receipt submit(const Request&r)override{last=r;++submissions;return {"wm-2463191007-1841178378-"+std::to_string(submissions),"pending","Queued"};}} backend;
 const std::string path="WMP_DP5_MESH_T0_60.gcode";const std::string reused="Using the filament mapping from the last print of this file.";
 const Json revision=Json::array({45830,1962,37932,1796535109,836524171});
 auto paired=preview_fixture;paired["owner"]="openace";paired["fresh"]=true;paired["job"]={{"state","idle"}};
 paired["files"][0]["id"]=path;paired["files"][0]["file_revision"]=revision;
 for(auto&source:paired["sources"])if(source.value("kind","")=="ace")source["present"]=true;
 App app(backend);app.print_options(false,false,true);app.update(paired);
 auto open=[&](const Json&data,bool reprint){
  // Runtime passes the stock defaults first: Adaptive mesh on, timelapse off.
  app.update(data);app.print_options(true,false,true);app.loading_preview(path,reprint);assert(app.reprint_pending()==reprint);
  app.event("file:"+path);assert(!app.reprint_pending());
  return app.preview_state();
 };
 auto all_on=[](const Json&state,const std::string&route){
  for(const auto&row:state.at("rows"))if(row.at("route").is_null()||row.at("route").value("id","")!=route)return false;
  return true;
 };
 // First print: the person maps every row to Head 4 and starts it.
 auto state=open(paired,false);
 assert(!all_on(state,"route-0-3")); // auto-colour prefill differs
 for(const auto&row:state.at("rows")){app.event("map:"+row.value("id",""));app.event("choose:route-0-3");}
 assert(all_on(app.preview_state(),"route-0-3")&&app.preview_state().value("can_start",false));
 assert(app.preview_state().at("options")==(Json{{"leveling",true},{"timelapse",false}}));
 app.event("leveling");app.event("timelapse"); // this run: Adaptive mesh off, timelapse on
 app.event("start");assert(backend.submissions==1&&app.operation().value("id","")=="wm-2463191007-1841178378-1");
 auto done=paired;done["job"]={{"state","complete"},{"id",path},{"name",path}};
 done["receipts"]={{"wm-2463191007-1841178378-1",{{"state","complete"},{"owner","openace"},{"session",paired.value("session","")},{"action","start_print"},{"message","Started"}}}};
 // The completion record as wmp_screen publishes it, through the projection.
 const Json published={{"filename",path},{"file_revision",revision},{"print_duration",1796.5},{"filament_used",836.5},{"submission_id","wm-2463191007-1841178378-1"}};
 const auto projected=wmp_ui::native::project(Json{{"wm_material",{{"completed_print",published}}},{"print_stats",{{"state","complete"},{"filename",path}}}},Json{{"session_id",1}},true,"unused");
 assert(projected.at("completed_print")==published);
 done["completed_print"]=projected.at("completed_print");
 // Re-print: the same mapping is filled; Start is the normal one.
 state=open(done,true);
 assert(all_on(state,"route-0-3")&&state.value("notice","")==reused&&state.value("can_start",false));
 assert(state.at("options")==(Json{{"leveling",false},{"timelapse",true}})); // that run's options
 assert(backend.submissions==1);
 // A plain Local open of the same file still uses auto-colour.
 state=open(done,false);assert(!all_on(state,"route-0-3")&&state.value("notice","")!=reused);
 assert(state.at("options")==(Json{{"leveling",true},{"timelapse",false}}));
 auto fallback=[&](Json data){
  const auto result=open(data,true);
  assert(!all_on(result,"route-0-3")&&result.value("notice","")!=reused&&backend.submissions==1);
  assert(result.at("options")==(Json{{"leveling",true},{"timelapse",false}})); // the defaults
 };
 auto changed=done;changed["files"][0]["file_revision"]=Json::array({1,2,3,4,6});fallback(changed); // file replaced
 changed=done;changed["completed_print"]["file_revision"]=Json::array({1,2,3,4,6});fallback(changed);
 changed=done;changed["completed_print"]["submission_id"]="elsewhere";fallback(changed); // started elsewhere
 changed=done;changed.erase("completed_print");fallback(changed);
 changed=done;changed["completed_print"].erase("submission_id");fallback(changed); // the live shape before the backend fix
 changed=done;for(auto&source:changed["sources"])if(source.value("id","")=="ace-1:3")source["present"]=false;fallback(changed); // Head 4 emptied
 changed=done;for(auto&source:changed["sources"])if(source.value("id","")=="ace-1:3")source["identity"]["color"]="#ffffff";fallback(changed); // other filament
 changed=done;for(auto&source:changed["sources"])if(source.value("id","")=="ace-1:3")source["head"]="h2";fallback(changed); // other head
 changed=done;changed["heads"][3]["loaded"]={{"state","loaded"},{"source","ace-1:3"}};fallback(changed);
 // The body now selects another tool: the stored mapping no longer covers it.
 changed=done;changed["files"][0]["sliced"].push_back({{"id","6"},{"material","PLA"},{"color","#60b87f"},{"brand","Generic"}});
 for(auto&route:changed["routes"])route["sliced_rows"].push_back("6");
 fallback(changed);
 // Still valid after the fallbacks; Start submits once with that mapping.
 state=open(done,true);assert(all_on(state,"route-0-3")&&state.value("notice","")==reused);
 app.event("start");assert(backend.submissions==2&&app.operation().value("id","")=="wm-2463191007-1841178378-2");
 assert(backend.last.arguments.at("options")==(Json{{"leveling",false},{"timelapse",true}}));
}

// Runtime passes the Re-print origin to App only for the armed path, once.
static void reprint_origin_reaches_app(Http&http,Port&port){
 wmp_openace::UiChannel channel;Runtime r(http,port,channel);assert(r.initialize());
 r.arm_reprint_mapping("folder/a.gcode");assert(r.prepare_stock_preview("folder/a.gcode",false,false,true));
 assert(RuntimeReceiptTest::app_reprint(r));
 assert(r.prepare_stock_preview("folder/a.gcode",false,false,true));assert(!RuntimeReceiptTest::app_reprint(r));
 r.arm_reprint_mapping("folder/b.gcode");assert(r.prepare_stock_preview("folder/a.gcode",false,false,true));
 assert(!RuntimeReceiptTest::app_reprint(r));
 assert(r.prepare_stock_preview("folder/b.gcode",false,false,true));assert(!RuntimeReceiptTest::app_reprint(r));
}

// Live dev-preview-5: a screen start went unconfirmed and its job was then
// cancelled. Another file's preview showed "start_print · unknown · ..." in
// the notice row. Operation notices are plain words and only for their file.
static void unconfirmed_start_notice_stays_with_its_file(const Json&preview_fixture){
 struct OpenBackend:Backend{unsigned submissions=0;std::string unavailable(const std::string&)const override{return "";}Receipt submit(const Request&)override{++submissions;return {"wm-1033099410-1","pending","Submitting print."};}} backend;
 const std::string started="WMP_DP5_MESH_T0_60.gcode",other="other.gcode";
 const std::string unconfirmed="The print start was not confirmed. Check the print screen before starting again.";
 auto paired=preview_fixture;paired["owner"]="openace";paired["fresh"]=true;paired["job"]={{"state","idle"}};
 paired["files"][0]["id"]=started;auto second=paired["files"][0];second["id"]=other;paired["files"].push_back(second);
 App app(backend);app.print_options(true,false,true);
 auto open=[&](const Json&data,const std::string&path){
  app.update(data);app.loading_preview(path);app.event("file:"+path);
  const auto rows=app.preview_state().at("rows");
  for(const auto&row:rows){app.event("map:"+row.value("id",""));app.event("choose:route-0-3");}
  return app.preview_state();
 };
 auto plain=[](const Json&state){const auto notice=state.value("notice","");return notice.find(" · ")==std::string::npos&&notice.find("start_print")==std::string::npos;};
 auto state=open(paired,started);assert(state.value("can_start",false));
 app.event("start");assert(backend.submissions==1&&plain(app.preview_state()));
 auto receipt=[&](const char*result,const std::string&message){
  auto data=paired; // print_stats standby projects as job idle
  data["receipts"]={{"wm-1033099410-1",{{"state",result},{"owner","openace"},{"session",paired.value("session","")},{"action","start_print"},{"message",message}}}};
  return data;
 };
 const auto cancelled=receipt("unknown",unconfirmed);
 // Another file: no notice row and PRINT enabled.
 state=open(cancelled,other);
 assert(state.value("notice","").empty()&&state.value("reason","").empty()&&state.value("can_start",false));
 {StockPreviewPage page(app);PrintSetupPreview preview(other);assert(page.attach(preview.widgets,"stock-white.bin"));
  assert(!preview.shows(unconfirmed)&&!(preview.start->state&128));
  for(const auto&node:fake::nodes)if(node->live&&node->parent==preview.content)assert(node->text.find(" · ")==std::string::npos);
  page.close();fake::del(preview.page);}
 // The same file, still unconfirmed: the plain sentence, never action · state.
 state=open(cancelled,started);assert(state.value("notice","")==unconfirmed&&plain(state));
 // Once the backend reports the job's outcome the start is resolved.
 state=open(receipt("complete","Print started and was cancelled."),started);
 assert(state.value("notice","").empty()&&state.value("can_start",false));
 // A refused start shows its own message, plainly.
 state=open(receipt("refused","Print was refused before preparation; nothing started."),started);
 assert(state.value("notice","").empty()); // a resolved operation is not re-read
}

// Live dev-preview-5 151a091a: the completion record of WMP_DP5_TOWER_T0,
// once it carries the submission id, fills the mapping and options on RE-PRINT.
static void reprint_reuses_the_live_completion_record(const Json&preview_fixture){
 struct OpenBackend:Backend{unsigned submissions=0;std::string unavailable(const std::string&)const override{return "";}Receipt submit(const Request&)override{++submissions;return {"wm-1033099410-3565064278-2","pending","Submitting print."};}} backend;
 const std::string path="WMP_DP5_TOWER_T0.gcode";
 const Json revision=Json::array({45830,1515,706555,1796551013,298690008});
 auto paired=preview_fixture;paired["owner"]="openace";paired["fresh"]=true;paired["job"]={{"state","idle"}};
 paired["files"][0]["id"]=path;paired["files"][0]["file_revision"]=revision;
 for(auto&source:paired["sources"])if(source.value("kind","")=="ace")source["present"]=true;
 App app(backend);
 auto open=[&](const Json&data,bool reprint){
  app.update(data);app.print_options(true,false,true);app.loading_preview(path,reprint);app.event("file:"+path);return app.preview_state();
 };
 auto state=open(paired,false);
 const auto rows=state.at("rows");
 for(const auto&row:rows){app.event("map:"+row.value("id",""));app.event("choose:route-0-0");} // T0 -> Head 1
 app.event("start");assert(backend.submissions==1);
 auto done=paired;done["job"]={{"state","complete"},{"id",path},{"name",path}};
 done["receipts"]={{"wm-1033099410-3565064278-2",{{"state","complete"},{"owner","openace"},{"session",paired.value("session","")},{"action","start_print"},{"message","Print started and finished."}}}};
 const Json published={{"filename",path},{"file_revision",revision},{"print_duration",612.3},{"filament_used",1695.8},{"submission_id","wm-1033099410-3565064278-2"}};
 done["completed_print"]=wmp_ui::native::project(Json{{"wm_material",{{"completed_print",published}}},{"print_stats",{{"state","complete"},{"filename",path}}}},Json{{"session_id",1}},true,"unused").at("completed_print");
 state=open(done,true);
 assert(state.value("notice","")=="Using the filament mapping from the last print of this file.");
 for(const auto&row:state.at("rows"))assert(row.at("route").value("id","")=="route-0-0");
 assert(state.at("options").value("leveling",false)&&backend.submissions==1);
 // Without the id (the live record before this fix), auto-colour.
 done["completed_print"].erase("submission_id");
 state=open(done,true);assert(state.value("notice","").empty());
}

static void print_setup_tests(Http&http,Port&port,const Json&preview_fixture){
 openace_local_preview_during_operation(http,port,preview_fixture);
 openace_preview_start_enables_when_operation_settles(preview_fixture);
 reprint_reuses_last_mapping(preview_fixture);
 reprint_origin_reaches_app(http,port);
 unconfirmed_start_notice_stays_with_its_file(preview_fixture);
 reprint_reuses_the_live_completion_record(preview_fixture);
}
