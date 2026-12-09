// Part of native_lifecycle.cpp (included there, one translation unit).
// Setup completion, recovery resolution, cancel and progress panels.

static void recovery_tests(char**argv,Json&data,Http&http,Port&port){
 {
  wmp_openace::UiChannel ch;Runtime setup(http,port,ch);std::vector<std::string>commands;
  setup.set_calibration_sender([&](const std::string&s){commands.push_back(s);return true;});
  auto state=data;state["owner"]="standalone";state["fresh"]=true;state["job"]={{"state","printing"}};
  state["calibration_session"]="identify-session";state["identification"]={{"protocol",2},{"state","complete"},{"restart_required",true}};
  RuntimeReceiptTest::adoption_status(setup,state,Json::object(),port.now);
  setup.submit_identification();assert(commands.empty());
  state["job"]["state"]="idle";state["managed_operation_hold"]=true;
  RuntimeReceiptTest::adoption_status(setup,state,Json::object(),port.now);
  setup.submit_identification();assert(commands.empty());
  state["managed_operation_hold"]=false;RuntimeReceiptTest::adoption_status(setup,state,Json::object(),port.now);
  setup.submit_identification();assert(commands==std::vector<std::string>{"FIRMWARE_RESTART"});
  setup.submit_identification();assert(commands.size()==1);
 }
 // Identification sends request identity through the runtime sender and settles only its receipt.
 {
  wmp_openace::UiChannel ch;Runtime setup(http,port,ch);std::vector<std::string>commands;
  setup.set_calibration_sender([&](const std::string&s){commands.push_back(s);return true;});
  auto state=data;state["owner"]="standalone";state["fresh"]=true;state["job"]={{"state","idle"}};
  state["calibration_session"]="identify-runtime";state["identification"]={{"protocol",2},{"state","idle"}};
  RuntimeReceiptTest::adoption_status(setup,state,Json::object(),port.now);
  setup.submit_identification();assert(commands.size()==1);
  assert(commands[0].find("_WMP_IDENTIFY_HEADS SESSION=identify-runtime REQUEST=")==0);
  auto request=commands[0].substr(commands[0].find("REQUEST=")+8);assert(request.size()==32);
  setup.submit_identification();assert(commands.size()==1&&setup.identification_blocks_navigation());
  state["identification"]["request_result"]={{"session","identify-runtime"},{"request",request},{"state","refused"},{"error","Resolve probe editor"}};
  RuntimeReceiptTest::adoption_status(setup,state,Json::object(),port.now);
  assert(!setup.identification_blocks_navigation());assert(commands.size()==1);
  setup.submit_identification();assert(commands.size()==2&&commands[1]!=commands[0]);
  assert(setup.identification_blocks_navigation());
  // A completed status without this attempt's receipt cannot dispatch RESTART.
  state["identification"]["state"]="complete";state["identification"]["restart_required"]=true;
  RuntimeReceiptTest::adoption_status(setup,state,Json::object(),port.now);
  setup.submit_identification();assert(commands.size()==2);
  state["identification"]["request_result"]["request"]=commands[1].substr(commands[1].find("REQUEST=")+8);
  state["identification"]["request_result"]["state"]="complete";
  RuntimeReceiptTest::adoption_status(setup,state,Json::object(),port.now);
  setup.submit_identification();assert(commands.size()==3&&commands.back()=="FIRMWARE_RESTART");
 }
 // First-run navigation waits for a newly issued, matching backend checkpoint.
 {
  wmp_openace::UiChannel ch;Runtime setup(http,port,ch);std::vector<std::string>commands,pages;
  setup.set_calibration_sender([&](const std::string&s){commands.push_back(s);return true;});
  setup.set_stock_navigation([&](const char*s){pages.push_back(s);});
  auto idle=data;idle["owner"]="standalone";idle["fresh"]=true;idle["job"]={{"state","idle"}};
  idle["calibration_session"]="guide-session";idle["calibration_checkpoint"]="old";
  assert(!setup.calibration_navigation("main_page"));
  assert(setup.calibration_navigation("guide_calibrating_page"));setup.gui_step();assert(commands.empty()&&pages.empty());
  RuntimeReceiptTest::adoption_status(setup,idle,Json::object(),port.now);setup.gui_step();assert(commands.empty()&&pages.empty());
  RuntimeReceiptTest::close_maintenance_notice(setup);
  // Retired guide progress is never constructed. Explicit Skip continues via
  // the existing checked handoff to managed filament setup instead.
  assert(setup.calibration_navigation("guide_filament_page"));setup.gui_step();assert(commands.size()==1&&pages.empty());
  setup.gui_step();assert(commands.size()==1&&pages.empty());
  idle["calibration_checkpoint"]=commands.back().substr(commands.back().find("TOKEN=")+6);
  RuntimeReceiptTest::adoption_status(setup,idle,Json::object(),port.now);setup.gui_step();assert(pages.empty());
  setup.gui_step();assert(pages==std::vector<std::string>{"filament_page"});
  setup.calibration_navigation("guide_calibration_finish_page");setup.gui_step();assert(commands.size()==2&&pages.size()==1);
  idle["calibration_failed"]="PID failed";RuntimeReceiptTest::adoption_status(setup,idle,Json::object(),port.now);setup.gui_step();
  idle["calibration_checkpoint"]=commands.back().substr(commands.back().find("TOKEN=")+6);
  idle["calibration_failed"]="";idle["calibration_session"]="restarted";
  RuntimeReceiptTest::adoption_status(setup,idle,Json::object(),port.now);setup.gui_step();assert(pages.size()==1);
  setup.calibration_navigation("guide_filament_page");setup.gui_step();assert(commands.size()==2&&pages.size()==1);
 }
 // Runtime observes raw helper status and queues native selection off the GUI.
 {
  struct ReviewHttp: wmp_openace::HttpPort {
   std::atomic<unsigned>posts{0};
   std::string get(const std::string&)override{assert(false);return {};}
   std::string post(const std::string&path,const std::string&)override{
    assert(path=="/printer/wmp/recovery/review");++posts;return "{\"error\":\"Review refused\"}";
   }
  } review,stop;
  Http status;status.ace_present=false;Port clock;wmp_openace::UiChannel c;
  Runtime r(status,clock,c);r.enable_recovery(review,stop,stop);
  auto select=[&]{return r.select_recovery(1,"part.gcode","plr_dataB.ini",std::string(16,'a'),std::string(16,'b'));};
  assert(!select());
  status.extra_status["wm_material"]={{"session_id","native-session"},{"afc_metadata",{{"owner","standalone"}}},
   {"recovery_review_protocol",1},{"recovery_continue_protocol",1},{"recovery_stop_protocol",1},{"recovery_retirement_protocol",1}};
  r.worker_step(clock.now);assert(select());
  // Native callback touches no GUI objects; presentation belongs to gui_step.
  assert(!r.active());r.gui_step();assert(r.active());
  auto*root=fake::top->children.back();
  assert(select());r.gui_step();root=fake::top->children.back();assert(r.active());
  fake::Node*close=nullptr;for(auto*b:root->children)for(auto*l:b->children)if(l->text=="CLOSE"||l->text=="BACK")close=b;
  assert(close);fake::send(close,7);assert(!r.active());r.gui_step();assert(!r.active());
  assert(select());r.gui_step();assert(r.active()); // explicit new read-only review
  test_wait([&]{return review.posts.load()!=0;});
  assert(review.posts>=1&&review.posts<=3&&stop.posts==0);
  fake::Node*back=nullptr;bool reason=false;
  test_wait([&]{return back!=nullptr;},[&]{
   r.gui_step();root=fake::top->children.back();
   for(auto*b:root->children)if(!(b->flags&1))for(auto*l:b->children){
    if(l->text=="BACK")back=b;
    assert(l->text!="DISCARD"&&l->text!="REVIEW");
   }
   for(const auto&n:fake::nodes)if(n->live&&n->text=="Recovery could not start.\nReview refused")reason=true;
   std::this_thread::yield();
  });
  assert(back&&reason&&stop.posts==0&&root->children.front()->text=="Saved print"&&root->children.front()->font_address==MyriadPro_Bold_24);
  root=fake::top->children.back();fake::del(root);assert(!r.active());
  clock.now+=1000;status.on_get=[](const std::string&){throw std::runtime_error("Disconnected");};
  r.worker_step(clock.now);assert(!r.select_recovery(1,"other.gcode","plr_dataB.ini",std::string(16,'a'),std::string(16,'b')));
 }
 // A refused Continue keeps its native offer; only a fresh matching-worker
 // completed continuation dismisses it, without deleting the result panel.
 {
  Http status;Port clock;wmp_openace::UiChannel c;Runtime r(status,clock,c);
  auto*offer=fake::make(fake::top);auto*inner=fake::make(offer);auto*button=fake::make(inner);
  auto*other=fake::make(fake::top);unsigned dismissed=0;
  r.native_continue_started([&]{++dismissed;assert(wmp_openace::hide_stock_popup(button,fake::top));});
  Json result={{"id","new-selection"},{"fresh",true},{"state","refused"}};
  r.finish_native_continue(result,"new-selection");assert(dismissed==0&&!(offer->flags&1));
  result["state"]="pending";result["receipt"]={{"state","running"}};
  r.finish_native_continue(result,"new-selection");assert(dismissed==0);
  result["receipt"]={{"state","complete"},{"continuation",{{"state","scheduled"}}}};
  r.finish_native_continue(result,"new-selection");assert(dismissed==0);
  result["receipt"]["continuation"]["state"]="started";result["fresh"]=false;
  r.finish_native_continue(result,"new-selection");assert(dismissed==0);
  result["fresh"]=true;r.finish_native_continue(result,"unrelated-selection");assert(dismissed==0);
  r.finish_native_continue(result,"new-selection");
  assert(dismissed==1&&(offer->flags&1)&&!(other->flags&1)&&!(fake::top->flags&1));
  r.finish_native_continue(result,"new-selection");assert(dismissed==1);
  assert(!wmp_openace::hide_stock_popup(other,nullptr));
  assert(!wmp_openace::hide_stock_popup(fake::top,fake::top));
  assert(!(other->flags&1)&&!(fake::top->flags&1));
  fake::del(offer);assert(!wmp_openace::hide_stock_popup(button,fake::top));fake::del(other);
 }
 // A restored hold must survive startup before the overlay has dimensions,
 // and the stock transition from its initializing screen to the main screen.
 {
  struct ReadOnlyResolutionHttp:Http {
   std::atomic<unsigned>reads{0},commands{0};
   std::string post(const std::string&path,const std::string&body)override{
    if(path=="/printer/gcode/script"){++commands;assert(false);}
    assert(path=="/printer/wmp/recovery/resolve_review");++reads;
    auto ticket=Json::parse(body);ticket["version"]=1;ticket["journal_sha256"]=std::string(64,'a');ticket["execution_hash"]=std::string(16,'c');
    return Json{{"result",{{"request",ticket}}}}.dump();
   }
  } wire;wire.ace_present=false;Port clock;wmp_openace::UiChannel c;
  Runtime r(wire,clock,c);r.enable_recovery(wire,wire,wire);
  auto&posts=wire.commands;
  wire.extra_status["wm_material"]={{"session_id","startup"},{"afc_metadata",{{"owner","standalone"}}},
   {"recovery_resolution_protocol",1},{"recovery_attempt",{{"state","unknown"},
    {"request",{{"id","interrupted"},{"session","previous"}}},
    {"continuation",{{"state","interrupted"}}},{"stages",Json::array()}}}};
  fake::top->pending_layout=true;r.worker_step(clock.now);r.gui_step();
  assert(!r.active()&&posts==0);
  fake::top->pending_layout=false;r.gui_step();assert(r.active()&&posts==0);
  auto*old_screen=fake::screen;fake::screen=fake::make(nullptr);
  r.gui_step();r.gui_step();assert(r.active()&&posts==0);
  fake::clean(fake::top); // stock warning construction clears this shared layer
  r.gui_step();assert(r.active()&&posts==0);
  auto*root=fake::top->children.back();
  fake::Node*close=nullptr;
  for(auto*b:root->children)for(auto*l:b->children)if(l->text=="CLOSE")close=b;
  assert(close);fake::send(close,7);
  r.gui_step();assert(!r.active()&&posts==0); // deliberate Close stays closed
  fake::screen=old_screen;
 }
 // A restored hold is shown once without submitting any command, and remains
 // truthful through disconnection and a terminal resolution result.
 {
  struct ReadOnlyResolutionHttp:Http {
   std::atomic<unsigned>reads{0},commands{0};
   std::string post(const std::string&path,const std::string&body)override{
    if(path=="/printer/gcode/script"){++commands;assert(false);}
    assert(path=="/printer/wmp/recovery/resolve_review");++reads;
    auto ticket=Json::parse(body);ticket["version"]=1;ticket["journal_sha256"]=std::string(64,'a');ticket["execution_hash"]=std::string(16,'c');
    return Json{{"result",{{"request",ticket}}}}.dump();
   }
  } wire;wire.ace_present=false;Port clock;wmp_openace::UiChannel c;
  Runtime r(wire,clock,c);r.enable_recovery(wire,wire,wire);
  auto&posts=wire.commands;
  Json attempt={{"request",{{"id","restored"},{"session","old"},{"file","part.gcode"},{"execution_hash",std::string(16,'c')}}},
   {"state","stopped"},{"stages",Json::array()},{"error","Interrupted"}};
  wire.extra_status["wm_material"]={{"session_id","new"},{"afc_metadata",{{"owner","standalone"}}},
   {"recovery_resolution_protocol",1},{"recovery_attempt",attempt}};
  r.worker_step(clock.now);r.gui_step();assert(r.active()&&posts==0);
  assert(r.stock_maintenance_allowed());
  auto*root=fake::top->children.back();const auto count=fake::nodes.size();
  auto caption=[&](const std::string&text){for(auto*b:root->children)for(auto*l:b->children)if(l->text==text)return b;return static_cast<fake::Node*>(nullptr);};
  auto wait_choice=[&]{test_wait([&]{return caption("DISCARD")&&!(caption("DISCARD")->flags&1);},[&]{r.gui_step();std::this_thread::yield();});};
  wait_choice();assert(caption("DISCARD")&&!(caption("DISCARD")->flags&1)&&wire.reads>=1);r.gui_step();assert(fake::nodes.size()==count);
  clock.now+=1000;wire.on_get=[](const std::string&){throw std::runtime_error("offline");};r.worker_step(clock.now);r.gui_step();
  assert(r.active()&&posts==0&&fake::nodes.size()==count);
  for(const auto*name:{"STOP","DISCARD","USE SAVED"})if(auto*action=caption(name))assert((action->flags&1)||(action->state&128));
  wire.on_get={};
  for(const auto&transition:std::vector<std::pair<std::string,std::string>>{{"scheduled","pending"},{"started","printing"},{"paused","paused"},{"started","printing"},{"unknown","unknown"}}){
   auto&current=wire.extra_status["wm_material"]["recovery_attempt"];
   current["state"]="complete";current["continuation"]={{"state",transition.first}};
   clock.now+=1000;r.worker_step(clock.now);r.gui_step();
   bool shown=false;for(const auto&n:fake::nodes)if(n->live&&n->text.find(transition.second=="unknown"?"Recovery stopped.":transition.second=="paused"?"Print paused.":transition.second=="printing"?"Print resumed.":"Power Loss Recovery in progress...")!=std::string::npos)shown=true;
   assert(shown&&fake::nodes.size()==count&&posts==0);
  }
  clock.now+=1000;wire.extra_status["wm_material"]["recovery_attempt"]["state"]="abandoned";
  r.worker_step(clock.now);r.gui_step();assert(r.active()&&posts==0&&!caption("DISCARD"));
  bool abandoned=false;for(const auto&n:fake::nodes)if(n->live&&n->text.find("Saved print discarded.")!=std::string::npos)abandoned=true;assert(abandoned);
  // A delayed pre-resolution snapshot must not restore DISCARD or replace the
  // terminal result for the same restored attempt and backend session.
  clock.now+=1000;wire.extra_status["wm_material"]["recovery_attempt"]=attempt;
  r.worker_step(clock.now);r.gui_step();
  assert(!caption("DISCARD")&&posts==0&&fake::nodes.size()==count);
  abandoned=false;for(const auto&n:fake::nodes)if(n->live&&n->text.find("Saved print discarded.")!=std::string::npos)abandoned=true;assert(abandoned);
  // A new backend session is a new review context, not frozen old authority.
  clock.now+=1000;wire.extra_status["wm_material"]["session_id"]="newer";
  r.worker_step(clock.now);r.gui_step(); // new session is rediscovered within this poll
  assert(posts==0);
  clock.now+=1000;r.worker_step(clock.now);r.gui_step();root=fake::top->children.back();
  wait_choice();assert(caption("DISCARD")&&!(caption("DISCARD")->flags&1)&&posts==0);
  fake::send(caption("CLOSE"),7);r.gui_step();assert(!r.active()&&posts==0);
  assert(r.stock_maintenance_allowed());
  // Resolving a closed receipt releases maintenance without reopening the
  // result, replaying recovery or requiring a process restart.
  wire.extra_status["wm_material"]["recovery_attempt"]["state"]="abandoned";
  clock.now+=1000;r.worker_step(clock.now);r.gui_step();
  assert(!r.active()&&r.stock_maintenance_allowed()&&posts==0);
 }
 // Resolution is an explicit two-step interaction; updates do not confirm.
 {
  Http wire;wire.ace_present=false;Port clock;wmp_openace::UiChannel c;
  Runtime r(wire,clock,c);r.enable_recovery(wire,wire,wire);
  std::atomic<unsigned>posts{0};wire.on_post=[&]{++posts;};
  assert(!r.request_recovery_review(2));
  wire.extra_status["wm_material"]={{"session_id","legacy-session"},{"afc_metadata",{{"owner","standalone"}}},
   {"recovery_retirement_protocol",1}};
  r.worker_step(clock.now);assert(!r.request_recovery_review(99));assert(r.request_recovery_review(2));
  assert(!r.active()&&posts==0);r.gui_step();assert(r.active()&&posts<=1);
  auto*root=fake::top->children.back();const auto count=fake::nodes.size();
  auto caption=[&](const std::string&text){for(auto*b:root->children)if(!(b->flags&1))for(auto*l:b->children)if(l->text==text)return b;return static_cast<fake::Node*>(nullptr);};
  assert(!caption("REVIEW"));
  r.gui_step();assert(fake::nodes.size()==count&&posts<=1);
  clock.now+=1000;wire.on_get=[](const std::string&){throw std::runtime_error("offline");};r.worker_step(clock.now);r.gui_step();
  assert(!caption("REVIEW")&&posts<=1&&!r.request_recovery_review(2));
  fake::send(caption("BACK"),7);assert(!r.active());r.gui_step();assert(!r.active());
 }
 // Resolution is an explicit two-step interaction; updates do not confirm.
 for(bool native_cancel:{false,true}){
  struct DiscardHttp:wmp_openace::HttpPort {
   std::atomic<unsigned>reviews{0},commands{0},reads{0};std::atomic<bool>release{false};Json request;
   std::string get(const std::string&)override{assert(false);return {};}
   std::string post(const std::string&path,const std::string&body)override{
    auto args=Json::parse(body);
    if(path=="/printer/wmp/recovery/retire_review"){
     ++reviews;request=args;request["version"]=1;
     request["evidence"]={{"manifest",Json::object()},{"receipt",Json::object()},{"fingerprint",std::string(64,'a')}};
     return Json{{"result",{{"request",request}}}}.dump();
    }
    if(path=="/printer/gcode/script"){++commands;while(!release.load())std::this_thread::yield();assert(args.at("script")==recovery_retirement_script(request,request));return "{\"result\":\"ok\"}";}
    assert(path=="/printer/wmp/recovery/retire_result");++reads;
    return Json{{"result",{{"session",args.at("session")},{"result",{{"id",args.at("id")},{"session",request.at("session")},
     {"state","complete"},{"archive",std::string(64,'b')},{"fingerprint",std::string(64,'a')}}}}}}.dump();
   }
  } control;
  Http status;status.ace_present=false;Port clock;wmp_openace::UiChannel c;Runtime r(status,clock,c);
  r.enable_recovery(control,control,control);
  status.extra_status["wm_material"]={{"session_id","invalid-session"},{"afc_metadata",{{"owner","standalone"}}},
    {"recovery_retirement_protocol",1},{"recovery_restore_error","Saved recovery requires review: invalid journal"}};
  unsigned dismissed=0;
  if(native_cancel){status.extra_status["wm_material"]["recovery_restore_error"]="";
   assert(r.request_native_discard([&]{++dismissed;}));assert(r.native_discard_active());}
  r.worker_step(clock.now);r.gui_step();assert(r.active()&&control.commands==0&&control.reviews<=1);
  auto*root=fake::top->children.back();auto count=fake::nodes.size();
  // Full page: actions on the root. Compact dialog: on the card inside the blocker.
  auto caption=[&](const std::string&text){
   for(auto*parent:{root,root->children.empty()?root:root->children.front()})
    for(auto*b:parent->children)if(!(b->flags&1))for(auto*l:b->children)if(l->text==text)return b;
   return static_cast<fake::Node*>(nullptr);};
  assert(!caption("REVIEW"));
  if(!native_cancel){
   assert(caption("BACK")&&!caption("DISCARD")&&control.reviews==0&&control.commands==0);
   fake::send(caption("BACK"),7);assert(!r.active());continue;
  }
  assert(test_wait([&]{return caption(native_cancel?"CANCEL":"CLOSE")&&caption("DISCARD");},[&]{r.gui_step();std::this_thread::yield();}));
  assert(caption(native_cancel?"CANCEL":"CLOSE")&&caption("DISCARD")&&control.commands==0&&control.reviews==1);
  if(native_cancel){
   fake::send(caption("CANCEL"),7);r.gui_step();
   assert(!r.active()&&!r.native_discard_active()&&dismissed==0&&control.commands==0);
   assert(r.request_native_discard([&]{++dismissed;}));r.gui_step();root=fake::top->children.back();count=fake::nodes.size();
   assert(!caption("REVIEW"));
   test_wait([&]{return caption("CANCEL")!=nullptr;},[&]{r.gui_step();std::this_thread::yield();});
   assert(caption("CANCEL")&&control.reviews==2);
  }
  auto*action=caption("DISCARD");fake::send(action,7);fake::send(action,7);
  if(native_cancel){
   r.gui_step();assert(caption("CLOSE"));fake::send(caption("CLOSE"),7);
   assert(!r.active()&&!r.native_discard_active()&&dismissed==0);
   control.release=true;
   test_wait([&]{return control.reads.load()!=0;},[&]{r.gui_step();std::this_thread::yield();});
   r.gui_step();assert(!r.active()&&dismissed==0&&control.commands==1&&control.reads==1);
   continue; // Closing did not acknowledge, repeat, or cancel the dispatched request.
  }
  control.release=true;
  bool done=false;
  test_wait([&]{return done;},[&]{r.gui_step();for(const auto&n:fake::nodes)if(n->live&&n->text.find("Saved print discarded.")!=std::string::npos)done=true;std::this_thread::yield();});
  assert(dismissed==(native_cancel?1u:0u)&&!r.native_discard_active());
  assert(done&&control.commands==1&&control.reads==1&&fake::nodes.size()==count);
  status.extra_status["wm_material"]["recovery_restore_error"]="";clock.now+=1000;r.worker_step(clock.now);r.gui_step();
  assert(fake::nodes.size()==count&&control.commands==1);fake::send(caption("CLOSE"),7);r.gui_step();assert(!r.active());
 }
 // Automatic reads expose action-bound choices; only the selected button mutates.
 for(const auto&selected:std::vector<std::pair<std::string,std::string>>{{"DISCARD","discard-ticket"},{"USE SAVED","saved-ticket"}}){
  StockRecoveryProgress panel;unsigned reviews=0,confirms=0;
  panel.review_resolution=[&](const std::string&){++reviews;return true;};
  panel.confirm_resolution=[&](const std::string&id){assert(id==selected.second);++confirms;return true;};
  auto*parent=fake::make(fake::screen);
  Json result={{"id","held"},{"fresh",true},{"state","stopped"},{"resolution_available",true},
   {"receipt",{{"state","stopped"},{"stages",Json::array()}}}};
  assert(panel.open(parent,result));auto*root=parent->children.back();
  auto caption=[&](const std::string&text){for(auto*b:root->children)if(!(b->flags&1))for(auto*l:b->children)if(l->text==text)return b;return static_cast<fake::Node*>(nullptr);};
  assert(!caption("REVIEW")&&!caption("DISCARD")&&!caption("USE SAVED")&&reviews==0&&confirms==0);
  result["resolution"]["choices"]={{"abandon",{{"id","discard-ticket"},{"state","reviewed"},{"fresh",true}}},
   {"reconcile",{{"id","saved-ticket"},{"state","reviewed"},{"fresh",true}}}};
  panel.update(result);assert(caption("DISCARD")&&caption("USE SAVED")&&confirms==0&&reviews==0);
  auto*action=caption(selected.first);
  result["fresh"]=false;panel.update(result);fake::send(action,7);assert(confirms==0);
  result["fresh"]=true;panel.update(result);fake::send(action,7);fake::send(action,7);assert(confirms==1&&reviews==0);
  fake::send(caption("CLOSE"),7);assert(!panel.active()&&confirms==1);fake::del(parent);
 }
 // The stock Cancel route submits independently and reopens the same receipt.
 {
  StockRecoveryProgress panel;
  auto*parent=fake::make(fake::screen);
  unsigned continued=0;
  panel.continue_saved=[&](const std::string&file){assert(file=="part.gcode");++continued;return true;};
  Json offer={{"id","saved-print"},{"saved_print_offer",true},{"retirement_mode",true},
              {"fresh",true},{"can_continue",true},{"file","part.gcode"},{"message","part.gcode"}};
  assert(panel.open(parent,offer));
  // The compact dialog: a FormPage card on a transparent blocker.
  auto*card=parent->children.back()->children.front();
  fake::Node* go=nullptr;
  for(auto*button:card->children)for(auto*label:button->children)
   if(label->text=="CONTINUE")go=button;
  assert(go&&!(go->flags&1));
  fake::send(go,7);
  assert(continued==1&&!panel.active());
 }
 {
  fake::DeferredSizes deferred_layout;
  StockRecoveryProgress panel;unsigned reviews=0,confirms=0,refreshes=0,results=0;
  panel.review_retirement=[&]{++reviews;return true;};
  panel.confirm_retirement=[&](const std::string&id){assert(id=="discard-1");++confirms;return true;};
  panel.refresh_retirement=[&]{++refreshes;return true;};
  panel.show_retirement_result=[&]{++results;};
  auto*parent=fake::make(fake::screen);
  Json result={{"id","invalid-record"},{"fresh",true},{"state","review"},{"retirement_mode",true},
               {"retirement",{{"available",true}}}};
  assert(panel.open(parent,result));auto*root=parent->children.back();const auto count=fake::nodes.size();
  // A transparent blocker holding the FormPage card: title, rule, body and
  // the bottom ActionBar (STOP, CLOSE, REVIEW right to left, 160x56).
  auto*card=root->children.front();auto*title=card->children.front();assert(title->text=="Discard saved print");
  auto caption=[&](const std::string&text){for(auto*b:card->children)if(!(b->flags&1))for(auto*l:b->children)if(l->text==text)return b;return static_cast<fake::Node*>(nullptr);};
  assert(root->w==800&&root->h==480&&(root->flags&2)&&root->children.size()==1);
  assert(card->w==704&&card->h==260&&card->x==48&&card->y==110&&card->background_opacity==255);
  assert(title->x==16&&title->y==8&&title->w==704-32&&title->h==36);
  assert(caption("CLOSE")->w==160&&caption("CLOSE")->h==56&&caption("CLOSE")->x==704-360&&caption("CLOSE")->y==260-72);
  auto*large_caption=caption("CLOSE")->children.front();
  assert(large_caption->font_address==MyriadPro_Bold_24&&large_caption->h==40&&large_caption->w==148&&large_caption->x==6&&large_caption->y==8);
  assert(title->font_address==MyriadPro_Bold_24&&root->background_opacity==0);
  assert(caption("CLOSE")->y+56<=card->h);
  auto stage_colour=[&](const std::string&text){
   for(const auto&node:fake::nodes)if(node->live&&&*node!=title&&!(node->flags&1)&&node->text==text)return node->text_color;
   return std::uint32_t(0);
  };
  assert(stage_colour("Checking saved print...")!=0U); // Current summary, not a numbered stage.
  assert(stage_colour("Discard saved print")==0U);
  assert(stage_colour("Verify archived result")==0U);
  result["retirement_mode"]=false;panel.update(result);assert(title->text=="Saved print");
  result["retirement_mode"]=true;panel.update(result);assert(title->text=="Discard saved print"&&fake::nodes.size()==count);
  result["retirement_previous"]=true;panel.update(result);assert(!caption("RESULT")&&!caption("REVIEW"));
  assert(results==0&&reviews==0&&confirms==0&&refreshes==0);
  result["retirement_previous"]=false;panel.update(result);
  assert(!caption("REVIEW")&&reviews==0&&confirms==0);
  result["retirement"]={{"id","discard-1"},{"available",true},{"fresh",true},{"state","reviewed"},{"request",Json::object()},
                         {"message","Discard recovery for this saved print?"}};
  panel.update(result);panel.update(result);assert(fake::nodes.size()==count&&confirms==0);
  result["state"]="refused";result["message"]="Checkpoint hash changed: selected A does not match.";
  panel.update(result);assert(title->text=="Saved print"&&caption("DISCARD")&&caption("CLOSE")&&!caption("CANCEL"));
  bool refusal_visible=false;for(const auto&node:fake::nodes)if(node->live&&node->text.find("Checkpoint hash changed: selected A does not match.")!=std::string::npos)refusal_visible=true;
  assert(refusal_visible&&confirms==0);
  result["state"]="review";result.erase("message");panel.update(result);
  auto*action=caption("DISCARD");assert(action&&caption("CANCEL"));
  assert(stage_colour("Checking saved print...")==0U);
  assert(stage_colour("Discard saved print")==0U);
  result["retirement"]["available"]=false;panel.update(result);fake::send(action,7);assert(confirms==0);
  result["retirement"]["available"]=true;panel.update(result);fake::send(action,7);fake::send(action,7);assert(confirms==1);
  result["retirement"]["state"]="unknown";panel.update(result);assert(!caption("REFRESH"));
  assert(stage_colour("Verify archived result")==0U); // Compact confirmation has no bookkeeping stages.
  assert(refreshes==0&&confirms==1);
  result["message"]="Closing this review keeps the saved print.";
  result["retirement"]["state"]="complete";panel.update(result);assert(action->state&128);
  for(const auto*name:{"Checking saved print...","Discard saved print","Verify archived result"})
   assert(stage_colour(name)==0U);
  for(const auto&node:fake::nodes)if(node->live)assert(node->text.find("Closing this review keeps the saved print.")==std::string::npos);
  fake::send(action,7);assert(confirms==1&&refreshes==0);
  fake::send(caption("CLOSE"),7);assert(!panel.active());fake::del(parent);
 }
 // The stock Cancel route sends CANCEL_PRINT independently and reopens the same Stop.
 for(bool ace:{false,true}){
  struct CancelHttp:wmp_openace::HttpPort {
   std::atomic<unsigned>posts{0};
   std::string get(const std::string&)override{assert(false);return {};}
   std::string post(const std::string&path,const std::string&body)override{
    assert(path=="/printer/gcode/script"&&Json::parse(body).at("script")=="CANCEL_PRINT");++posts;return "{}";
   }
  } control;
  Http status;status.ace_present=ace;Port clock;wmp_openace::UiChannel c;Runtime r(status,clock,c);r.enable_print_cancel(control);
  if(ace){std::ifstream fixture(argv[2]);fixture>>status.ace;}
  status.extra_status["wm_material"]={{"session_id","cancel-session"},{"afc_metadata",{{"owner",ace?"openace":"standalone"}}},{"print_cancel_protocol",1}};
  if(ace)status.extra_status["wm_material"]["openace_print_control"]={{"protocol",1},{"active",true},{"context","print-A"}};
  status.extra_status["print_stats"]={{"filename","cancel.gcode"},{"state","paused"}};
  r.worker_step(clock.now);assert(r.route_print_cancel());assert(!r.active());r.gui_step();assert(r.active());
  auto*root=fake::top->children.back();const auto count=fake::nodes.size();assert(r.route_print_cancel());r.gui_step();assert(fake::nodes.size()==count);
  {std::function<fake::Node*(fake::Node*)>find=[&](fake::Node*n)->fake::Node*{if(n->text=="Cancel print")return n;for(auto*c:n->children)if(auto*f=find(c))return f;return nullptr;};
   auto*title=find(root);assert(title&&title->font_address==MyriadPro_Bold_24);}
  test_wait([&]{return control.posts.load()>=1;});
  assert(control.posts==1);
  fake::Node*close=nullptr;for(auto*b:root->children)for(auto*l:b->children)if(l->text=="CLOSE")close=b;
  assert(close);fake::send(close,7);assert(!r.active());r.gui_step();assert(!r.active());
  assert(r.route_print_cancel());r.gui_step();assert(r.active()&&control.posts==1);fake::del(fake::top->children.back());
 }
 // A new Stop must supersede an older unknown result even when the old
 // resolution snapshot is stale. Later completion updates the NEW panel.
 for(bool stale_resolution:{false,true})for(bool close_old:{false,true}){
  struct CancelHistoryHttp:wmp_openace::HttpPort{
   std::atomic<unsigned>clears{0};
   std::string get(const std::string&)override{assert(false);return {};}
   std::string post(const std::string&path,const std::string&body)override{
    auto request=Json::parse(body);
    if(path=="/printer/wmp/print/cancel_resolve_review")throw std::runtime_error("old review unavailable");
    if(path=="/printer/wmp/print/clear_cancelled"){++clears;return R"({"result":{"state":"complete"}})";}
    assert(path=="/printer/gcode/script"&&request.at("script")=="CANCEL_PRINT");return "{}";
   }
  } control;
  Http status;Port clock;wmp_openace::UiChannel channel;Runtime runtime(status,clock,channel);
  runtime.enable_print_cancel(control);runtime.enable_print_cancel_resolution(control);
  Json helper={{"session_id","current"},{"afc_metadata",{{"owner","standalone"}}},{"print_cancel_protocol",1},{"print_cancel_resolution_protocol",1},
   {"print_cancel",{{"id","old-cancel"},{"session","old-session"},{"file","old.gcode"},{"state","unknown"},{"message","old SD cancellation was not confirmed"}}}};
  RuntimeReceiptTest::cancel_observe(runtime,helper,{{"state","cancelled"},{"filename","old.gcode"}},true);
  runtime.gui_step();assert(RuntimeReceiptTest::cancel_tracks(runtime,"old-cancel"));
  if(close_old)RuntimeReceiptTest::close_cancel(runtime);
  const Json printing={{"state","printing"},{"filename","new.gcode"}};
  RuntimeReceiptTest::cancel_observe(runtime,helper,printing,!stale_resolution);
  assert(runtime.route_print_cancel());const auto id=RuntimeReceiptTest::cancel_result(runtime).value("id","");assert(!id.empty()&&id!="old-cancel");
  runtime.gui_step();assert(RuntimeReceiptTest::cancel_tracks(runtime,id));
  // Old history stays ignored on subsequent ticks, not only the opening tick.
  runtime.gui_step();assert(RuntimeReceiptTest::cancel_tracks(runtime,id));
  test_wait([&]{return !RuntimeReceiptTest::cancel_result(runtime).value("delivery_pending",false);});
  auto completed=RuntimeReceiptTest::cancel_result(runtime);completed["state"]="complete";completed["message"]="Print cancelled";
  helper["print_cancel"]=completed;
  RuntimeReceiptTest::cancel_observe(runtime,helper,{{"state","cancelled"},{"filename","new.gcode"}},true);
  // A Stop the person pressed closes silently once the print has stopped
  // and clears the cancelled job: no "Print cancelled." summary.
  runtime.gui_step();assert(!RuntimeReceiptTest::cancel_tracks(runtime,id));
  for(const auto&node:fake::nodes)if(node->live)
   assert(node->text.find("Print cancelled.")==std::string::npos&&node->text.find("old SD cancellation was not confirmed")==std::string::npos);
  test_wait([&]{return control.clears.load()!=0;});
  assert(control.clears==1);
  runtime.gui_step();runtime.gui_step();assert(control.clears==1&&!RuntimeReceiptTest::cancel_tracks(runtime,id));
 }
 // Restored cancellation holds open once without delivery; review and confirmation
 // are separate actions, and completion updates the retained panel in place.
 {
  struct ResolutionHttp:wmp_openace::HttpPort {
   std::atomic<unsigned>reviews{0},commands{0},intents{0};Json request;
   std::string get(const std::string&)override{assert(false);return {};}
   std::string post(const std::string&path,const std::string&body)override{
    if(path=="/printer/wmp/print/cancel_resolve_review"){
     request=Json::parse(body);request["token"]=std::string(32,'a');request["action"]="discard_saved_job";request["job_id"]="saved-job";
     ++reviews;return Json{{"result",{{"request",request},{"file","held.gcode"},{"message","Discard the reviewed saved job"}}}}.dump();
    }
    assert(path=="/printer/gcode/script");if(Json::parse(body).value("script","")=="CANCEL_PRINT"){++intents;return "{}";}++commands;return "{}";
   }
  } resolution;
  Http status;status.ace_present=false;Port clock;wmp_openace::UiChannel c;Runtime r(status,clock,c);
  r.enable_print_cancel(resolution);r.enable_print_cancel_resolution(resolution);
  auto record=Json{{"id","held-cancel"},{"session","old-session"},{"file","held.gcode"},{"state","unknown"},{"stages",Json::array()}};
  status.extra_status["wm_material"]={{"session_id","current"},{"afc_metadata",{{"owner","standalone"}}},
   {"print_cancel_protocol",1},{"print_cancel_resolution_protocol",1},{"print_cancel",record}};
  fake::top->pending_layout=true;r.worker_step(clock.now);r.gui_step();assert(!r.active());
  fake::top->pending_layout=false;r.gui_step();assert(r.active()&&resolution.commands==0);
  auto*root=fake::top->children.back();const auto count=fake::nodes.size();
  auto caption=[&](const std::string&text){for(auto*b:root->children)for(auto*l:b->children)if(l->text==text)return b;return static_cast<fake::Node*>(nullptr);};
  assert(!caption("REVIEW"));
  test_wait([&]{return caption("DISCARD")!=nullptr;},[&]{r.gui_step();std::this_thread::yield();});
  assert(caption("DISCARD")&&resolution.reviews==1&&resolution.commands==0&&fake::nodes.size()==count);
  // A visible reviewed action loses authority on disconnect, even when its
  // retained button receives a queued click. Reconnection updates in place.
  auto*reviewed_button=caption("DISCARD");
  status.extra_status["webhooks"]={{"state","shutdown"}};
  clock.now+=1000;r.worker_step(clock.now);r.gui_step();
  assert(fake::nodes.size()==count&&r.active());
  fake::send(reviewed_button,7);assert(resolution.commands==0&&resolution.reviews==1);
  status.extra_status["webhooks"]={{"state","ready"}};
  clock.now+=1000;r.worker_step(clock.now);r.gui_step();
  assert(caption("DISCARD")==reviewed_button&&fake::nodes.size()==count);
  // CLOSE dismisses the panel, not the durable hold. Status must not reopen
  // it; explicit reopening retains the read-only review without resubmission.
  fake::send(caption("CLOSE"),7);r.gui_step();assert(!r.active());
  clock.now+=1000;r.worker_step(clock.now);r.gui_step();assert(!r.active());
  assert(r.route_print_cancel());r.gui_step();assert(r.active());
  root=fake::top->children.back();const auto reopened_count=fake::nodes.size();
  assert(caption("DISCARD")&&resolution.reviews==1&&resolution.commands==0&&resolution.intents==0);
  auto*confirm=caption("DISCARD");fake::send(confirm,7);fake::send(confirm,7);
  test_wait([&]{return resolution.commands!=0;});
  assert(resolution.commands==1);
  auto receipt=resolution.request;receipt["state"]="complete";receipt["message"]="Print cancellation resolved";
  status.extra_status["wm_material"]["print_cancel_resolution"]=receipt;
  status.extra_status["wm_material"]["print_cancel"]["state"]="complete";
  clock.now+=1000;r.worker_step(clock.now);r.gui_step();assert(fake::nodes.size()==reopened_count);
  bool complete=false;for(const auto&n:fake::nodes)if(n->live&&n->text.find("Print cancelled.")!=std::string::npos)complete=true;
  assert(complete);
  // An older hold must not undo completed cleanup in the retained view.
  status.extra_status["wm_material"]["print_cancel"]=record;
  clock.now+=1000;r.worker_step(clock.now);r.gui_step();
  complete=false;for(const auto&n:fake::nodes)if(n->live&&n->text.find("Print cancelled.")!=std::string::npos)complete=true;
  assert(complete&&fake::nodes.size()==reopened_count&&resolution.commands==1);
  // A new backend session must re-evaluate the durable record instead.
  status.extra_status["wm_material"]["session_id"]="replacement";
  clock.now+=1000;r.worker_step(clock.now);r.gui_step();
  clock.now+=1000;r.worker_step(clock.now);r.gui_step();
  bool unknown=false;for(const auto&n:fake::nodes)if(n->live&&n->text.find("Cancellation could not be confirmed.")!=std::string::npos)unknown=true;
  assert(unknown&&resolution.commands==1);
  fake::send(caption("CLOSE"),7);r.gui_step();assert(!r.active()&&resolution.commands==1);
 }
 // Cancellation states use plain outcomes, preserve details, and never offer a
 // manual read-only Review. An observed stopped file is not completed docking.
 {
  StockRecoveryProgress panel;auto*parent=fake::make(fake::screen);
  Json receipt={{"state","unknown"},{"stages",Json::array({{{"name","draining"},{"state","failed"}},{{"name","cooling"},{"state","complete"}},{{"name","cancelling"},{"state","pending"}}})}};
  Json result={{"kind","print_cancel"},{"id","cancel-1"},{"state","unknown"},{"fresh",true},{"receipt",receipt},{"message","Original failure"}};
  assert(panel.open(parent,result));auto*root=parent->children.back();
  auto contains=[&](const std::string&value){for(const auto&n:fake::nodes)if(n->live&&n->parent&&n->text.find(value)!=std::string::npos)return n.get();return static_cast<fake::Node*>(nullptr);};
  auto*summary=contains("Cancellation could not be confirmed.");assert(summary);
  assert(summary->text.find("Original failure")!=std::string::npos);
  assert(!contains("Waiting for movement to stop..."));
  const auto count=fake::nodes.size();const auto writes=fake::text_writes;summary->parent->scroll=60;
  for(int i=0;i<100;++i)panel.update(result);
  assert(fake::text_writes==writes&&fake::nodes.size()==count&&summary->parent->scroll==60);
  result["fresh"]=false;panel.update(result);assert(contains("Waiting for printer status...")&& !contains("Printer status unavailable"));
  result["fresh"]=true;result["receipt"]["stages"][2]["state"]="complete";panel.update(result);
  assert(contains("Cancellation could not be confirmed."));
  result["state"]="running";panel.update(result);
  auto*running=contains("Cancelling...");assert(running&&running->text=="Cancelling...");
  result["waiting_for_pullback"]=true;result["stop_pullback_now"]=true;panel.update(result);
  auto*stop_now=contains("STOP NOW");
  assert(stop_now&&!(stop_now->parent->flags&1)&&stop_now->parent->w==ActionBar::default_width&&stop_now->parent->h==ActionBar::default_height);
  // Header actions come from the shared ActionBar: STOP rightmost, the hidden
  // REVIEW slot keeps CLOSE in place to its left.
  {auto*close_action=contains("CLOSE")->parent;
   assert(close_action->w==ActionBar::default_width&&close_action->h==ActionBar::default_height&&close_action->y==0);
   assert(close_action->x+2*(ActionBar::default_width+ActionBar::gap)==stop_now->parent->x&&stop_now->parent->x+ActionBar::default_width==root->w-6);}
  result.erase("waiting_for_pullback");result.erase("stop_pullback_now");
  result["state"]="complete";panel.update(result);assert(contains("Print cancelled."));
  // The stop point extends the existing summary label; it adds no widget and
  // is written once. Non-string or empty labels are ignored.
  {
   auto stopped=[&](const Json&point){result["receipt"]["stop_point"]=point;panel.update(result);return contains("Stopped at:");};
   assert(!stopped(5)&&!stopped({{"phase","homed"},{"label",5}})&&!stopped({{"phase","homed"},{"label",""}}));
   assert(!stopped({{"phase","homed"},{"label",std::string(161,'x')}}));
   const auto nodes=fake::nodes.size();
   auto*line=stopped({{"phase","homed"},{"label","after homing"},{"state","x"}});
   assert(line&&line==summary&&line->text.find("Stopped at: after homing")!=std::string::npos);
   assert(line->text.find("Print cancelled.")!=std::string::npos&&fake::nodes.size()==nodes);
   const auto stable=fake::text_writes;for(int i=0;i<100;++i)panel.update(result);
   assert(fake::text_writes==stable);
   result["receipt"].erase("stop_point");panel.update(result);assert(!contains("Stopped at:"));
  }
  fake::Node*close=nullptr;for(auto*b:root->children)for(auto*l:b->children)if(l->text=="DONE")close=b;
  assert(close);
  unsigned clears=0;panel.clear_cancelled=[&]{++clears;return true;};
  result["clearable"]=true;panel.update(result);
  assert(!contains("CLEAR FILE"));
  fake::send(close,7);assert(panel.active()&&clears==1&&(close->state&128));
  fake::send(close,7);assert(clears==1);
  result["clearable"]=false;result["clear_complete"]=true;
  panel.update(result);assert(!panel.active());fake::del(parent);
 }
 // Terminal recovery/discard history survives stale status without enabling actions.
 {
  StockRecoveryProgress panel;auto*parent=fake::make(fake::screen);
  Json result={{"id","terminal-history"},{"state","complete"},{"fresh",true}};
  assert(panel.open(parent,result));auto*root=parent->children.back();
  auto contains=[&](const std::string&value){for(const auto&n:fake::nodes)if(n->live&&n->text==value)return true;return false;};
  assert(contains("Recovery complete."));
  result["fresh"]=false;panel.update(result);assert(contains("Recovery complete."));
  assert(!contains("Waiting for printer status..."));
  result["state"]="abandoned";panel.update(result);assert(contains("Saved print discarded."));
  result["retirement_mode"]=true;result["retirement"]={{"state","complete"},{"available",false}};
  panel.update(result);assert(contains("Saved print discarded."));
  result.erase("retirement_mode");result.erase("retirement");
  for(const char*state:{"pending","running","paused","printing","unknown"}){
   result["state"]=state;panel.update(result);assert(contains("Waiting for printer status..."));
   for(auto*b:root->children)for(auto*l:b->children)
    if(l->text=="STOP"||l->text=="DISCARD"||l->text=="USE SAVED"||l->text=="CONFIRM")
     assert((b->flags&1)||(b->state&128));
  }
  panel.close();fake::del(parent);
 }
 // Recovery review is numbered even before an attempt receipt exists.
 {
  StockRecoveryProgress panel;auto*parent=fake::make(fake::screen);
  parent->flags|=1; // Native Continue hides the overlay before handoff.
  Json result={{"id","review-only"},{"state","pending"},{"fresh",true},{"message","Reviewing saved recovery"}};
  assert(panel.open(parent,result));
  auto find=[&](const std::string&value){for(const auto&n:fake::nodes)if(n->live&&n->text==value)return n.get();return static_cast<fake::Node*>(nullptr);};
  assert(!(parent->flags&1));
  auto*step=find("1. Check saved print");assert(step&&step->text_color==0xffff6600U);
  const auto count=fake::nodes.size();step->parent->scroll=30;
  result["state"]="refused";result["message"]="Saved format lacks required coordinates";panel.update(result);
  assert((step->flags&1)&&find("Recovery could not start.\nSaved format lacks required coordinates"));
  assert(fake::nodes.size()==count&&step->parent->scroll==30);
  result["state"]="pending";result["review"]=Json::object();panel.update(result);
  assert(find("1. Check saved print")==step&&step->text_color==0xff888888U);
  assert(find("2. Prepare printer")->text_color==0xffff6600U);
  result["review"]["fan_warnings"]=Json::array({"Missing optional auxiliary_fan"});panel.update(result);
  assert(find("Power Loss Recovery in progress...\nOptional cooling fans unavailable; their settings will not be restored."));
  assert(fake::nodes.size()==count&&step->parent->scroll==30);
  result["review"]["fan_warnings"]=Json::array();panel.update(result);
  assert(find("Power Loss Recovery in progress...")&&!find("Power Loss Recovery in progress...\nOptional cooling fans unavailable; their settings will not be restored."));

  assert(fake::nodes.size()==count);fake::del(parent);assert(!panel.active());
 }
 // Recovery progress retains widgets through live, stale and terminal updates.
 {
  StockRecoveryProgress panel;unsigned stops=0;panel.stop=[&]{++stops;return true;};
  auto*parent=fake::make(fake::screen);
  Json result={{"id","recovery-1"},{"state","running"},{"fresh",true},{"receipt",{{"state","running"},
   {"stages",Json::array({{{"name","context"},{"state","complete"}},{{"name","heating"},{"state","running"}},{{"name","wipe"},{"state","pending"}}})}}},
   {"temperatures",{{"extruder2",{{"temperature",183.4},{"target",220}}}}}};
  assert(panel.open(parent,result));auto*root=parent->children.back();
  auto find=[&](const std::string&value){for(const auto&n:fake::nodes)if(n->live&&n->text==value)return n.get();return static_cast<fake::Node*>(nullptr);};
  auto*stop=find("STOP")->parent;auto*close=find("CLOSE")->parent;auto*heat=find("3. Heat bed and nozzles");
  assert(find("1. Check saved print")->text_color==0xff888888U);
  assert(root->background_opacity==255&&find("2. Prepare printer")->text_color==0xff888888U);
  assert(heat->text_color==0xffff6600U&&!(heat->flags&1));
  assert(!(find("4. Prime and wipe")->flags&1)&&find("4. Prime and wipe")->text_color==0xffeeeeeeU);
  auto*body=heat->parent;body->scroll=80;const auto count=fake::nodes.size();
  result["temperatures"]["extruder"]={{"temperature",30},{"target",0}};
  result["temperatures"]["extruder2"]["temperature"]=219.8;panel.update(result);
  assert(find("3. Heat bed and nozzles")==heat&&body->scroll==80&&fake::nodes.size()==count);
  bool temperature=false;for(const auto&n:fake::nodes)if(n->live&&n->text.find("Head 3: 220 / 220 C")!=std::string::npos)temperature=true;
  for(const auto&n:fake::nodes)if(n->live)assert(n->text.find("Head 1:")==std::string::npos&&n->text.find("extruder")==std::string::npos);
  assert(temperature);result["fresh"]=false;panel.update(result);fake::send(stop,7);assert(stops==0&&(stop->state&128));
  result["fresh"]=true;panel.update(result);fake::send(stop,7);fake::send(stop,7);assert(stops==1&&(stop->state&128));
  result["stop"]="requested";result["state"]="stopped";result["receipt"]["state"]="stopped";panel.update(result);
  assert(fake::nodes.size()==count&&panel.active());fake::send(close,7);assert(!panel.active()&&stops==1);
  panel.update(result);assert(!panel.active()); // status does not reopen dismissed views
  assert(panel.open(parent,result));fake::del(parent);assert(!panel.active());panel.close();
 }
 // Filament actions stay ordered while minor travel/wiping become detail.
 {
  Json rows=Json::array();
  const char* phases[]={"homing","docking","mounting","preparing","heating","inserting","feeding","purging","wiping","return_docking","return_mounting","returning","finishing"};
  for(const auto* phase:phases)rows.push_back({{"phase",phase},{"label",phase}});
  for(int active=0;active<13;++active){
   const auto view=filament_progress_view(rows,active,false);
   assert(view["steps"].size()==6&&view["heading"]==phases[active]);
   unsigned running=0;bool reached=false;
   for(const auto& step:view["steps"]){
    const auto state=step.value("state","");
    if(state=="running"){++running;reached=true;}
    else assert(state==(reached?"pending":"complete"));
   }
   assert(running==1);
  }
  assert(filament_progress_view(rows,8,false)["steps"][3]["label"]=="Load filament");
  assert(filament_progress_view(rows,6,false,true)["steps"][3]["label"]=="Form tip");
  assert(filament_progress_view(rows,2,true)["steps"].size()==rows.size());
  Json hand_fed=Json::array({{{"phase","homing"},{"label","Home X/Y"}},
   {{"phase","feeding"},{"label","Form tip, don't pull yet"}},{{"phase","finishing"},{"label","Finish and turn heater off"}},
   {{"phase","removing"},{"label","Pull the filament out"}}});
  assert(filament_progress_view(hand_fed,0,false,true)["heading"]=="Homing X/Y");
  const auto shutdown=filament_progress_view(hand_fed,2,false,true);
  assert(shutdown["steps"].size()==3&&shutdown["steps"][1]["label"]=="Form tip"&&shutdown["steps"][2]["label"]=="Pull the filament out");
  assert(shutdown["heading"]=="Finish and turn heater off");
  const auto removal=filament_progress_view(hand_fed,3,false,true);
  assert(removal["steps"][2]["state"]=="running"&&removal["heading"]=="Pull the filament out");
  assert(filament_progress_view(hand_fed,1,false,true)["heading"]=="Form tip, don't pull yet");
  // Repeated nonadjacent phases must not reorder or collapse later work.
  assert(filament_progress_view(Json::array({rows[0],rows[4],rows[2]}),1,false)["steps"].size()==3);
 }
 // Print preparation shows measurements, not a duplicate step title.
 {
  Json prep={{"phase","mesh"},{"steps",Json::array({{{"phase","mesh"},{"label","Prepare bed mesh"}}})},{"mesh_progress",{{"point",7},{"total",36}}}};
  auto view=print_preparation_view({{"print_preparation",prep}});
  assert(view["value"]=="Probing point 7 of 36");
  prep["phase"]="bed";prep["temperatures"]={{"bed",{{"actual",43.5},{"target",60.}}}};
  view=print_preparation_view({{"print_preparation",prep}});assert(view["value"]=="Bed: 43 / 60 C");
 }
 // An initial ACE selection shows filament work only for the current operation.
 {
  Json prep={{"phase","initial_tool"},{"steps",Json::array({
   {{"phase","mesh"},{"label","Prepare bed mesh"}},
   {{"phase","initial_tool"},{"label","Select initial tool"}},
   {{"phase","nozzle"},{"label","Heat print nozzle"}}})},
   {"initial_tool",{{"session","ace"},{"tool",2},{"previous","old"}}}};
  Json operation={{"id","old"},{"kind","select"},{"tool",2},{"head","h1"},{"attempt",2},{"of",5},
   {"phases",Json::array({{{"key","feed"},{"state","active"}}})}};
  Json data={{"print_preparation",prep},{"openace_progress",{{"session","ace"},{"operation",operation}}}};
  assert(print_preparation_view(data)["heading"]=="Select initial tool");
  data["openace_progress"]["operation"]["id"]="current";
  auto view=print_preparation_view(data);
  assert(view["heading"]=="Load filament - Head 2"&&view["steps"][1]["state"]=="running");
  assert(view["steps"][1]["label"]=="Prepare nozzle");
  assert(view["instruction"]=="Attempt 2 of 5");
  auto first_attempt=data;
  first_attempt["openace_progress"]["operation"]["attempt"]=1;
  assert(print_preparation_view(first_attempt)["instruction"]=="");
  assert(view["value"]==""&&view["detail_steps"]==Json::array({
   {{"key","feed"},{"label","Feed filament"},{"state","running"}}}));
  auto heating=data;
  heating["heads"]=Json::array({{{"id","h0"},{"active",true},{"actual",195},{"target",220}},
                                 {{"id","h1"},{"actual",187},{"target",250}}});
  heating["openace_progress"]["operation"]["phases"]=Json::array({
    {{"key","position"},{"state","done"}},{{"key","heat"},{"state","active"}}});
  const auto heating_view=print_preparation_view(heating);
  assert(heating_view["instruction"]=="Nozzle 187 / 250 C · Attempt 2 of 5");
  assert(heating_view["detail_steps"]==Json::array({
   {{"key","position"},{"label","Prepare head"},{"state","complete"}},
   {{"key","heat"},{"label","Heat nozzle"},{"state","running"}}}));
  heating["owner"]="openace";heating["session"]="ace";heating["job"]={{"state","printing"}};
  heating["openace_progress"]["operation"]["result"]=nullptr;
  assert(openace_home_operation_caption(heating)=="Changing filament: heating 187 / 250 C (attempt 2/5)");
  heating["openace_progress"]["operation"].erase("head");
  assert(openace_home_operation_caption(heating)=="Changing filament: heating 195 / 220 C (attempt 2/5)");

  for(const auto& move:std::map<std::string,std::string>{{"reposition","Moving to feed position"},
                                                        {"return","Returning to purge position"}}){
   data["openace_progress"]["operation"]["phases"][0]["key"]=move.first;
   view=print_preparation_view(data);
   assert(view["heading"]=="Load filament - Head 2"&&view["steps"].size()==2);
   assert(view["instruction"]==move.second+" · Attempt 2 of 5");
   data["fresh"]=true;
   data["session"]="ace";
   data["openace_progress"]["operation"]["result"]=Json();
   const auto manual=openace_filament_progress_view(data,"current","h1",false);
   assert(manual["heading"]==move.second&&manual["instruction"]=="Feed attempt 2 of 5");
   assert(manual["steps"].empty());
  }
  data["openace_progress"]["operation"]["phases"][0]["key"]="feed";
  for(const auto&motion:std::map<std::string,std::string>{{"repush","Retrying filament feed"},
    {"pull_back","Pulling filament back"},{"reposition","Moving to feed position"},{"return","Returning to purge position"}}){
   data["openace_progress"]["operation"]["detail"]=motion.first;
   assert(print_preparation_view(data)["instruction"]==motion.second+" · Attempt 2 of 5");
   const auto manual=openace_filament_progress_view(data,"current","h1",false);
   assert(manual["heading"]==motion.second&&manual["steps"].size()==1);
  }
  // step_message: openACE's running sentence is the step line, with no
  // wording or attempt count of the screen's own beside it.
  data["openace_progress"]["operation"]["detail"]="repush";
  data["openace_progress"]["operation"]["message"]="Pushing B1 again";
  data["openace_progress"]["operation"]["step"]="repush";
  {
   // An openACE without the step_message feature: the message stays the
   // instruction, beside the motion wording and the attempt count.
   const auto manual=openace_filament_progress_view(data,"current","h1",false);
   assert(manual["heading"]=="Retrying filament feed"&&manual["instruction"]=="Pushing B1 again"&&!manual.contains("step_message"));
   assert(print_preparation_view(data)["instruction"]=="Retrying filament feed · Attempt 2 of 5");
  }
  data["openace_step_message"]=true;
  {
   const auto manual=openace_filament_progress_view(data,"current","h1",false);
   assert(manual["heading"]=="Pushing B1 again"&&manual["instruction"]=="");
   assert(print_preparation_view(data)["instruction"]=="Pushing B1 again");
  }
  data["openace_progress"]["operation"]["message"]="";
  data["openace_progress"]["operation"].erase("step");
  data["openace_progress"]["operation"].erase("detail");
  assert(openace_filament_progress_view(data,"current","h1",false).value("heading","")=="");
  data["openace_progress"]["operation"]["result"]="complete";
  assert(openace_motion_detail(data["openace_progress"]["operation"]).empty());
  data["print_preparation"]["phase"]="nozzle";
  assert(print_preparation_view(data)["steps"].size()==2);
  data["print_preparation"]["initial_tool"]["completed_head"]="h1";
  view=print_preparation_view(data);
  assert(view["steps"][1]["label"]=="Prepare nozzle"&&view["steps"][1]["state"]=="running");
 }
 // Worst-case print preparation fits six major phases; every live action
 // remains visible on the right and thermal work never advances mesh early.
 {
  const char* phases[]={"file","preheat","homing","bed","chamber","stabilizing","mesh","nozzle","purging"};
  Json steps=Json::array();for(const auto* phase:phases)steps.push_back({{"phase",phase},{"label",phase}});
  for(const auto* phase:phases){
   const auto view=print_preparation_view({{"print_preparation",{{"phase",phase},{"steps",steps}}}});
   assert(view["steps"].size()==6&&view["heading"]==phase);
   unsigned running=0;bool reached=false;
   for(const auto& row:view["steps"]){const auto state=row.value("state","");
    if(state=="running"){++running;reached=true;}else assert(state==(reached?"pending":"complete"));
   }
   assert(running==1);
  }
 }
 // Stock prefix heating precedes the Resume checks; do not claim they ran.
 {
  const auto view=resume_progress_view({{"fresh",true},{"resume_progress",{{"phase","preheating"}}}});
  assert(view["steps"].size()==1&&view["steps"][0]["label"]=="Preheat nozzle"&&view["steps"][0]["state"]=="running");
  Json ace={{"fresh",true},{"job",{{"state","paused"}}},{"openace_resuming","filament"},
   {"heads",Json::array({{{"id","h1"},{"actual",114.},{"target",220.}}})}};
  assert(openace_resume_progress_view(ace)["instruction"]=="Preparing filament...");
  ace["openace_resuming"]="printer";
  assert(openace_resume_progress_view(ace)["value"]=="Head 2: 114 / 220 C");
  ace["owner"]="openace";ace["session"]="ace";
  assert(openace_home_operation_caption(ace)=="Resuming: heating Head 2 114 / 220 C");
  ace["resume_progress"]={{"phase","returning"}};
  assert(openace_home_operation_caption(ace)=="Resuming: returning to print");
  ace.erase("openace_resuming");
  assert(openace_resume_progress_view(ace,true)["instruction"]=="Requesting resume...");
  ace["job"]["state"]="printing";
  assert(openace_resume_progress_view(ace,true).is_null());
  assert(openace_home_operation_caption(ace).empty());
  ace["openace_progress"]={{"session","ace"},{"operation",{{"kind","select"},{"result",nullptr},
   {"phases",Json::array({{{"key","unload"},{"state","active"}}})}}}};
  assert(openace_home_operation_caption(ace)=="Changing filament: unloading");
  ace["openace_progress"]["operation"]["detail"]="repush";
  ace["openace_progress"]["operation"]["attempt"]=2;
  ace["openace_progress"]["operation"]["of"]=5;
  assert(openace_home_operation_caption(ace)=="Changing filament: retrying filament feed (attempt 2/5)");
  // openACE with step messages: the running message names the step, not the
  // purge phase; older openACE keeps the phase wording.
  ace["openace_progress"]["operation"]={{"kind","select"},{"result",nullptr},{"message","Pushing A2 to the nozzle of Head 2"},
   {"phases",Json::array({{{"key","purge"},{"state","active"}}})}};
  assert(openace_home_operation_caption(ace)=="Changing filament: purging");
  ace["openace_step_message"]=true;
  assert(openace_home_operation_caption(ace)=="Changing filament: pushing A2 to the nozzle of Head 2");
  {const auto view=openace_operation_progress_view(ace["openace_progress"]["operation"],true);
   assert(view["steps"].size()==1&&view["steps"][0]["label"]=="Push and purge"&&view["heading"]=="Pushing A2 to the nozzle of Head 2");
   const auto older=openace_operation_progress_view(ace["openace_progress"]["operation"],false);
   assert(older["steps"][0]["label"]=="Purge nozzle");}
  ace["openace_progress"]["operation"]["result"]="ok";
  assert(openace_home_operation_caption(ace)!="Changing filament: pushing A2 to the nozzle of Head 2");
  // openACE int-18 free_tail is a step (operation.step), not a phase: with
  // step messages its sentence is the step line in the activity view and on
  // the Home resuming line.
  {auto tail=ace;
   tail["openace_progress"]["operation"]={{"kind","select"},{"result",nullptr},{"step","free_tail"},{"message","Freeing the end of the A1 spool"},
    {"phases",Json::array({{{"key","feed"},{"state","active"}}})}};
   const auto view=openace_operation_progress_view(tail["openace_progress"]["operation"],true);
   assert(view["heading"]=="Freeing the end of the A1 spool"&&view.value("step_message",false));
   for(const auto&row:view["steps"])assert(row.value("label","").find("free")==std::string::npos);
   assert(openace_home_operation_caption(tail)=="Changing filament: freeing the end of the A1 spool");
   tail["job"]["state"]="paused";tail["openace_resuming"]="filament";
   assert(openace_home_operation_caption(tail)=="Resuming: freeing the end of the A1 spool");}
  ace.erase("openace_step_message");
  ace.erase("openace_progress");
  ace["print_preparation"]={{"active",true},{"phase","bed"},{"temperatures",{{"bed",{{"actual",41.},{"target",35.}}}}}};
  assert(openace_home_operation_caption(ace)=="Cooling bed: 41 / 35 C");
  ace["print_preparation"]["temperatures"]["bed"]["actual"]=36.08;
  assert(openace_home_operation_caption(ace).empty());
 }
 // PLR groups are complete only when every reported constituent completed.
 {
  const auto rows=plr_progress_steps(Json::array({{{"name","review"},{"state","complete"}},{{"name","home_xy"},{"state","failed"}},{{"name","select_head"},{"state","complete"}},{{"name","heating"},{"state","running"}},{{"name","return_xy"},{"state","complete"}},{{"name","return_z"},{"state","pending"}}}));
  assert(rows.size()==4&&rows[0]["state"]=="complete"&&rows[1]["label"]=="Prepare printer"&&rows[1]["state"]=="failed"&&rows[2]["state"]=="running"&&rows[3]["state"]=="pending");
  assert(plr_progress_steps(Json::array()).empty());
  assert(plr_progress_detail(Json::array({{{"name","bottom_z"},{"state","complete"}},{{"name","select_head"},{"state","running"}}}))=="Selecting print head...");
  assert(plr_progress_detail(Json::array({{{"name","wipe"},{"state","running"}}}))=="Wiping nozzle...");
  assert(plr_progress_detail(Json::array({{{"name","wipe"},{"state","pending"}}})).empty());
 }
 // Shared progress layout retains decision controls and has no operation state.
 {
  auto*parent=fake::make(fake::screen);StockProgressPanel panel;
  assert(panel.attach(parent,0,0,680,320));
  auto*choices=static_cast<fake::Node*>(panel.choices_parent());auto*decision=fake::make(choices);
  Json view={{"steps",Json::array({{{"label","Prepare"},{"state","complete"}},{{"label","Head 3"},{"state","running"}},{{"label","Finish"},{"state","pending"}}})},{"instruction","Insert filament, then continue."},{"decisions",true}};
  panel.update(view);const auto count=fake::nodes.size();
  assert(choices->parent->parent->x>0&&decision->live&&!(choices->flags&1));
  panel.update(view);assert(fake::nodes.size()==count&&panel.choices_parent()==choices&&decision->live);
  auto*root=choices->parent->parent->parent;auto*steps=root->children[1];
  assert(steps->children[0]->text=="1. Prepare"&&steps->children[0]->text_color==0xff888888U);
  assert(steps->children[1]->text_color==0xffff6600U&&steps->children[2]->text_color==0xffeeeeeeU);
  const auto row_layouts=steps->children[0]->layout_updates;
  view["instruction"]="127 / 160 C";panel.update(view);
  assert(steps->children[0]->layout_updates==row_layouts);
  view["steps"][1]["state"]="failed";panel.update(view);
  assert(steps->children[1]->text_color==0xffff6666U);
  view["steps_width"]=200;panel.update(view);assert(steps->w==200);
  view["steps_width"]=9999;panel.update(view);assert(steps->w==520);
  auto malformed=view;malformed["steps"]=Json::object();panel.update(malformed);
  assert(steps->children[1]->text_color==0xffff6666U&&steps->w==520);
  view["instruction"]="";view["decisions"]=false;panel.update(view);
  assert(steps->w==680&&(choices->parent->parent->flags&1)&&decision->live);
  view["steps"][1]["state"]="running";view["heading"]="Head 3";view["instruction"]="Head 3...";panel.update(view);
  assert(steps->w==680&&(choices->parent->parent->flags&1));
  view["value"]="120 / 160 C";panel.update(view);
  assert(steps->w<680&&!(choices->parent->parent->flags&1));
  view["value"]="";view["note"]="The nozzle is hot.";panel.update(view);
  assert(steps->w<680&&!(choices->parent->parent->flags&1));
  view["note"]="";view["heading"]="";view["instruction"]="";
  view["steps"]=Json::array();view["instruction"]="Print cancelled.";panel.update(view);
  assert((steps->flags&1)&&choices->parent->parent->x==0&&choices->parent->parent->w==680);
  fake::del(parent);assert(!panel.attached()&&!panel.choices_parent());panel.close();
 }
 // Resume uses shared progress and leaves removal to the stock popup.
 {
  auto*popup=fake::make(fake::top);popup->w=770;popup->h=380;auto*short_row=fake::make(popup);short_row->w=700;short_row->h=140;auto*label=static_cast<fake::Node*>(fake::make_label(short_row));label->text="Resuming print...";
  StockResumeProgress panel;
  auto progress=data;progress["owner"]="standalone";progress["fresh"]=true;
  progress["resume_progress"]={{"phase","heating"}};
  progress["heads"]=Json::array({{{"id","h2"},{"actual",160},{"target",220}}});
  panel.update(progress);const auto count=fake::nodes.size();
  auto find=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text)return n.get();return static_cast<fake::Node*>(nullptr);};
  assert(find("2. Heat bed and nozzle")&&find("Head 3: 160 / 220 C"));
  assert(find("2. Heat bed and nozzle")->text_color==0xffff6600U);
  assert(find("3. Return to print")->parent->parent->parent==popup);
  assert(find("3. Return to print")->parent->h>=240);
  panel.update(progress);assert(fake::nodes.size()==count);
  progress["resume_progress"]["phase"]="returning";panel.update(progress);
  assert(find("3. Return to print")->text_color==0xffff6600U);
  progress["fresh"]=false;panel.update(progress);assert(find("Waiting for printer status..."));
  progress["fresh"]=true;progress["resume_progress"]=Json::object();panel.update(progress);assert(find("Preparing to resume..."));
  fake::del(popup);panel.update(progress);assert(!label->live&&fake::nodes.size()==count);
  popup=fake::make(fake::top);label=static_cast<fake::Node*>(fake::make_label(popup));label->text="Unrelated popup";
  const auto unrelated_count=fake::nodes.size();panel.update(progress);assert(fake::nodes.size()==unrelated_count);
  label->text="Resuming print...";progress["owner"]="openace";panel.update(progress);assert(fake::nodes.size()==unrelated_count);
  fake::del(popup);
 }
 // A paused empty head gets one review invitation, never automatic service.
 {
  fake::DeferredSizes deferred_layout;
  StockPausePrompt prompt;unsigned reviews=0,selected=99;
  prompt.review=[&](unsigned head){++reviews;selected=head;};
  auto paused=data;paused["fresh"]=true;paused["owner"]="standalone";paused["session"]="prompt-session";
  paused["job"]={{"state","paused"}};paused["filament_operation"]=Json::object();paused["toolhead_operation"]=Json::object();
  paused["heads"]=Json::array({{{"id","h2"},{"loaded",{{"state","empty"}}}}});
  paused["paused_filament"]={{"available",true},{"head","h2"},{"serviced",false},
   {"origin",{{"head","h2"},{"session","prompt-session"},{"id",std::string(32,'c')},{"file_position",120}}}};
  auto title=[&](){for(const auto&n:fake::nodes)if(n->live&&n->text=="Filament needed - Head 3")return n.get();return static_cast<fake::Node*>(nullptr);};
  auto button=[&](const std::string&caption){auto*t=title();if(!t)return static_cast<fake::Node*>(nullptr);for(auto*b:t->parent->children)for(auto*l:b->children)if(l->live&&l->text==caption)return b;return static_cast<fake::Node*>(nullptr);};
  prompt.update(paused);assert(title()&&button("LOAD")&&button("CANCEL")&&reviews==0);
  auto*card=title()->parent;auto*overlay=card->parent;
  assert(title()->text_color==0xffeeeeeeU);
  assert(button("CANCEL")->children[0]->text_color==0xffeeeeeeU);
  for(auto*n:card->children)for(auto*l:n->children)if(l->text.find("The print is paused.")==0)assert(l->text_color==0xffeeeeeeU);
  assert(card->w<=560&&card->h<=280&&card->x==(fake::screen->w-card->w)/2&&card->y==(fake::screen->h-card->h)/2);
  assert(overlay->w==fake::screen->w&&overlay->h==fake::screen->h&&(overlay->flags&2)&&overlay->background_opacity==0);
  assert(title()->font_address==MyriadPro_Regular_22&&button("LOAD")->children[0]->font_address==MyriadPro_Bold_24&&button("LOAD")->children[0]->h==40);
  overlay_box(button("LOAD"),16,card->h-72,card->w/2-24,56);overlay_box(button("CANCEL"),card->w/2+8,card->h-72,card->w/2-24,56);
  overlay_box(title(),16,16,card->w-32,36);
  for(auto*n:card->children)for(auto*l:n->children)if(l->text.find("The print is paused.")==0){overlay_box(n,16,58,card->w-32,card->h-146);assert((n->flags&16)&&l->w==card->w-40&&l->label_long_mode==0);}
  const auto count=fake::nodes.size();prompt.update(paused);assert(fake::nodes.size()==count);
  auto*retained=button("LOAD");auto stale=paused;stale["fresh"]=false;prompt.update(stale);
  assert(title()&&button("LOAD")==retained&&(retained->state&128)&&fake::nodes.size()==count);
  fake::send(retained,7);assert(title()&&reviews==0);
  prompt.update(paused);assert(title()&&button("LOAD")==retained&&!(retained->state&128)&&fake::nodes.size()==count);fake::send(button("CANCEL"),7);assert(!title()&&reviews==0);
  prompt.update(paused);assert(!title()); // dismissal survives repeated status
  paused["paused_filament"]["origin"]["id"]=std::string(32,'d');
  prompt.update(paused);assert(title());fake::send(button("LOAD"),7);assert(!title()&&reviews==1&&selected==2);
  prompt.update(paused);assert(!title());
  paused["paused_filament"]["origin"]["id"]=std::string(32,'e');
  prompt.update(paused,false);assert(!title());prompt.update(paused);assert(title());
  auto resumed=paused;resumed["job"]["state"]="printing";prompt.update(resumed);assert(!title());
  for(const auto&kind:{"owner","session","loaded","serviced","operation"}){
   auto invalid=paused;
   if(std::string(kind)=="owner")invalid["owner"]="openace";
   if(std::string(kind)=="session")invalid["session"]="new-session";
   if(std::string(kind)=="loaded")invalid["heads"][0]["loaded"]["state"]="loaded";
   if(std::string(kind)=="serviced")invalid["paused_filament"]["serviced"]=true;
   if(std::string(kind)=="operation")invalid["filament_operation"]={{"state","running"}};
   prompt.update(invalid);assert(!title());
  }
  for(const auto*key:{"filament_operation","toolhead_operation"})for(const auto*state:{"unknown","failed","pending","running"}){
   auto changed=paused;changed[key]={{"state",state},{"recovered",false}};
   prompt.update(changed);const bool historical=std::string(state)=="unknown"||std::string(state)=="failed";
   assert(bool(title())==historical&&reviews==1);
   if(historical){
    bool guidance=false;for(const auto&n:fake::nodes)if(n->live&&n->text.find("Check the filament in the head, then press Load.")==0)guidance=true;
    assert(guidance&&button("LOAD")&&!(button("LOAD")->state&128));
   }
  }
  prompt.update(paused);assert(title());auto*old=button("LOAD");
  auto*previous=fake::screen;fake::screen=fake::make(nullptr);fake::send(old,7);assert(reviews==1&&title());prompt.update(paused);assert(!title());fake::screen=previous;
  prompt.close();
  unsigned resumes=0;prompt.resume=[&]{++resumes;return true;};
  auto ace=paused;ace["owner"]="openace";
  ace["openace_pause_attention"]={{"code","unit_disconnected"},{"head","h2"},{"tool",2},
    {"message","The ACE is disconnected."},{"resume",false}};
  auto visible=[&](const std::string&text){
   for(const auto&n:fake::nodes)if(n->live&&n->text==text&&n->parent&&!(n->parent->flags&1))return n.get();
   return static_cast<fake::Node*>(nullptr);
  };
  prompt.update(ace);auto*paused_title=visible("Print paused - Head 3");
  assert(paused_title&&visible("CLOSE")&&!visible("RESUME")&&visible("The ACE is disconnected."));
  ace["openace_pause_attention"]["message"]="The ACE reconnected. Press Resume to continue.";
  ace["openace_pause_attention"]["resume"]=true;
  prompt.update(ace);auto*resume=visible("RESUME");
  assert(visible("Print paused - Head 3")==paused_title&&resume&&visible("The ACE reconnected. Press Resume to continue."));
  auto stale_ace=ace;stale_ace["fresh"]=false;prompt.update(stale_ace);
  fake::send(resume->parent,7);assert(resumes==0&&!visible("RESUME"));
  prompt.update(ace);assert(visible("RESUME")==resume);
  fake::send(resume->parent,7);assert(resumes==1&&!visible("Print paused - Head 3"));
  ace["openace_pause_attention"]={{"code","stop_unconfirmed"},{"head","h2"},
    {"message","Check the ACE unit."},{"resume",false}};
  prompt.update(ace);
  assert(visible("RESUME")&&visible("Check the ACE unit."));
  prompt.close();
 }
 // Hand-fed M600: LOAD or UNLOAD from the head's live state beside RESUME,
 // no review step.
 {
  fake::DeferredSizes deferred_layout;
  StockPausePrompt prompt;unsigned loads=0,unloads=0,resumes=0,selected=99;
  prompt.review=[&](unsigned head){++loads;selected=head;};
  prompt.unload=[&](unsigned head){++unloads;selected=head;};
  bool accept=true;prompt.resume=[&]{++resumes;return accept;};
  auto paused=data;paused["fresh"]=true;paused["owner"]="standalone";paused["session"]="m600-session";
  paused["job"]={{"state","paused"}};paused["filament_operation"]=Json::object();paused["toolhead_operation"]=Json::object();
  paused["heads"]=Json::array({{{"id","h2"},{"loaded",{{"state","loaded"}}}}});
  paused["paused_filament"]={{"available",true},{"head","h2"},{"serviced",false},{"filament_change",true},
   {"declared_filament",{{"id",7},{"file_tool",2},{"material","PLA"},{"color","#112233"},{"name","Galaxy Black"}}},
   {"declaration_note",""},
   {"origin",{{"head","h2"},{"session","m600-session"},{"id",std::string(32,'a')},{"file_position",80}}}};
  auto live=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text)return n.get();return static_cast<fake::Node*>(nullptr);};
  auto title=[&]{return live("Filament change for Head 3");};
  auto button=[&](const std::string&caption){auto*t=title();if(!t)return static_cast<fake::Node*>(nullptr);for(auto*b:t->parent->children)for(auto*l:b->children)if(l->live&&l->text==caption)return b;return static_cast<fake::Node*>(nullptr);};
  const std::string unload_text="Unload this head, then load the new filament. Use Resume when ready.";
  const std::string load_text="Load the new filament into this head, then use Resume when ready.";
  prompt.update(paused);
  assert(title()&&button("UNLOAD")&&button("RESUME")&&button("CANCEL")&&!button("LOAD")&&!live("Filament needed - Head 3"));
  assert(live("Galaxy Black (PLA) #112233\n"+unload_text));
  // The alert keeps the whole screen; three 56 px actions in one row inside the card.
  auto*card=title()->parent;auto*overlay=card->parent;assert(overlay->w==fake::screen->w&&overlay->h==fake::screen->h);
  {
   const int third=(card->w-48)/3;
   overlay_box(button("UNLOAD"),16,card->h-72,third,56);overlay_box(button("RESUME"),24+third,card->h-72,third,56);
   overlay_box(button("CANCEL"),32+2*third,card->h-72,third,56);
   assert(third>=120&&32+3*third<=card->w-16);
   assert(button("RESUME")->children[0]->font_address==MyriadPro_Bold_24);
  }
  // RESUME: one tap sends one resume; a refusal keeps the card; stale status sends nothing.
  accept=false;fake::send(button("RESUME"),7);assert(resumes==1&&title()&&button("RESUME"));
  auto stale=paused;stale["fresh"]=false;prompt.update(stale);
  assert(button("RESUME")->state&128);fake::send(button("RESUME"),7);assert(resumes==1&&title());
  prompt.update(paused);assert(!(button("RESUME")->state&128));
  accept=true;fake::send(button("RESUME"),7);assert(resumes==2&&!title()&&loads==0&&unloads==0);
  prompt.update(paused);assert(!title());
  paused["paused_filament"]["origin"]["id"]=std::string(32,'c');resumes=0;
  prompt.update(paused);assert(title()&&button("UNLOAD"));
  paused["paused_filament"]["declaration_note"]="Slicer filament not read: Invalid M600 filament IDs.";
  prompt.update(paused);
  assert(live("Galaxy Black (PLA) #112233\nSlicer filament not read: Invalid M600 filament IDs.\n"+unload_text));
  // UNLOAD goes straight to the Unload page for the head; no review prompt follows.
  fake::send(button("UNLOAD"),7);assert(!title()&&unloads==1&&loads==0&&resumes==0&&selected==2);
  prompt.update(paused);assert(!title());
  // The live state decides the action: an empty head after the unload offers LOAD.
  paused["heads"][0]["loaded"]["state"]="empty";paused["paused_filament"]["serviced"]=true;
  paused["paused_filament"]["declared_filament"].erase("name");paused["paused_filament"]["declaration_note"]="";
  prompt.update(paused);
  assert(title()&&button("LOAD")&&button("RESUME")&&button("CANCEL")&&!button("UNLOAD")&&live("PLA #112233\n"+load_text));
  fake::send(button("LOAD"),7);assert(!title()&&loads==1&&unloads==1&&resumes==0&&selected==2);
  // Loaded after the service: the prompt stays away so the stock Resume is reachable.
  paused["heads"][0]["loaded"]["state"]="loaded";prompt.update(paused);assert(!title());
  // Without a declaration or note only the guidance shows.
  paused["paused_filament"]["serviced"]=false;paused["paused_filament"]["declared_filament"]=nullptr;
  paused["paused_filament"]["origin"]["id"]=std::string(32,'b');
  prompt.update(paused);assert(title()&&button("UNLOAD")&&live(unload_text));
  // Unknown filament state shows nothing; operations in flight hide the prompt.
  paused["heads"][0]["loaded"]["state"]="unknown";prompt.update(paused);assert(!title());
  paused["heads"][0]["loaded"]["state"]="empty";paused["filament_operation"]={{"state","running"}};prompt.update(paused);assert(!title());
  paused["filament_operation"]=Json::object();prompt.update(paused);assert(title()&&button("LOAD"));
  // Not a filament change: the original prompt, title and LOAD-only eligibility.
  paused["paused_filament"]["filament_change"]=false;prompt.update(paused);
  assert(!title()&&live("Filament needed - Head 3")&&live("The print is paused. Load filament into this head, then use Resume when ready."));
  {auto*t=live("Filament needed - Head 3");bool resume_shown=false;for(auto*b:t->parent->children)for(auto*l:b->children)if(l->live&&l->text=="RESUME")resume_shown=true;assert(!resume_shown);}
  paused["heads"][0]["loaded"]["state"]="loaded";prompt.update(paused);assert(!live("Filament needed - Head 3"));
  prompt.close();assert(resumes==0);
  // The helper reads only a live standalone M600 pause for its own head.
  paused["paused_filament"]["filament_change"]=true;
  paused["paused_filament"]["declared_filament"]={{"id",7},{"file_tool",2},{"material","PETG"},{"color","#abcdef"}};
  assert(declared_filament_line(paused,"h2")=="PETG #abcdef"&&declared_filament_line(paused,"h1").empty());
  paused["paused_filament"]["filament_change"]=false;assert(declared_filament_line(paused,"h2").empty());
 }
 // Progressive enhancement follows definitive ownership only on the visible page.
 {
  setenv("WMP_RELEASE_IDENTITY","r4@12345678",1);
  assert(StockDiagnostics::release_caption()=="r4@12345678");
  StockDiagnostics diagnostics;auto*about=fake::make(fake::screen);about->w=800;about->h=480;
  auto supported_mapping=data;supported_mapping["fresh"]=true;supported_mapping["owner"]="standalone";supported_mapping["print_start_protocol"]=1;supported_mapping["capabilities"].erase("start_print");
  assert(StockDiagnostics::describe(supported_mapping).find("Filament system: WM+ (no ACE)")!=std::string::npos);
  supported_mapping["owner"]="openace";
  assert(StockDiagnostics::describe(supported_mapping).find("Filament system: openACE")!=std::string::npos);
  assert(StockDiagnostics::describe(supported_mapping).find("Version: r4@12345678")==0);
  assert(StockDiagnostics::describe(supported_mapping).find("openACE settings")==std::string::npos);
  supported_mapping["openace_config_notice"]={{"message","openACE ignored 1 setting; see the list."},{"detail","feed_retries is not used by this version."}};
  assert(StockDiagnostics::describe(supported_mapping).find("openACE settings: openACE ignored 1 setting; see the list.\nfeed_retries is not used by this version.")!=std::string::npos);
  supported_mapping.erase("openace_config_notice");
  for(const auto*internal:{"ms ago","Advertised","Supported","Deferred","/tmp/"})
   assert(StockDiagnostics::describe(supported_mapping).find(internal)==std::string::npos);
  setenv("WMP_RELEASE_IDENTITY","r5@0123456789abcdef0123",1);
  assert(StockDiagnostics::release_caption()=="r5@012345...bcdef0123");
  setenv("WMP_RELEASE_IDENTITY","r4@12345678",1);
  auto*sidebar_wrapper=fake::make(about);sidebar_wrapper->w=800;sidebar_wrapper->h=480;
  auto*content=fake::make(about);content->w=670;content->h=340;
  auto*list=fake::make(content);list->w=670;list->h=314;
  for(int i=0;i<6;++i){auto*row=fake::make(list);row->w=670;row->h=56;row->y=i*57;}
  auto*stock_label=fake::make(content);stock_label->text="Stock firmware information";
  about->pending_layout=sidebar_wrapper->pending_layout=content->pending_layout=true;
  diagnostics.created(about);diagnostics.update(data);
  auto find=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text)for(auto*p=n->parent;p;p=p->parent)if(p==content)return n->parent;return static_cast<fake::Node*>(nullptr);};
  auto*entry=find("WonderMaker+");assert(entry&&entry->parent==list&&entry->y==0&&entry->h==56&&stock_label->live);
  assert(find("r4@12345678")==entry);
  // A SettingsRow: title, value, chevron and separator, none of which takes the tap.
  assert(entry->children.size()==4&&entry->children[2]->kind=="line"&&entry->children[3]->h==1);
  for(auto*child:entry->children)assert(!(child->flags&2));
  assert(list->children.front()==entry);
  for(unsigned i=1;i<=6;++i)assert(list->children[i]->y==int(i)*57);
  for(auto*child:entry->children)if(child->is_label)assert(child->text_color==0xffffffffU);
  fake::send(entry,7);assert(find("About WonderMaker+")&&find("CLOSE")&&(stock_label->flags&1)&&(list->flags&1));
  assert(find("About WonderMaker+")->background_opacity==0);
  auto*diagnostic_body=static_cast<fake::Node*>(nullptr);
  for(auto*child:find("About WonderMaker+")->children)
   for(auto*label:child->children)
    if(label->text.find("Version:")==0){diagnostic_body=child;assert(label->text_color==0xffffffffU);}
  assert(diagnostic_body&&diagnostic_body->background_opacity==0&&(diagnostic_body->flags&16));
  for(const auto&n:fake::nodes)if(n->live&&n->text==StockDiagnostics::describe(data))assert(n->h!=-1);
  const auto size=fake::nodes.size();
  assert(diagnostics.open());
  diagnostics.update(data);assert(fake::nodes.size()==size);
  auto stale=data;stale["fresh"]=false;diagnostics.update(stale);
  assert(find(StockDiagnostics::describe(stale))&&StockDiagnostics::describe(stale).find("Filament system: Unknown")!=std::string::npos);
  fake::send(find("CLOSE"),7);assert(!find("About WonderMaker+")&&stock_label->live&&!(stock_label->flags&1)&&!(list->flags&1));
  about->flags|=1;fake::send(entry,7);assert(!find("About WonderMaker+"));about->flags&=~1U;
  fake::send(entry,7);assert(find("About WonderMaker+"));fake::del(about);diagnostics.update(data);assert(!diagnostics.open());
  unsetenv("WMP_RELEASE_IDENTITY");
 }
 {
  wmp_openace::UiChannel setup_channel;Runtime setup(http,port,setup_channel);
  auto idle=data;idle["owner"]="standalone";idle["fresh"]=true;idle["job"]={{"state","idle"}};
  idle["filament_operation"]=Json::object();idle["toolhead_operation"]=Json::object();
  idle["calibration_session"]="setup-session";
  char setup_directory[]="/tmp/wmp-onboarding-XXXXXX";
  assert(::mkdtemp(setup_directory));
  const auto marker=std::string(setup_directory)+"/need_oobe";
  {std::ofstream file(marker);file<<"setup required\n";assert(file.good());}
  unsigned completed=0;std::string destination;bool writable=false;
  setup.set_stock_navigation([&](const char*name){destination=name;});
  setup.set_finish_onboarding([&](){++completed;return writable&&finish_setup(setup_directory);});
  assert(!setup.finish_onboarding()&&completed==0);
  assert(!setup.onboarding_file_navigation("filelist_local_page"));
  // Enter through the production successful checkpoint handoff rather than
  // bypassing the guide transition with begin_onboarding().
  std::vector<std::string> setup_commands;
  setup.set_calibration_sender([&](const std::string&command){setup_commands.push_back(command);return true;});
  wmp_openace::runtime.store(&setup);
  auto*skip=fake::make(fake::screen);fake::Event skip_click{skip,7,nullptr};
  wmp_openace::unified_guide_calibration_event(&skip_click);fake::del(skip);
  wmp_openace::unified_setup_filament_guide(nullptr);
  assert(setup.onboarding_active()); // Marker protected before checkpoint completion.
  wmp_openace::unified_retired_guide_worker();wmp_openace::unified_retired_guide_worker();
  wmp_openace::runtime.store(nullptr);
  setup.gui_step();assert(destination.empty()&&setup_commands.empty());
  RuntimeReceiptTest::adoption_status(setup,idle,Json::object(),port.now);
  setup.gui_step();assert(destination.empty()&&setup_commands.size()==1);
  assert(setup_commands.front().find("_WMP_CALIBRATION_COMMAND HEX=4d343030 TOKEN=")==0);
  assert(::access(marker.c_str(),F_OK)==0&&completed==0);
  setup.gui_step();assert(setup_commands.size()==1&&destination.empty());
  idle["calibration_checkpoint"]=setup_commands.front().substr(setup_commands.front().find("TOKEN=")+6);
  RuntimeReceiptTest::adoption_status(setup,idle,Json::object(),port.now);
  setup.gui_step();assert(destination.empty()); // checkpoint queues navigation for the next GUI tick
  setup.gui_step();assert(destination=="filament_page"&&setup_commands.size()==1);destination.clear();
  for(bool managed:{false,true})for(auto caller:{std::uintptr_t(0x4fd4d4),std::uintptr_t(0x4fd48c),std::uintptr_t(0x44a454)})
   for(const auto&command:{std::string("rm /home/t13dp/need_oobe -f"),std::string("rm /tmp/other -f"),std::string("rm /home/t13dp/need_oobe -f; echo changed")})
    assert(suppress_file_setup_completion(caller,command,managed)==(managed&&caller==0x4fd4d4&&command=="rm /home/t13dp/need_oobe -f"));
  assert(!setup.onboarding_file_navigation(nullptr));
  assert(!setup.onboarding_file_navigation("filament_page"));
  assert(!setup.onboarding_file_navigation("filelist_local_page"));
  assert(setup.onboarding_active()&&completed==0&&::access(marker.c_str(),F_OK)==0);
  // Failed guide result has a real BACK exit; it never invokes completion.
  assert(setup.calibration_navigation("guide_calibration_finish_page"));
  auto failed_setup=idle;failed_setup["calibration_failed"]="setup probe failed";
  RuntimeReceiptTest::adoption_status(setup,failed_setup,Json::object(),port.now);setup.gui_step();
  fake::Node*setup_back=nullptr;
  for(auto&node:fake::nodes)if(node->live&&node->text=="BACK"&&node->parent&&node->parent->parent==fake::screen->children.back())setup_back=node->parent;
  assert(setup_back);fake::send(setup_back,7);
  assert(destination=="main_page"&&completed==0&&::access(marker.c_str(),F_OK)==0);
  assert(setup.stock_maintenance_allowed()); // History cannot reserve movement after leaving.
  assert(!setup.onboarding_file_navigation("filelist_local_page")); // Files may open without completion.
  setup.gui_step();destination.clear();
  for(const auto*key:{"filament_operation","toolhead_operation"})for(const auto*state:{"pending","running","unknown","failed"}){
   auto busy=idle;busy[key]={{"state",state}};RuntimeReceiptTest::adoption_status(setup,busy,Json::object(),port.now);
   assert(!setup.finish_onboarding()&&completed==0);
  }
  // A recorded calibration failure is intentionally latched for this Runtime;
  // its restart-required case is covered separately above, not cleared here.
  for(const auto&patch:{Json{{"calibration_active",true}},Json{{"calibration_session",""}}}){
   auto bad=idle;bad.update(patch);RuntimeReceiptTest::adoption_status(setup,bad,Json::object(),port.now);
   assert(!setup.finish_onboarding()&&completed==0);
  }
  auto paused=idle;paused["job"]["state"]="paused";RuntimeReceiptTest::adoption_status(setup,paused,Json::object(),port.now);
  assert(!setup.finish_onboarding()&&completed==0);
  RuntimeReceiptTest::adoption_status(setup,idle,Json::object(),port.now-3000);
  assert(!setup.finish_onboarding()&&completed==0);
  RuntimeReceiptTest::adoption_status(setup,idle,Json::object(),port.now);
  assert(!setup.finish_onboarding()&&completed==1&&destination.empty());
  assert(::access(marker.c_str(),F_OK)==0);
  writable=true;assert(setup.finish_onboarding()&&completed==2&&destination=="main_page");
  assert(::access(marker.c_str(),F_OK)<0&&errno==ENOENT);
  assert(::rmdir(setup_directory)==0);
  assert(!setup.finish_onboarding()&&completed==2);setup.gui_step();assert(destination=="main_page");
  assert(!setup.onboarding_file_navigation("filelist_local_page"));
 }
}
