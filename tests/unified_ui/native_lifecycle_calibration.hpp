// Part of native_lifecycle.cpp (included there, one translation unit).
// Probe editor, maintenance calibration, identification and guide calibration.

static void calibration_tests(Json&data,Http&http,Port&port){
 {
  assert(stock_probe_page("probe_calibrate_page"));
  assert(!stock_probe_page(nullptr)&&!stock_probe_page("maintenance_page"));
  auto*page=fake::make(fake::screen);auto*button=fake::make(page);
  for(unsigned id=0;id<14;++id){fake::Event e{button,7,reinterpret_cast<void*>(std::uintptr_t(id))};assert(stock_probe_editor_event(&e));}
  fake::Event e{button,7,reinterpret_cast<void*>(14)};assert(!stock_probe_editor_event(&e));
  e.data=nullptr;e.code=6;assert(!stock_probe_editor_event(&e));e.code=7;
  for(auto*n:{button,page}){n->state|=128;assert(!stock_probe_editor_event(&e));n->state&=~128U;}
  page->flags|=1;assert(!stock_probe_editor_event(&e));page->flags&=~1U;
  auto*detached=fake::make(nullptr);e.node=detached;assert(!stock_probe_editor_event(&e));
  e.node=button;fake::del(page);assert(!stock_probe_editor_event(&e));fake::del(detached);
  assert(!stock_probe_editor_event(nullptr));
 }
 // Independent password-success sender cannot bypass admission or touch GUI.
 {
  unsigned checks=0,notices=0;bool allow=false;
  auto admitted=[&]{++checks;return allow;};auto notice=[&]{++notices;};
  assert(!refuse_factory_confirmation(0x4c415c,admitted,notice)&&checks==0&&notices==0);
  assert(refuse_factory_confirmation(0x4c4160,admitted,notice)&&checks==1&&notices==1);
  allow=true;assert(!refuse_factory_confirmation(0x4c4160,admitted,notice)&&checks==2&&notices==1);
  assert(refuse_factory_confirmation(0x4c4160,{},{}));
 }
 // Factory machine actions must not delegate without positive admission.
 {
  auto*page=fake::make(fake::screen);auto*button=fake::make(page);
  for(unsigned id:{8U,9U,10U,13U,14U}){
   fake::Event event{button,7,reinterpret_cast<void*>(std::uintptr_t(id))};
   assert(stock_factory_probe_event(&event)==2);
   unsigned calls=0;auto admitted=[&]{++calls;return true;};
   assert(stock_factory_probe_event(&event,[]{return false;})==2);
   assert(stock_factory_probe_event(&event,admitted)==0&&calls==1);
   for(auto*n:{button,page}){n->state|=128;assert(stock_factory_probe_event(&event,admitted)==1&&calls==1);n->state&=~128U;}
   page->flags|=1;assert(stock_factory_probe_event(&event,admitted)==1&&calls==1);page->flags&=~1U;
  }
  fake::del(page);
 }
 // Factory probe review/navigation stay usable even when machine admission refuses.
 {
  auto*page=fake::make(fake::screen);auto*button=fake::make(page);
  for(unsigned id=0;id<16;++id){fake::Event event{button,7,reinterpret_cast<void*>(std::uintptr_t(id))};
   const bool machine=id==8||id==9||id==10||id==13||id==14;
   assert(stock_factory_probe_event(&event,[]{return false;})==(id==12?3:id==11?1:machine?2:0));}
  fake::Event probe{button,7,reinterpret_cast<void*>(12)};
  for(auto*n:{button,page}){n->state|=128;assert(stock_factory_probe_event(&probe)==1);n->state&=~128U;}
  page->flags|=1;assert(stock_factory_probe_event(&probe)==1);page->flags&=~1U;
  probe.code=6;assert(stock_factory_probe_event(&probe)==1);probe.code=7;
  auto*detached=fake::make(nullptr);probe.node=detached;assert(stock_factory_probe_event(&probe)==1);
  probe.node=button;fake::del(page);assert(stock_factory_probe_event(&probe)==1);
  assert(stock_factory_probe_event(nullptr)==1);fake::del(detached);
 }
 // Knife jog/save refuse before display mutation; distance and Close remain usable.
 {
  auto*page=fake::make(fake::screen);auto*button=fake::make(page);unsigned calls=0;
  for(unsigned id=0;id<10;++id){
   fake::Event event{button,7,reinterpret_cast<void*>(std::uintptr_t(id))};
   const bool machine=id==6||id==7||id==9;
   assert(stock_knife_event(&event)==(machine?2:0));
   auto allowed=[&]{++calls;return true;};const auto before=calls;
   assert(stock_knife_event(&event,allowed)==0&&calls==before+unsigned(machine));
   for(auto*n:{button,page}){n->state|=128;assert(stock_knife_event(&event,allowed)==1&&calls==before+unsigned(machine));n->state&=~128U;}
   page->flags|=1;assert(stock_knife_event(&event,allowed)==1);page->flags&=~1U;
   event.code=6;assert(stock_knife_event(&event,allowed)==1);
  }
  fake::Event invalid{button,7,reinterpret_cast<void*>(10)};assert(stock_knife_event(&invalid)==1);
  fake::del(page);assert(stock_knife_event(&invalid)==1);
  assert(stock_knife_event(nullptr)==1);
 }
 // Maintenance admission precedes vendor preparation; navigation stays usable.
 {
  auto*page=fake::make(fake::screen);auto*button=fake::make(page);unsigned calls=0;bool allow=false;
  auto admitted=[&]{++calls;return allow;};
  fake::Event start{button,7,nullptr};
  assert(stock_maintenance_event(&start,admitted)==2);allow=true;
  assert(stock_maintenance_event(&start,admitted)==0);allow=false;
  fake::Event probe{button,7,reinterpret_cast<void*>(8)};
  assert(stock_maintenance_event(&probe,admitted)==3&&calls==2); // review only; no preparation
  for(unsigned id=1;id<8;++id){fake::Event e{button,7,reinterpret_cast<void*>(std::uintptr_t(id))};assert(stock_maintenance_event(&e,admitted)==0);}
  for(auto*n:{button,page}){n->state|=128;assert(stock_maintenance_event(&start,admitted)==1);assert(stock_maintenance_event(&probe,admitted)==1);assert(calls==2);n->state&=~128U;}
  page->flags|=1;assert(stock_maintenance_event(&probe,admitted)==1);
  fake::del(page);assert(stock_maintenance_event(&probe,admitted)==1&&calls==2);
  assert(stock_maintenance_event(nullptr,admitted)==1);
 }
 {
  wmp_openace::UiChannel ch;Runtime maintenance(http,port,ch);
  auto ready=data;ready["fresh"]=true;ready["owner"]="standalone";ready["job"]={{"state","idle"}};
  for(auto key:{"filament_operation","toolhead_operation","operation"})ready.erase(key);
  RuntimeReceiptTest::adoption_status(maintenance,ready,Json::object(),port.now);
  assert(maintenance.stock_maintenance_allowed());
  // UI drafts and terminal results do not reserve the printer. A genuinely
  // queued physical request still does, before any backend receipt arrives.
  {
   auto draft_status=ready;draft_status["nozzle_settings"]={{"h0",{{"material","Hardened steel"},{"diameter",0.4}}}};
   draft_status["nozzle_revision"]=std::string(64,'a');draft_status["capabilities"]["save_nozzle"]=true;
   auto*page=fake::make(fake::screen);page->w=670;page->h=340;
   RuntimeReceiptTest::draft_nozzle(maintenance,page,draft_status);
   assert(maintenance.active()&&maintenance.stock_maintenance_allowed());
   RuntimeReceiptTest::close_nozzle(maintenance);
   RuntimeReceiptTest::terminal_cancel(maintenance,page);
   assert(maintenance.active()&&maintenance.stock_maintenance_allowed());
   RuntimeReceiptTest::close_cancel(maintenance);fake::del(page);
  }
  // Metadata receipts never own the machine, regardless of their lifecycle.
  for(const auto*owner:{"standalone","openace"})for(const auto*action:{"save_identity","save_unit","save_nozzle","profile_import"})for(const auto*state:{"pending","unknown","failed","complete"}){
   auto current=ready;current["owner"]=owner;current["session"]="editor-test";
   RuntimeReceiptTest::pending_edit(maintenance,current,action);
   RuntimeReceiptTest::edit_state(maintenance,state);
   current["operation"]={{"action",action},{"state",state}};
   RuntimeReceiptTest::adoption_status(maintenance,current,Json::object(),port.now);
   assert(maintenance.stock_maintenance_allowed());
   current["calibration_active"]=true;
   RuntimeReceiptTest::adoption_status(maintenance,current,Json::object(),port.now);
   assert(!maintenance.stock_maintenance_allowed());
  }
  // Release the synthetic receipt before the unrelated admission cases.
  auto next=ready;next["session"]="next-session";
  RuntimeReceiptTest::adoption_status(maintenance,next,Json::object(),port.now);
  RuntimeReceiptTest::update_identity(maintenance);
  // Factory-reset report: standby, completed dock/unload, no calibration latch.
  Json reported={{"webhooks",{{"state","ready"}}},{"print_stats",{{"state","standby"}}},
   {"pause_resume",{{"is_paused",false}}},
   {"wm_material",{{"available",true},{"session_id",std::string(32,'a')},
    {"afc_metadata",{{"owner","standalone"}}},
    {"toolhead_operation",{{"state","complete"},{"action","dock"},{"phase","verifying"}}},
    {"filament_operation",{{"state","complete"},{"action","unload"},{"phase","finishing"}}}}},
   {"wmp_recovery",{{"z_reference_valid",false},{"homing",false},
    {"calibration_failed",""},{"calibration_active",false}}}};
  reported["wmp_recovery"]["calibration_session"]=std::string(32,'b');
  reported["wmp_recovery"]["probe_editor"]={{"protocol",1},{"session",std::string(32,'b')},
   {"request",""},{"state","idle"},{"error",""},{"sequence",-1},
   {"stop_requested",false},{"stop_protocol",1},{"action_refused",false},
   {"save_review_required",false},{"save_review_protocol",2},{"save_review_sequence",0},
   {"save_retain_protocol",1},{"save_review_confirmable",false},{"binding_valid",true},{"z_position",nullptr}};
  // Persisted review is editor state, not execution or a global machine hold.
  for(const auto*state:{"save_review","saved","unknown"}){
   auto review=reported;review["wmp_recovery"]["probe_editor"]["state"]=state;
   review["wmp_recovery"]["probe_editor"]["save_review_required"]=true;
   const auto projected_review=project(review,Json::object(),false,"review-only");
   RuntimeReceiptTest::adoption_status(maintenance,projected_review,Json::object(),port.now);
   assert(maintenance.stock_maintenance_allowed());
   ProbeEditorFlow editor;assert(editor.begin(projected_review,std::string(32,'c'),true).empty());
   review["wmp_recovery"]["calibration_active"]=true;
   RuntimeReceiptTest::adoption_status(maintenance,project(review,Json::object(),false,"running"),Json::object(),port.now);
   assert(!maintenance.stock_maintenance_allowed());
  }
  const auto projected=project(reported,Json::object(),false,"maintenance-report");
  ProbeEditorFlow reported_probe;
  assert(!reported_probe.begin(projected,std::string(32,'c'),true).empty());
  RuntimeReceiptTest::adoption_status(maintenance,projected,Json::object(),port.now);
  assert(maintenance.stock_maintenance_allowed()&&maintenance.stock_maintenance_reason().empty());
  auto review=projected;review["probe_editor"]["state"]="save_review";review["probe_editor"]["save_review_required"]=true;
  review["calibration_failed"]="Previous attempt failed";review["calibration_active"]=false;
  RuntimeReceiptTest::adoption_status(maintenance,review,Json::object(),port.now);assert(maintenance.stock_maintenance_allowed());
  review["calibration_active"]=true;RuntimeReceiptTest::adoption_status(maintenance,review,Json::object(),port.now);assert(!maintenance.stock_maintenance_allowed());
  RuntimeReceiptTest::adoption_status(maintenance,ready,Json::object(),port.now-3000);
  assert(maintenance.stock_maintenance_reason().find("stale")!=std::string::npos);
  maintenance.request_maintenance_refusal();
  // Capture the reason at rejection, even if the next poll is healthy.
  RuntimeReceiptTest::adoption_status(maintenance,ready,Json::object(),port.now);
  maintenance.gui_step();assert(std::any_of(fake::nodes.begin(),fake::nodes.end(),[](const std::unique_ptr<fake::Node>&node){return node->live&&node->text=="Printer status is unavailable or stale. Wait for the printer to reconnect.";}));
  RuntimeReceiptTest::close_maintenance_notice(maintenance);
  for(const auto&failure:{Json{{"calibration_failed","PID failed"}},Json{{"calibration_active",true}}}){
   auto state=ready;state.update(failure);RuntimeReceiptTest::adoption_status(maintenance,state,Json::object(),port.now);assert(maintenance.stock_maintenance_allowed()==!failure.value("calibration_active",false));}
  for(auto job:{"printing","paused","unknown"}){auto state=ready;state["job"]["state"]=job;
   RuntimeReceiptTest::adoption_status(maintenance,state,Json::object(),port.now);assert(!maintenance.stock_maintenance_allowed());}
  RuntimeReceiptTest::adoption_status(maintenance,ready,Json::object(),port.now-3000);assert(!maintenance.stock_maintenance_allowed());
  for(auto key:{"filament_operation","toolhead_operation","operation"})for(auto status:{"pending","running","unknown","failed"}){
   auto state=ready;state[key]={{"state",status}};RuntimeReceiptTest::adoption_status(maintenance,state,Json::object(),port.now);assert(maintenance.stock_maintenance_allowed()==(std::string(status)=="unknown"||std::string(status)=="failed"));}
  // A terminal pre-start refusal is not a machine hold. Independent physical
  // faults and pause state still apply to the same normalized receipt.
  {auto state=ready;state["operation"]={{"action","start_print"},{"state","refused"},{"message","Print was not started; settings may have changed."}};
   RuntimeReceiptTest::adoption_status(maintenance,state,Json::object(),port.now);assert(maintenance.stock_maintenance_allowed());
   state["job"]["state"]="paused";RuntimeReceiptTest::adoption_status(maintenance,state,Json::object(),port.now);assert(!maintenance.stock_maintenance_allowed());
   state["job"]["state"]="idle";state["toolhead_operation"]={{"state","failed"}};
   RuntimeReceiptTest::adoption_status(maintenance,state,Json::object(),port.now);assert(maintenance.stock_maintenance_allowed());}
  // Exercise the real Runtime admission through all factory ingress guards,
  // including the password-success sender that bypasses the event callback.
  auto*page=fake::make(fake::screen);auto*button=fake::make(page);
  auto admission=[&]{return maintenance.stock_maintenance_allowed();};
  unsigned notices=0;
  for(bool held:{true,false}){
   auto snapshot=ready;snapshot["managed_operation_hold"]=held;
   RuntimeReceiptTest::adoption_status(maintenance,snapshot,Json::object(),port.now);
   for(unsigned id:{8U,9U,10U,13U,14U}){
    fake::Event event{button,7,reinterpret_cast<void*>(std::uintptr_t(id))};
    assert(stock_factory_probe_event(&event,admission)==(held?2:0));
   }
   for(unsigned id:{6U,7U,9U}){
    fake::Event event{button,7,reinterpret_cast<void*>(std::uintptr_t(id))};
    assert(stock_knife_event(&event,admission)==(held?2:0));
   }
   assert(refuse_factory_confirmation(0x4c4160,admission,[&]{++notices;})==held);
   // Probe opens read-only review; navigation does not become machine work.
   fake::Event probe{button,7,reinterpret_cast<void*>(12)};
   assert(stock_factory_probe_event(&probe,admission)==3);
  }
  assert(notices==1);fake::del(page);
  ready["owner"]="openace";RuntimeReceiptTest::adoption_status(maintenance,ready,Json::object(),port.now);assert(maintenance.stock_maintenance_allowed());
  // Exercise producer status -> projection -> the real maintenance guard.
  for(const auto&operation:Json::array({nullptr,"load h0 from ace0:0"})){
   auto owner=http.ace;owner["operation"]=operation;owner["job"]={{"state","idle"}};
   auto state=project(Json{{"webhooks",{{"state","ready"}}},{"print_stats",{{"state","standby"}}}},owner,true,"unused");
   RuntimeReceiptTest::adoption_status(maintenance,state,Json::object(),port.now);
   assert(maintenance.stock_maintenance_allowed()==operation.is_null());
  }
  ready["owner"]="unknown";RuntimeReceiptTest::adoption_status(maintenance,ready,Json::object(),port.now);assert(!maintenance.stock_maintenance_allowed());
 }
 // Every legacy Nozzle Flow service click is consumed before vendor commands.
 {
  assert(stock_filament_service_page("nozzle_flow_page"));
  assert(!stock_filament_service_page(nullptr)&&!stock_filament_service_page("nozzle_setting_page")&&!stock_filament_service_page("auto_check_prepare_page"));
  auto*page=fake::make(fake::screen);auto*button=fake::make(page);
  unsigned calls=0,head=99;bool load=false;
  auto open=[&](unsigned h,bool l){++calls;head=h;load=l;};
  for(unsigned id=1;id<=8;++id){fake::Event e{button,7,reinterpret_cast<void*>(std::uintptr_t(id))};assert(stock_service_event(&e,open));assert(calls==id&&head==(id-1)%4&&load==(id<=4));}
  fake::Event back{button,7,nullptr};assert(!stock_service_event(&back,open)&&calls==8);
  fake::Event disabled{button,7,reinterpret_cast<void*>(1)};
  for(auto*n:{button,page}){n->state|=128;assert(stock_service_event(&disabled,open)&&calls==8);assert(stock_service_event(&back,open));n->state&=~128U;}
  fake::Event invalid{button,7,reinterpret_cast<void*>(9)};assert(stock_service_event(&invalid,open)&&calls==8);
  fake::Event nonclick{button,1,reinterpret_cast<void*>(1)};assert(stock_service_event(&nonclick,open)&&calls==8);
  page->flags|=1;fake::Event hidden{button,7,reinterpret_cast<void*>(1)};assert(stock_service_event(&hidden,open)&&calls==8);assert(stock_service_event(&back,open));
  fake::del(page);assert(stock_service_event(&hidden,open)&&calls==8);
 }
 // Probe editor updates retained widgets and only forwards explicit enabled taps.
 {
  StockProbeEditor view;auto*page=fake::make(fake::screen);unsigned closes=0;
  std::vector<std::string> actions;
  view.close=[&]{++closes;};view.submit=[&](const std::string&a,const std::string&z){actions.push_back(a+":"+z);};view.created(page);
  auto text=[&](const std::string&value){for(auto&n:fake::nodes)if(n->live&&n->text==value)for(auto*p=n->parent;p;p=p->parent)if(p==page)return n.get();return static_cast<fake::Node*>(nullptr);};
  Json state={{"fresh",true},{"invalidated",false},{"editor",{{"available",true},{"state","editing"},{"z_position",1.5}}},
              {"actions",{{"JOG",true},{"ACCEPT",true},{"ABORT",true},{"SAVE",false},{"DISCARD",false}}}};
  view.update(state);auto count=fake::nodes.size();auto*jog=text("-0.1")->parent;
  assert(text("Probe calibration")->parent->background_opacity==255);
  {auto*panel=text("Probe calibration")->parent;assert(panel->x==90&&panel->y==110&&panel->w==695&&panel->h==357);} // the tab pane
  // Every action is a finger-sized target; the header actions take the
  // ActionBar default size on their own row below the title and fit the pane.
  for(const auto*name:{"CLOSE","ABORT","ACCEPT","DISCARD","SAVE","PAPER GUIDE","+1","+0.1","+0.005","-1","-0.01","-0.005"})
   assert(text(name)->parent->h>=lv::theme::min_touch);
  {auto*title=text("Probe calibration");int left=695;
   for(const auto*name:{"CLOSE","ABORT","ACCEPT","DISCARD","SAVE"}){
    auto*b=text(name)->parent;
    assert(b->y==StockProbeEditor::header_y&&b->w==ActionBar::default_width&&b->h==ActionBar::default_height);
    assert(b->x>=0&&b->x+b->w<=695&&title->y+title->h<=b->y&&b->y+b->h<=StockProbeEditor::rule_y);left=std::min(left,b->x);
   }
   assert(left>=8&&title->x+title->w<=695);
   auto*guide_button=text("PAPER GUIDE")->parent;
   assert(guide_button->y==StockProbeEditor::body_y&&guide_button->x+guide_button->w<=695);
   auto*raise=text("+1")->parent,*lower=text("-1")->parent,*body=text("Paper")->parent->parent;
   assert(body->y==StockProbeEditor::body_y&&body->y+body->h<=raise->y&&raise->y+raise->h<lower->y&&lower->y+lower->h<=357);
   auto*paper=text("Paper")->parent;assert(paper->y+paper->h<=body->h);}
  // Header and jog rows are ActionBars: unavailable actions are disabled and muted.
  assert((text("SAVE")->parent->state&128)&&text("SAVE")->text_color==lv::theme::muted&&text("SAVE")->font_address==MyriadPro_Bold_20);
  assert(!(text("ACCEPT")->parent->state&128)&&text("ACCEPT")->text_color==lv::theme::text&&!(jog->state&128)&&jog->w>=lv::theme::min_touch);
  view.update(state);state["editor"]["z_position"]=1.4;view.update(state);
  state["editor"]["z_position"]=4.5018749949008825;view.update(state);
  assert(text("Adjust Z until paper drags lightly, then ACCEPT.\nZ: 4.502 mm"));
  assert(!text("1. Prepare")&&!text("Status: editing"));
  assert(fake::nodes.size()==count&&text("-0.1")->parent==jog&&actions.empty());
  auto*guide=text("PAPER GUIDE")->parent;
  auto*diagram=text("Paper")->parent;
  assert(diagram->flags&1);
  fake::send(guide,7);assert(text("HIDE GUIDE")&&!(diagram->flags&1)&&actions.empty());
  fake::send(guide,7);assert(text("PAPER GUIDE")&&(diagram->flags&1)&&actions.empty());
  fake::send(jog,7);assert(actions==std::vector<std::string>{"JOG:-0.1"});
  fake::send(text("SAVE")->parent,7);assert(actions.size()==1);
  page->flags|=1;fake::send(jog,7);assert(actions.size()==1);page->flags&=~1U;
  state["fresh"]=false;view.update(state);fake::send(jog,7);assert(actions.size()==1);

  fake::send(text("CLOSE")->parent,7);assert(closes==1);
  state["fresh"]=true;state["actions"]["JOG"]=false;state["actions"]["ACCEPT"]=false;
  state["actions"]["SAVE"]=true;state["editor"]["state"]="accepted";view.update(state);
  fake::send(jog,7);fake::send(text("SAVE")->parent,7);assert(actions.back()=="SAVE:"&&actions.size()==2);
  state["invalidated"]=true;view.update(state);fake::send(text("SAVE")->parent,7);assert(actions.size()==2);
  state["invalidated"]=false;state["editor"]["state"]="preparing";state["actions"]={{"STOP",true}};view.update(state);
  fake::send(text("STOP")->parent,7);assert(actions.back()=="STOP:"&&actions.size()==3);
  state["actions"]["STOP"]=false;view.update(state);fake::send(text("STOP")->parent,7);assert(actions.size()==3);
  state["editor"]["state"]="accepted";state["actions"]={{"KEEP",true}};
  state["editor"]["config_conflict"]={{"accepted_offset","1.5"},{"current_offset","2.0"},{"review",std::string(64,'d')}};
  view.update(state);assert(fake::nodes.size()==count&&text("KEEP")&&!text("DISCARD"));
  fake::send(text("KEEP")->parent,7);assert(actions.back()=="KEEP:"+std::string(64,'d')&&actions.size()==4);
  state["fresh"]=false;view.update(state);fake::send(text("KEEP")->parent,7);assert(actions.size()==4);
  state["fresh"]=true;state["invalidated"]=true;state["editor"].erase("config_conflict");
  state["editor"]["state"]="save_review";state["editor"]["save_review_required"]=true;
  state["editor"]["save_review"]={{"token",std::string(64,'e')},{"offset","1.5"},{"configuration_matches",true}};
  state["actions"]={{"START",true},{"REVIEW",true},{"ACK",false}};view.update(state);
  assert(fake::nodes.size()==count&&text("START")&&!text("REVIEW")&&text("CONFIRM"));
  assert(jog->flags&1); // Review uses the full body, not disabled jog rows.
  fake::Node*review_body=nullptr;
  for(auto&n:fake::nodes)if(n->live&&n->text.find("Recorded offset: 1.5 mm")!=std::string::npos)review_body=n.get();
  assert(review_body&&review_body->parent->flags&16&&review_body->parent->dir==12);
  assert(review_body->parent->y==StockProbeEditor::body_y&&review_body->parent->h==357-StockProbeEditor::body_y-12); // the tab pane's height

  review_body->parent->scroll=73;state["editor"]["error"]=std::string(512,'x');view.update(state);
  assert(review_body->parent->scroll==73&&fake::nodes.size()==count);

  fake::send(text("CONFIRM")->parent,7);assert(actions.size()==4);
  state["invalidated"]=false;state["actions"]["ACK"]=true;view.update(state);
  fake::send(text("CONFIRM")->parent,7);assert(actions.back()=="ACK:"+std::string(64,'e')&&actions.size()==5);
  state["editor"]["save_retain_protocol"]=1;
  state["editor"]["save_review"]["configuration_matches"]=false;
  state["editor"]["save_review"]["retainable"]=true;
  state["editor"]["save_review"]["loaded_offset"]="2.0";
  state["editor"]["save_review"]["differences"]=Json::array({{{"section","probe"},{"key","z_offset"},{"recorded","1.5"},{"disk","2.0"},{"loaded","2.0"}}});
  state["editor"]["save_review"]["difference_count"]=3;
  state["actions"]={{"REVIEW",true},{"RETAIN",true}};view.update(state);
  assert(review_body->text.find("Current offset: 2.0 mm")!=std::string::npos);
  assert(review_body->text.find("Settings that differ: 3")!=std::string::npos);
  assert(text("KEEP")&&!text("CONFIRM")&&fake::nodes.size()==count);
  fake::send(text("KEEP")->parent,7);assert(actions.back()=="RETAIN:"+std::string(64,'e')&&actions.size()==6);
  fake::del(page);view.update(state);fake::send(jog,7);assert(actions.size()==6);
 }
 // Opening/reopening the managed panel never starts preparation; START is explicit.
 {
  StockProbeEditor view;auto*page=fake::make(fake::screen);unsigned starts=0;
  view.close=[&]{view.dismiss();};view.submit=[&](const std::string&a,const std::string&){assert(a=="START");++starts;};
  auto text=[&](const std::string&value){for(auto&n:fake::nodes)if(n->live&&n->text==value)for(auto*p=n->parent;p;p=p->parent)if(p==page)return n.get();return static_cast<fake::Node*>(nullptr);};
  Json state={{"fresh",true},{"invalidated",false},{"editor",{{"available",true},{"state","idle"}}},{"actions",{{"START",true}}}};
  view.created(page);view.update(state);assert(starts==0&&text("START"));
  fake::send(text("START")->parent,7);assert(starts==1);
  state["editor"]["state"]="preparing";state["actions"]={{"STOP",true}};view.update(state);
  fake::send(text("CLOSE")->parent,7);view.update(state);assert(!text("Probe calibration")&&starts==1);
  view.created(page);view.update(state);assert(text("STOP")&&!text("START")&&starts==1);
  state["editor"]["state"]="aborted";state["actions"]={{"START",true}};view.update(state);
  assert(text("START")&&starts==1);fake::del(page);
 }
 // Paper Z: Re-probe sends one command per tap and waits for its receipt; the
 // gap above measured contact follows contact_gap; a refused jog shows Klipper's error once.
 {
  struct ProbeHttp:wmp_openace::HttpPort{
   std::mutex m;std::vector<std::string> scripts;
   std::string get(const std::string&)override{assert(false);return {};}
   std::string post(const std::string&path,const std::string&body)override{
    assert(path=="/printer/gcode/script");std::lock_guard<std::mutex>lock(m);
    scripts.push_back(Json::parse(body).at("script").get<std::string>());return R"({"result":"ok"})";
   }
   std::vector<std::string> sent(){std::lock_guard<std::mutex>lock(m);return scripts;}
  } http,stop;
  ProbeEditorWorker worker(http,&stop);
  StockProbeEditor view;auto*page=fake::make(fake::screen);
  const auto settle=[&]{const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(3);
   while(worker.result()["delivery_pending"].get<bool>()&&std::chrono::steady_clock::now()<end)std::this_thread::yield();
   assert(worker.result()["delivery_pending"]==false);};
  view.submit=[&](const std::string&a,const std::string&z){worker.act(a,z);settle();view.update(worker.result());};
  view.created(page);
  auto text=[&](const std::string&value){for(auto&n:fake::nodes)if(n->live&&n->text==value)for(auto*p=n->parent;p;p=p->parent)if(p==page)return n.get();return static_cast<fake::Node*>(nullptr);};
  auto occurrences=[&](const std::string&part){std::size_t found=0;
   for(auto&n:fake::nodes){
    bool shown=false;for(auto*p=n->parent;n->live&&p&&!shown;p=p->parent)shown=p==page;
    if(shown)for(auto at=n->text.find(part);at!=std::string::npos;at=n->text.find(part,at+1))++found;
   }
   return found;};
  const std::string session(32,'a'),request(32,'b'),token(32,'c'),next(32,'d');
  Json raw={{"protocol",1},{"session",session},{"request",""},{"state","idle"},{"error",""},{"sequence",-1},
            {"binding_valid",true},{"stop_protocol",1},{"reprobe_protocol",1},{"z_position",nullptr}};
  auto feed=[&]{
   const Json d={{"fresh",true},{"owner","standalone"},{"calibration_session",session},{"command_generation",0},
                 {"probe_editor",probe_editor_status(raw,session,true)}};
   worker.observe(d);view.update(worker.result());};
  feed();assert(worker.begin(request,true));settle();assert(http.sent().size()==1);
  raw["request"]=request;raw["sequence"]=0;raw["state"]="editing";raw["token"]=token;raw["receipt_state"]="editing";
  raw["z_position"]=0.245;raw["contact_gap"]=0.145;feed();
  assert(occurrences("Gap above contact: 0.145 mm")==1&&text("RE-PROBE")&&!text("DISCARD"));
  assert(text("RE-PROBE")->parent->y==StockProbeEditor::header_y&&text("RE-PROBE")->parent->h==ActionBar::default_height&&text("RE-PROBE")->parent->w==ActionBar::default_width);
  raw["z_position"]=0.195;raw["contact_gap"]=0.095;feed();
  assert(occurrences("Gap above contact: 0.095 mm")==1&&occurrences("Gap above contact")==1);
  auto*reprobe=text("RE-PROBE")->parent;
  fake::send(reprobe,7);auto sent=http.sent();
  assert(sent.size()==2&&sent.back().find("SEQ=1 ACTION=REPROBE TOKEN="+token)!=std::string::npos);
  fake::send(reprobe,7);assert(http.sent().size()==2); // no receipt yet: the second tap sends nothing
  raw["sequence"]=1;raw["state"]="aborting";feed();fake::send(reprobe,7);assert(http.sent().size()==2);
  raw["state"]="preparing";raw.erase("token");raw.erase("receipt_state");raw["z_position"]=nullptr;raw.erase("contact_gap");feed();
  assert(occurrences("Gap above contact")==0&&text("STOP")&&!text("RE-PROBE"));
  assert(worker.result()["actions"]["STOP"]==true&&worker.result()["actions"]["REPROBE"]==false);
  raw["state"]="editing";raw["token"]=next;raw["receipt_state"]="editing";raw["z_position"]=1.0;raw["contact_gap"]=nullptr;feed();
  assert(worker.result()["pending"]==false&&occurrences("Gap above contact")==0&&text("RE-PROBE"));
  auto*jog=text("-1")->parent;fake::send(jog,7);sent=http.sent();
  assert(sent.size()==3&&sent.back().find("SEQ=2 ACTION=JOG TOKEN="+next+" Z=-1")!=std::string::npos);
  fake::send(text("RE-PROBE")->parent,7);assert(http.sent().size()==3); // disabled while the jog is pending
  raw["state"]="jogging";feed();assert(!text("RE-PROBE"));fake::send(reprobe,7);assert(http.sent().size()==3);
  const std::string refused="This move would go past measured contact. Use a smaller step or re-probe.";
  raw["state"]="editing";raw["sequence"]=2;raw["action_refused"]=true;raw["error"]=refused;raw["contact_gap"]=0.5;feed();
  assert(occurrences(refused)==1&&occurrences("Gap above contact: 0.500 mm")==1);
  fake::send(text("RE-PROBE")->parent,7);sent=http.sent();
  assert(sent.size()==4&&sent.back().find("SEQ=3 ACTION=REPROBE TOKEN="+next)!=std::string::npos);
  // Without reprobe_protocol the slot stays a disabled DISCARD.
  raw["sequence"]=3;raw["action_refused"]=false;raw["error"]="";raw.erase("reprobe_protocol");feed();
  assert(text("DISCARD")&&!text("RE-PROBE")&&worker.result()["actions"]["REPROBE"]==false);
  fake::send(text("DISCARD")->parent,7);assert(http.sent().size()==4&&stop.sent().empty());
  fake::del(page);
 }
 // Identification stages retain nodes, use the agreed colors and block stale taps.
 {
  StockIdentification view;auto*page=fake::make(fake::screen);unsigned submits=0,backs=0;
  page->y=55;page->h=425; // The stock page below the status bar.
  view.submit=[&]{++submits;};view.back=[&]{++backs;};view.created(page);
  auto text=[&](const std::string&value){for(auto&n:fake::nodes)if(n->live&&n->text==value)for(auto*p=n->parent;p;p=p->parent)if(p==page)return n.get();return static_cast<fake::Node*>(nullptr);};
  Json state={{"fresh",true},{"identification",{{"steps",Json::array({{{"label","Prepare printer"},{"state","complete"}},{{"label","Identify Head 1"},{"state","active"}},{{"label","Dock head"},{"state","pending"}}})}}}};
  view.update(state,"Identifying heads",false,false);
  assert(!text("1. Prepare printer"));
  assert(text("Identify Head 1")->text_color==0xffd24b00U);
  assert(!text("3. Dock head")&&!text("Dock head"));
  assert(text("Extruder Setup")->parent->background_opacity==255);
  assert(text("Extruder Setup")->parent->y==55&&text("Extruder Setup")->parent->background_color==0xff3c3f41U);
  assert(text("START")->text_color==lv::theme::muted&&(text("START")->parent->state&128)&&text("BACK")->text_color==lv::theme::text);
  auto count=fake::nodes.size();view.update(state,"Identifying heads",false,false);assert(fake::nodes.size()==count);
  fake::send(text("START")->parent,7);assert(submits==0);
  view.update(state,"Complete",true,true);fake::send(text("RESTART")->parent,7);assert(submits==1);
  page->flags|=1;fake::send(text("RESTART")->parent,7);assert(submits==1);page->flags&=~1U;
  state["fresh"]=false;view.update(state,"Status unavailable",false,false);
  assert(text("Identify Head 1")->text_color==lv::theme::text);
  fake::send(text("START")->parent,7);assert(submits==1);
  fake::send(text("BACK")->parent,7);assert(backs==1);
  view.update(state,"Awaiting restart",false,false,false);assert(text("BACK")->parent->flags&1);
  fake::send(text("BACK")->parent,7);assert(backs==1);
  StockIdentificationFlow external;
  state["fresh"]=true;state["owner"]="standalone";state["calibration_session"]="other-session";
  state["identification"]["state"]="running";state["identification"]["protocol"]=2;
  view.update(state,external.message(state),external.can_start(state,true),false,!external.blocks_navigation(state));
  assert(!(text("BACK")->parent->flags&1));fake::send(text("BACK")->parent,7);assert(backs==2);
  fake::send(text("START")->parent,7);assert(submits==1);
  view.update(state,"Identifying heads",true,false,false,true);
  assert(text("CANCEL")&&(text("BACK")->parent->flags&1));
  fake::send(text("CANCEL")->parent,7);assert(submits==2);
  view.update(state,"Cancellation requested",false,false,false,true);
  fake::send(text("CANCEL")->parent,7);assert(submits==2);
  fake::del(page);view.update(state,"Unavailable",false,false);
 }
 // Identification Start and Cancel share status, with independent delivery.
 {
  struct IdentificationCancelHttp:Http{
   std::atomic<unsigned>calls{0};Json binding;
   std::string post(const std::string&path,const std::string&body)override{
    assert(path=="/printer/wmp/identification/cancel");binding=Json::parse(body);calls.fetch_add(1);
    return R"({"result":{"state":"requested"}})"; // Nothing is echoed.
   }
  } cancel;
  Http wire;Port clock;wmp_openace::UiChannel channel;Runtime runtime(wire,clock,channel);
  runtime.enable_calibration_cancel(cancel);
  auto ready=data;ready["fresh"]=true;ready["owner"]="standalone";ready["job"]={{"state","idle"}};
  ready["calibration_active"]=false;ready["calibration_failed"]="";ready["calibration_session"]=std::string(32,'a');
  ready["identification"]={{"protocol",2},{"cancel_protocol",1},{"state","idle"}};
  for(auto key:{"filament_operation","toolhead_operation","operation"})ready.erase(key);
  RuntimeReceiptTest::adoption_status(runtime,ready,Json::object(),clock.now);
  std::vector<std::string>commands;runtime.set_calibration_sender([&](const std::string&command){commands.push_back(command);return true;});
  auto*page=fake::make(fake::screen);runtime.stock_identification_created(page);
  auto text=[&](const std::string&value){for(auto&n:fake::nodes)if(n->live&&n->text==value)for(auto*p=n->parent;p;p=p->parent)if(p==page)return n.get();return static_cast<fake::Node*>(nullptr);};
  fake::send(text("START")->parent,7);assert(commands.size()==1&&commands[0].find("_WMP_IDENTIFY_HEADS SESSION=")==0);
  assert(text("CANCEL")&&runtime.identification_blocks_navigation());
  fake::send(text("CANCEL")->parent,7);fake::send(text("CANCEL")->parent,7);
  test_wait([&]{return cancel.calls.load()!=0;});
  assert(cancel.calls.load()==1&&commands.size()==1&&cancel.binding==Json::object());
  const auto identify_request=commands[0].substr(commands[0].find(" REQUEST=")+9);
  auto op=ready["identification"];op["state"]="cancelled";
  op["request_result"]={{"session",ready["calibration_session"]},{"request",identify_request},{"state","cancelled"},{"error","Identification cancelled; mapping unchanged"}};
  ready["identification"]=op;RuntimeReceiptTest::adoption_status(runtime,ready,Json::object(),clock.now);
  runtime.update_identification();assert(!runtime.identification_blocks_navigation()&&text("START"));
  assert(text("Identification cancelled; mapping unchanged")&&text("DONE"));fake::del(page);
 }
}

static void guide_calibration_tests(Json&data){
 // Guide selections enter the exact same admitted Maintenance worker. The
 // old four guide issuers cannot send commands or intermediate SAVE_CONFIG.
 for(unsigned mask=1;mask<16;++mask){
  struct GuideCancel:Http{std::atomic<unsigned>calls{0};Json sent;
   std::string post(const std::string&path,const std::string&body)override{
    assert(path=="/printer/wmp/calibration/cancel");sent=Json::parse(body);
    calls.fetch_add(1);return R"({"result":{"state":"requested"}})";
   }} cancel;
  Http wire;Port clock;wmp_openace::UiChannel ch;Runtime guide(wire,clock,ch);
  if(mask==1)guide.enable_calibration_cancel(cancel);
  auto ready=data;ready["fresh"]=true;ready["owner"]="standalone";ready["job"]={{"state","idle"}};
  ready["calibration_session"]=std::string(32,'a');ready["calibration_failed"]="";ready["calibration_active"]=false;
  ready["calibration_attempt_protocol"]=1;ready["calibration_cancel_protocol"]=2;ready["calibration_attempt"]=Json::object();
  for(auto key:{"filament_operation","toolhead_operation","operation"})ready.erase(key);
  RuntimeReceiptTest::adoption_status(guide,ready,Json::object(),clock.now);
  for(unsigned i=0;i<4;++i)fake::guide_selected[i]=(mask>>i)&1;
  fake::vendor_rapid_mode=1;fake::vendor_heads=4;std::string destination;
  fake::Node*progress=nullptr;
  guide.set_stock_navigation([&](const char*name){destination=name;if(destination=="auto_checking_page"){
   guide.stock_calibration_enqueued();if(mask==1){progress=fake::make(fake::screen);guide.stock_calibration_created(progress);}
  }});
  auto*button=fake::make(fake::screen);fake::Event click{button,7,reinterpret_cast<void*>(1)};
  wmp_openace::runtime.store(&guide);wmp_openace::unified_guide_calibration_event(&click);wmp_openace::runtime.store(nullptr);
  assert(destination=="auto_checking_page"&&guide.stock_calibration_reserved()&&guide.onboarding_active());
  const auto selection=GuideCalibrationSelection::read();assert(fake::vendor_calibration_status==selection.initial_status());
  for(unsigned i=0;i<4;++i)assert(fake::vendor_selected[i]==fake::guide_selected[i]);
  const auto request=RuntimeReceiptTest::calibration_request(guide);
  guide.run_stock_calibration_worker([&]{
   auto command=guide.stock_calibration_command_for_worker(0x4b7828,"G29");
   assert(command.find("SESSION="+std::string(32,'a')+" REQUEST="+request+" SEQUENCE=0")!=std::string::npos&&command.find("TICKET")==std::string::npos);
   assert(guide.calibration_navigation("guide_filament_page")&&destination=="auto_checking_page");
   if(mask==1){
    fake::Node*button=nullptr;for(const auto&node:fake::nodes)if(node->live&&node->text=="CANCEL")for(auto*p=node->parent;p;p=p->parent)if(p==progress)button=node->parent;
    assert(button);fake::send(button,7);
    test_wait([&]{return cancel.calls.load()!=0;});
    assert(cancel.calls==1&&cancel.sent==Json({{"request",request}}));
    assert(guide.suppress_cancelled_calibration_send(0x4b7a6c));
   }
  });
  for(auto caller:calibration_senders)assert(guide.refuse_unbound_guide_calibration_send(caller)==stock_guide_calibration_sender(caller));
  assert(!guide.refuse_unbound_guide_calibration_send(0x12345));
  guide.leave_stock_calibration();assert(destination=="guide_calibration_page"&&guide.onboarding_active());
  fake::del(button);if(progress)fake::del(progress);
 }
 // Setup handoff and explicit Finish cannot bypass an unresolved owned
 // Cancel. Incomplete cleanup permits an explicit calibration retry, not Finish.
 {
  Http wire;Port clock;wmp_openace::UiChannel ch;Runtime setup(wire,clock,ch);
  auto ready=data;ready["fresh"]=true;ready["owner"]="standalone";ready["job"]={{"state","idle"}};
  const std::string session(32,'a'),request(32,'b');ready["calibration_session"]=session;ready["calibration_failed"]="";ready["calibration_active"]=false;
  for(auto key:{"filament_operation","toolhead_operation","operation"})ready.erase(key);
  RuntimeReceiptTest::adoption_status(setup,ready,Json::object(),clock.now);
  unsigned finished=0;setup.set_stock_navigation([](const char*){});setup.set_finish_onboarding([&]{++finished;return true;});setup.begin_onboarding();
  RuntimeReceiptTest::calibration_cancel_history(setup,session,request);
  assert(!setup.finish_onboarding()&&finished==0);
  assert(setup.calibration_navigation("guide_filament_page")&&!RuntimeReceiptTest::guide_handoff_pending(setup));
  ready["calibration_attempt"]={{"request",request},{"session",session},{"cancel_requested",true},{"cancel_cleanup",{{"state","incomplete"}}}};
  RuntimeReceiptTest::adoption_status(setup,ready,Json::object(),clock.now);
  assert(!setup.finish_onboarding()&&finished==0);
  assert(setup.calibration_navigation("guide_filament_page")&&!RuntimeReceiptTest::guide_handoff_pending(setup));
  ready["calibration_attempt"]["cancel_cleanup"]["state"]="complete";RuntimeReceiptTest::adoption_status(setup,ready,Json::object(),clock.now);
  assert(setup.finish_onboarding()&&finished==1);
 }
 // Stale/disabled controls, no selection and busy printers cannot enqueue a
 // guide run. The constructor failing to enqueue releases its reservation.
 {
  Http wire;Port clock;wmp_openace::UiChannel ch;Runtime guide(wire,clock,ch);
  auto ready=data;ready["fresh"]=true;ready["owner"]="standalone";ready["job"]={{"state","idle"}};
  ready["calibration_session"]=std::string(32,'a');ready["calibration_failed"]="";ready["calibration_active"]=false;
  ready["calibration_attempt_protocol"]=1;
  for(auto key:{"filament_operation","toolhead_operation","operation"})ready.erase(key);
  RuntimeReceiptTest::adoption_status(guide,ready,Json::object(),clock.now);unsigned navigations=0;
  guide.set_stock_navigation([&](const char*){++navigations;});
  for(auto&value:fake::guide_selected)value=0;
  assert(!guide.begin_guide_calibration(nullptr)&&navigations==0&&!guide.stock_calibration_reserved());
  fake::guide_selected[0]=2;assert(!guide.begin_guide_calibration(nullptr)&&navigations==0);
  fake::guide_selected[0]=1;
  auto*button=fake::make(fake::screen);fake::Event click{button,7,reinterpret_cast<void*>(1)};
  wmp_openace::runtime.store(&guide);
  button->flags|=1;wmp_openace::unified_guide_calibration_event(&click);button->flags&=~1U;
  button->state|=128;wmp_openace::unified_guide_calibration_event(&click);button->state&=~128U;
  click.data=reinterpret_cast<void*>(99);wmp_openace::unified_guide_calibration_event(&click);click.data=reinterpret_cast<void*>(1);
  assert(navigations==0);
  static unsigned toggles=0;const auto old_toggle=wmp_openace::original_guide_calibration_event.exchange(+[](void*){++toggles;});
  click.data=reinterpret_cast<void*>(2);wmp_openace::unified_guide_calibration_event(&click);
  assert(toggles==1&&navigations==0);click.data=reinterpret_cast<void*>(1);wmp_openace::original_guide_calibration_event.store(old_toggle);
  ready["job"]["state"]="printing";RuntimeReceiptTest::adoption_status(guide,ready,Json::object(),clock.now);
  wmp_openace::unified_guide_calibration_event(&click);assert(navigations==0);
  ready["job"]["state"]="idle";RuntimeReceiptTest::adoption_status(guide,ready,Json::object(),clock.now);
  wmp_openace::unified_guide_calibration_event(&click);assert(navigations==1&&!guide.stock_calibration_reserved());
  assert(guide.calibration_navigation("guide_calibrating_page")&&navigations==1);
  wmp_openace::runtime.store(nullptr);fake::del(button);
 }
 // Accurate guide offset calibration offers the same brush choice and
 // replays its guide START with the resulting binding, not a legacy worker.
 {
  ScrubRun t(data,0,{{1,0,0,1}},1);for(unsigned i=0;i<4;++i)fake::guide_selected[i]=i==0||i==3;
  fake::unbind(t.start,&wmp_openace::unified_maintenance_event);
  fake::bind(t.start,&wmp_openace::unified_guide_calibration_event,7,reinterpret_cast<void*>(1));
  t.r.set_stock_navigation([&](const char*name){assert(std::string(name)=="auto_checking_page");t.r.stock_calibration_enqueued();});
  fake::send(t.start,7);assert(t.state()==ScrubState::Prepare&&!t.r.stock_calibration_reserved());
  t.tap("CONFIRM");t.r.gui_step();assert(t.r.stock_calibration_reserved()&&t.state()==ScrubState::StockChecks&&!t.request().empty());
  t.run_worker();t.until([&]{return t.state()==ScrubState::ReturnPrompt;});
  RuntimeReceiptTest::scrub_shutdown(t.r);t.worker.join();assert(t.returned.load());
  for(const auto&command:ScrubRun::sent())assert(command.find("REQUEST="+t.request())!=std::string::npos);
 }
 // A stale or non-label Maintenance global cannot change another page.
 {
  StockCalibrationStatus view;auto*page=fake::make(fake::screen);auto*foreign=fake::make(fake::screen);
  auto*foreign_title=static_cast<fake::Node*>(fake::make_label(foreign));foreign_title->text="Other page";
  view.created(page,false,foreign_title);assert(foreign_title->text=="Other page");
  auto*card=fake::make(page);auto*title=static_cast<fake::Node*>(fake::make_label(card));title->text="Guide title";
  view.created(page,true,title);assert(title->text=="Guide title");
  auto*not_label=fake::make(card);not_label->text="Not a title";
  view.created(page,false,not_label);assert(not_label->text=="Not a title");
  fake::del(page);fake::del(foreign);
 }
 // Maintenance CANCEL stays in the header, retains its widget on status
 // refresh, and only reports DONE after this run's cleanup receipt.
 {
  StockCalibrationStatus view;auto*page=fake::make(fake::screen);unsigned cancels=0;
  auto*card=fake::make(page);card->x=90;card->y=55;card->w=695;card->h=357;
  auto*factory_title=static_cast<fake::Node*>(fake::make_label(card));factory_title->x=33;factory_title->y=12;
  factory_title->font_address=MyriadPro_Regular_16;
  auto*stock_ok=fake::make(card);
  const auto factory_nodes=fake::nodes.size();
  const std::string session(32,'a'),request(32,'b');view.created(page,false,factory_title);view.begin(session,request);view.cancel=[&]{++cancels;};
  assert(fake::nodes.size()==factory_nodes&&factory_title->text=="Calibration");
  assert(factory_title->w==515&&factory_title->h==20&&factory_title->label_long_mode==1);
  const auto title_layouts=card->layout_updates;
  Json state={{"fresh",true},{"calibration_session",session},{"calibration_failed",""},{"maintenance_cancel_available",true},
   {"maintenance_worker_returned",false},{"maintenance_cancel_request",request}};
  auto find=[&](const std::string&s){for(auto&n:fake::nodes)if(n->live&&n->text.find(s)==0)for(auto*p=n->parent;p;p=p->parent)if(p==page)return n.get();return static_cast<fake::Node*>(nullptr);};
  view.update(state);auto*button=find("CANCEL");assert(button&&button->parent->y==55);
  assert(button->parent->x==800-142&&button->parent->w==120&&button->parent->h==40&&button->parent->background_opacity==255);
  const auto count=fake::nodes.size();view.update(state);assert(fake::nodes.size()==count&&find("CANCEL")==button);
  assert(card->layout_updates==title_layouts&&factory_title->text=="Calibration");
  fake::send(button->parent,7);assert(cancels==1);
  state["maintenance_cancel_available"]=false;state["maintenance_cancel_requested"]=true;
  state["maintenance_cancel_message"]="Cancellation requested. Waiting for the printer to stop.";
  view.update(state);assert(!find("CANCEL")&&find("Cancellation requested.")&&!find("DONE"));
  Json attempt={{"protocol",1},{"session",session},{"request",request},{"state","failed"},{"error","Cancelled"},{"cancel_requested",true},
   {"cancel_cleanup",{{"state","complete"},{"offsets","restored"},{"park","parked"},{"error",""}}}};
  state["calibration_attempt"]=attempt;state["maintenance_worker_returned"]=true;view.update(state);
  assert(find("Calibration cancelled.")&&find("DONE"));
  assert(find("DONE")->parent->parent->parent==card&&!(factory_title->flags&1)&&(stock_ok->flags&1));
  {auto*done=find("DONE")->parent;assert(done->w==120&&done->h==40&&done->y==0&&done->x==done->parent->w-132);}
  unsigned result_labels=0;
  for(const auto&node:fake::nodes)
   if(node->live&&node->text.find("Calibration cancelled.")==0)++result_labels;
  assert(result_labels==1);
  for(const auto&location:std::vector<std::pair<std::string,std::string>>{
       {"between bed mesh points","Stopped between bed mesh points."},
       {"before bed mesh finalization","Stopped before saving the bed mesh."},
       {"during heater wait","Stopped while heating."},
       {"after verified tool pickup","Stopped after verified pickup."},
       {"during shaper calculations","Stopped while calculating input shaping."},
       {"after Y homing","Stopped after Y homing."},
       {"before tool-setter touch","Stopped before the next tool-setter touch."}}){
   state["calibration_attempt"]["cancel_phase"]=location.first;view.update(state);
   assert(find("Calibration cancelled.")->text.find(location.second)!=std::string::npos);
  }
  state["calibration_attempt"]["cancel_phase"]="before UNKNOWN_INTERNAL_COMMAND";view.update(state);
  assert(find("Calibration cancelled.")->text.find("UNKNOWN_INTERNAL_COMMAND")==std::string::npos);
  state["calibration_attempt"]["request"]=std::string(32,'c');view.update(state);
  assert(!find("Calibration cancelled."));
  state["calibration_attempt"]=attempt;view.update(state);
  assert(calibration_attempt_result(attempt)["cancel_cleanup"]["state"]=="complete");
  attempt["checkpoints"]=Json::array({
   {{"type","mesh"},{"state","saved"},{"sequence",0},{"sha256",std::string(64,'a')}},
   {{"type","vibration"},{"state","saved"},{"sequence",1},{"sha256",std::string(64,'b')}},
   {{"type","pid:extruder3"},{"state","saved"},{"sequence",2},{"sha256",std::string(64,'c')}}});
  auto projected=calibration_attempt_result(attempt);assert(projected["checkpoints"].size()==3);
  state["calibration_attempt"]=projected;view.update(state);
  assert(find("Calibration cancelled.")->text.find("Saved: bed mesh, vibration, Head 4 PID.")!=std::string::npos);
  assert(find("Calibration cancelled.")->text.find("Restart Klipper to apply saved settings.")!=std::string::npos);
  const auto saved_count=fake::nodes.size();view.update(state);view.update(state);assert(fake::nodes.size()==saved_count);
  for(const auto&bad:{Json(true),Json(1),Json("unknown"),Json::object()}){
   auto malformed=attempt;malformed["checkpoints"][0]["state"]=bad;
   assert(calibration_attempt_result(malformed)["checkpoints"].size()==2);
  }
  auto malformed=attempt;malformed["checkpoints"][0]["sha256"]="invalid";
  assert(calibration_attempt_result(malformed)["checkpoints"].size()==2);
  malformed["checkpoints"]=Json::array();for(int i=0;i<17;++i)malformed["checkpoints"].push_back(attempt["checkpoints"][0]);
  assert(!calibration_attempt_result(malformed).contains("checkpoints"));
  view.begin(session,std::string(32,'c'));state["calibration_attempt"]["request"]=std::string(32,'c');
  state["calibration_attempt"].erase("checkpoints");state["maintenance_cancel_request"]=std::string(32,'c');view.update(state);
  assert(find("Calibration cancelled.")->text.find("Saved:")==std::string::npos);
  for(const auto&bad:{Json(1),Json(true),Json("unknown"),Json::object()}){
   attempt["cancel_cleanup"]["state"]=bad;assert(!calibration_attempt_result(attempt).contains("cancel_cleanup"));
  }
  fake::del(page);
 }
 // Bed mesh: the stage completes, SAVE_CONFIG is sent, Klipper restarts with
 // its initial (empty) save receipt and the screen reconnects. The result reads
 // saved, with DONE as the only header action over the vendor card.
 {
  StockCalibrationStatus view;auto*page=fake::make(fake::screen);
  auto*card=fake::make(page);card->w=695;card->h=357;
  auto*factory_title=static_cast<fake::Node*>(fake::make_label(card));
  auto*stock_ok=fake::make(card);stock_ok->flags|=1|2; // btn_ok: created hidden, clickable
  const std::string session(32,'a'),next(32,'b'),request(32,'c');
  view.created(page,false,factory_title);view.begin(session,request);
  auto find=[&](const std::string&s){for(auto&n:fake::nodes)if(n->live&&n->text.find(s)==0)for(auto*p=n->parent;p;p=p->parent)if(p==page)return n.get();return static_cast<fake::Node*>(nullptr);};
  Json state={{"fresh",true},{"calibration_session",session},{"calibration_failed",""},{"maintenance_worker_returned",false},
   {"calibration_attempt",{{"protocol",1},{"session",session},{"request",request},{"state","complete"},{"error",""}}}};
  view.update(state);
  state["maintenance_save_requested"]=true;
  state["calibration_save_result"]={{"protocol",1},{"session",session},{"request",request},{"state","pending"},{"error",""}};
  view.update(state);assert(find("Saving calibration settings..."));
  state["calibration_save_result"]["state"]="saved";view.update(state);
  state["fresh"]=false;state["maintenance_save_requested"]=false;view.update(state); // Klipper restarting
  assert(find("Saving calibration settings..."));
  state={{"fresh",true},{"calibration_session",next},{"calibration_failed",""},{"maintenance_worker_returned",true},
   {"calibration_attempt",Json::object()},{"calibration_save_result",calibration_save_result(
    Json{{"protocol",1},{"state","unconfirmed"},{"session",""},{"request",""},{"error",""}})}};
  view.update(state);
  assert(find("Restarting Klipper... Done.\nCalibration settings saved.")&&!find("Saved calibration settings could not be verified."));
  stock_ok->flags&=~1U;view.update(state);
  unsigned actions=0;for(const auto&n:fake::nodes)if(n->live&&(n->text=="DONE"||n->text=="BACK"||n->text=="CANCEL"))for(auto*p=n->parent;p;p=p->parent)if(p==page){++actions;break;}
  assert(actions==1&&find("DONE")&&(stock_ok->flags&1));
  // screen_auto_checking_refresh clears HIDDEN on btn_ok after each of our
  // updates once its worker finished; the button stays transparent and inert.
  for(int tick=0;tick<3;++tick){view.update(state);stock_ok->flags&=~1U;assert(stock_ok->opacity==0&&!(stock_ok->flags&2));}
  view.created(nullptr);assert(stock_ok->opacity==255&&(stock_ok->flags&2)&&!(stock_ok->flags&1));
  fake::del(page);
 }
 // PID and bed mesh save-restart: the vendor worker can return after the
 // reconnect. Once the body reports the saved result, the header action is
 // DONE on every update and BACK never returns.
 for(const auto*kind:{"pid","mesh"}){
  StockCalibrationStatus view;auto*page=fake::make(fake::screen);
  auto*card=fake::make(page);card->w=695;card->h=357;
  auto*factory_title=static_cast<fake::Node*>(fake::make_label(card));
  const std::string session(32,'a'),next(32,'b'),request(32,'c');
  view.created(page,false,factory_title);view.begin(session,request);
  bool final_seen=false;
  auto check=[&](const Json&state){
   view.update(state);
   bool final_text=false;std::vector<std::string> actions;
   for(const auto&n:fake::nodes){
    bool under=false;
    for(auto*p=n->parent;n->live&&p;p=p->parent)if(p==page){under=true;break;}
    if(!under)continue;
    if(n->text.find("Calibration settings saved.")!=std::string::npos||n->text.find("Klipper... Done.")!=std::string::npos)final_text=true;
    if(n->text=="DONE"||n->text=="BACK"||n->text=="CANCEL")actions.push_back(n->text);
   }
   final_seen=final_seen||final_text;
   if(final_text)assert(actions==std::vector<std::string>{"DONE"});
   if(final_seen)assert(std::find(actions.begin(),actions.end(),"BACK")==actions.end());
  };
  Json attempt={{"protocol",1},{"session",session},{"request",request},{"state","complete"},{"error",""}};
  if(std::string(kind)=="pid")attempt["checkpoints"]=Json::array({{{"type","pid:extruder"},{"state","saved"},{"sequence",0},{"sha256",std::string(64,'a')}}});
  Json state={{"fresh",true},{"calibration_session",session},{"calibration_failed",""},{"maintenance_worker_returned",false},
   {"calibration_attempt",calibration_attempt_result(attempt)}};
  check(state);
  state["maintenance_save_requested"]=true;
  state["calibration_save_result"]={{"protocol",1},{"session",session},{"request",request},{"state","pending"},{"error",""}};
  check(state);state["calibration_save_result"]["state"]="saved";check(state);
  state["fresh"]=false;state["maintenance_save_requested"]=false;check(state); // Klipper restarting
  state={{"fresh",true},{"calibration_session",next},{"calibration_failed",""},{"maintenance_worker_returned",false},
   {"calibration_attempt",Json::object()},{"calibration_save_result",calibration_save_result(
    Json{{"protocol",1},{"state","unconfirmed"},{"session",""},{"request",""},{"error",""}})}};
  check(state);check(state);assert(final_seen);
  state["maintenance_worker_returned"]=true;check(state);check(state);
  fake::del(page);
 }
 // The vendor OK shown after the panel opened stays hidden under it, and a
 // user's stop that left the axes unhomed reads as a plain stop.
 {
  StockCalibrationStatus view;auto*page=fake::make(fake::screen);
  auto*card=fake::make(page);card->w=695;card->h=357;
  auto*factory_title=static_cast<fake::Node*>(fake::make_label(card));
  auto*stock_ok=fake::make(card);stock_ok->flags|=1;
  const std::string session(32,'a'),request(32,'b');view.created(page,false,factory_title);view.begin(session,request);
  auto find=[&](const std::string&s){for(auto&n:fake::nodes)if(n->live&&n->text.find(s)==0)for(auto*p=n->parent;p;p=p->parent)if(p==page)return n.get();return static_cast<fake::Node*>(nullptr);};
  Json state={{"fresh",true},{"calibration_session",session},{"calibration_failed",""},{"maintenance_cancel_available",false},
   {"maintenance_worker_returned",true},{"maintenance_cancel_requested",true},{"maintenance_cancel_request",request},
   {"calibration_attempt",{{"protocol",1},{"session",session},{"request",request},{"state","failed"},{"error","Cancelled"},{"cancel_requested",true},
    {"cancel_cleanup",{{"state","incomplete"},{"error","Homing incomplete; automatic park skipped"}}}}}};
  view.update(state);
  auto*result=find("Calibration stopped.");
  assert(result&&result->text=="Calibration stopped. Home the axes before the next run."&&find("DONE"));
  // Over the vendor card the panel is an untitled, transparent FormPage.
  auto*panel=find("DONE")->parent->parent;
  assert(panel->parent==card&&panel->background_opacity==0&&panel->x==0&&panel->y==0&&panel->children.front()->h==1);
  stock_ok->flags&=~1U; // the vendor worker returned and showed OK
  view.update(state);assert((stock_ok->flags&1)&&find("DONE"));
  state["calibration_attempt"]["cancel_cleanup"]["error"]="Coupling fault unresolved; automatic park skipped";view.update(state);
  assert(find("Calibration stopped. Cleanup is incomplete.")->text.find("Coupling fault unresolved")!=std::string::npos);
  view.created(nullptr);assert(!(stock_ok->flags&1)); // closing the panel returns the card to the vendor
  fake::del(page);
 }
 // Calibration failure remains visible through stale updates and cannot expose
 // stock success ticks by dismissal. DONE only navigates; it sends no commands.
 {
  StockCalibrationStatus view;auto*page=fake::make(fake::screen);unsigned backs=0;
  page->y=55;page->h=425; // The stock page below the status bar; no content panel object.
  view.back=[&]{++backs;};view.created(page);
  auto text=[&](const std::string&prefix){for(auto&n:fake::nodes)if(n->live&&n->text.find(prefix)==0)for(auto*p=n->parent;p;p=p->parent)if(p==page)return n.get();return static_cast<fake::Node*>(nullptr);};
  Json state={{"fresh",true},{"calibration_session","cal-one"},{"calibration_failed",""}};
  view.update(state);assert(page->children.empty());
  state["calibration_failed"]="PID failed";view.update(state);
  assert(text("Calibration stopped.")&&text("DONE"));auto*panel=page->children.front();
  assert(panel->background_opacity==255&&panel->x==90&&panel->y==55&&panel->w==695&&panel->h==357
    &&panel->background_color==0xff3c3f43U);
  // The panel is a FormPage: white Regular 22 title, rule at y 40 and the
  // action a 120x40 ActionBar target at the right of the header.
  auto*panel_title=panel->children.front();
  assert(panel_title->text=="Calibration"&&panel_title->text_color==0xffffffffU&&panel_title->font_address==MyriadPro_Bold_24
    &&panel_title->x==12&&panel_title->y==8&&panel_title->w==695-160&&panel_title->h==30);
  assert(panel->children[1]->h==1&&panel->children[1]->y==40&&panel->children[1]->w==695-24&&panel->children[1]->background_color==0xff606060U);
  auto*done=text("DONE")->parent;assert(done->parent==panel&&done->w==120&&done->h==40&&done->x==695-12-120&&done->y==0);
  auto count=fake::nodes.size();view.update(state);assert(fake::nodes.size()==count);
  fake::send(text("DONE")->parent,7);assert(backs==1&&text("Calibration stopped."));
  state["fresh"]=false;state["calibration_failed"]="";view.update(state);assert(text("Calibration stopped."));
  state["fresh"]=true;state["session"]="different-owner-session";view.update(state);assert(text("Calibration stopped."));
  state["calibration_session"]="cal-two";view.update(state);assert(text("Printer restarted. Calibration result could not be confirmed."));
  assert(text("Printer restarted. Calibration result could not be confirmed.")->text.find("Previous error: PID failed")!=std::string::npos);
  state["fresh"]=false;view.update(state);assert(text("Printer restarted. Calibration result could not be confirmed."));
  auto*old=text("DONE")->parent;auto*screen=fake::screen;fake::screen=fake::make(nullptr);
  fake::send(old,7);assert(backs==1);view.update(state);assert(page->children.empty());fake::screen=screen;
  state["fresh"]=true;view.update(state);assert(text("Printer restarted. Calibration result could not be confirmed."));
  state["calibration_session"]="";view.update(state);assert(text("Printer restarted. Calibration result could not be confirmed."));
  fake::del(page);view.update(state); // parent deletion clears references
  page=fake::make(fake::screen);view.created(page);state["calibration_session"]="cal-three";
  view.update(state);assert(page->children.empty()); // deliberate new page retires old result
  state["calibration_failed"]="Another failure";view.update(state);assert(text("Calibration stopped."));
  fake::del(page);
 }
 // A normal SAVE_CONFIG restart is not proof of failure or success. Keep a
 // neutral result barrier on the old page; a recreated page starts clean.
 {
  StockCalibrationStatus view;auto*page=fake::make(fake::screen);view.created(page);
  Json state={{"fresh",true},{"calibration_session","save-before"},{"calibration_active",true},{"calibration_failed",""}};
  view.update(state);assert(page->children.empty());
  state["fresh"]=false;view.update(state);assert(!page->children.empty());
  state["fresh"]=true;state["calibration_session"]="save-after";state["calibration_active"]=false;
  view.update(state);
  bool unconfirmed=false,failed=false;
  for(auto&n:fake::nodes)if(n->live)for(auto*p=n->parent;p;p=p->parent)if(p==page){
   unconfirmed|=n->text.find("Printer restarted. Calibration result could not be confirmed.")==0;
   failed|=n->text.find("Calibration stopped.")==0;
  }
  assert(unconfirmed&&!failed);
  view.update(state);assert(!page->children.empty());
  view.created(page);view.update(state);assert(page->children.empty());
  fake::del(page);view.update(state);
 }
 // A durable save receipt confirms only this page's saved values, after a
 // new backend session, and never overrides a previously observed failure.
 {
  const std::string origin(32,'a'),next(32,'b'),request(32,'c');
  StockCalibrationStatus view;auto*page=fake::make(fake::screen);view.created(page);view.begin(origin,request);
  auto has=[&](const std::string&prefix){for(auto&n:fake::nodes)if(n->live&&n->text.find(prefix)==0)for(auto*p=n->parent;p;p=p->parent)if(p==page)return true;return false;};
  Json receipt={{"protocol",1},{"session",origin},{"request",request},{"state","confirmed"},{"error",""}};
  Json state={{"fresh",true},{"calibration_session",origin},{"calibration_failed",""},{"maintenance_save_requested",true},{"calibration_save_result",receipt}};
  view.update(state);assert(has("Saving calibration settings...\nRestarting Klipper...")); // old session cannot confirm
  state["fresh"]=false;state["maintenance_save_requested"]=false;view.update(state);
  assert(has("Saving calibration settings...\nRestarting Klipper..."));
  assert(!has("Restarting Klipper... Done."));
  state["fresh"]=true;state["calibration_session"]=next;view.update(state);assert(has("Restarting Klipper... Done.\nCalibration settings saved."));
  assert(has("DONE")&&!has("BACK"));
  // The backend keeps no receipt across the restart: the restart after the
  // save is the result. Only this run's unconfirmed receipt withholds it.
  for(const auto&value:{"pending","saved"}){state["calibration_save_result"]["state"]=value;view.update(state);assert(has("Restarting Klipper... Done.\nCalibration settings saved."));}
  state["calibration_save_result"]["state"]="unconfirmed";view.update(state);assert(has("Restarting Klipper... Done.\nSaved calibration settings could not be verified."));
  state["calibration_save_result"]=receipt;state["calibration_save_result"]["request"]=std::string(32,'d');view.update(state);assert(has("Restarting Klipper... Done.\nCalibration settings saved."));
  state["calibration_save_result"]=receipt;state["calibration_save_result"]["session"]=next;view.update(state);assert(has("Restarting Klipper... Done.\nCalibration settings saved."));
  state["calibration_save_result"]=Json::object();view.update(state);assert(has("Restarting Klipper... Done.\nCalibration settings saved."));
  state["calibration_save_result"]=receipt;state["fresh"]=false;view.update(state);assert(has("Restarting Klipper... Done.\nSaved calibration settings could not be verified."));
  state["fresh"]=true;state["calibration_session"]=origin;state["calibration_failed"]="Earlier PID failure";
  state["calibration_attempt"]={{"session",origin},{"request",request},{"state","failed"},{"error","Earlier PID failure"}};view.update(state);
  state["calibration_session"]=next;state["calibration_failed"]="";view.update(state);assert(has("Restarting Klipper... Done.\nSaved calibration settings could not be verified.")&&!has("Restarting Klipper... Done.\nCalibration settings saved."));
  // Deliberate START resets the same retained page, without a constructor.
  view.begin(next,std::string(32,'e'));state["maintenance_save_requested"]=false;view.update(state);assert(page->children.empty());
  // Old global errors and unrelated attempts cannot poison an explicit retry.
  state["calibration_failed"]="Earlier PID failure";view.update(state);assert(page->children.empty());
  state["calibration_attempt"]={{"session",next},{"request",std::string(32,'e')},{"state","running"},{"error",""}};
  view.update(state);assert(page->children.empty());
  state["calibration_save_result"]={{"protocol",1},{"session",next},{"request",std::string(32,'e')},{"state","confirmed"}};
  state["calibration_session"]=std::string(32,'f');view.update(state);assert(has("Restarting Klipper... Done.\nCalibration settings saved."));
  assert(has("DONE")&&!has("BACK"));
  assert(calibration_save_result(receipt)==receipt);
  for(const auto&bad:{Json{{"protocol",1}},Json{{"protocol",true}},Json{{"protocol",2}}})assert(calibration_save_result(bad).empty());
  auto malformed=receipt;malformed["request"]="invalid token";assert(calibration_save_result(malformed).empty());
  malformed=receipt;malformed["state"]="complete";assert(calibration_save_result(malformed).empty());
  fake::del(page);
 }
 // Cancellation uses its own port while a pooled calibration invocation is
 // live. The first stage is still sent; later stages/saves are held.
 {
  struct CancelHttp:wmp_openace::HttpPort{
   std::atomic<unsigned>calls{0};Json payload;
   std::string get(const std::string&)override{assert(false);return {};}
   std::string post(const std::string&path,const std::string&body)override{
    assert(path=="/printer/wmp/calibration/cancel");payload=Json::parse(body);
    calls.fetch_add(1);
    return R"({"result":{"state":"requested"}})";
   }
  } cancel;
  Http wire;Port clock;wmp_openace::UiChannel ch;Runtime r(wire,clock,ch);r.enable_calibration_cancel(cancel);
  auto ready=data;ready["fresh"]=true;ready["owner"]="standalone";ready["job"]={{"state","idle"}};
  ready["calibration_session"]=std::string(32,'a');ready["calibration_failed"]="";ready["calibration_active"]=false;
  ready["calibration_attempt_protocol"]=1;ready["calibration_cancel_protocol"]=2;
  ready["calibration_attempt"]=Json::object();for(auto key:{"filament_operation","toolhead_operation","operation"})ready.erase(key);
  RuntimeReceiptTest::adoption_status(r,ready,Json::object(),clock.now);
  assert(r.begin_stock_calibration());const auto request=RuntimeReceiptTest::calibration_request(r);
  r.stock_calibration_enqueued();r.finish_stock_calibration_start();
  r.run_stock_calibration_worker([&]{
   assert(!r.suppress_cancelled_calibration_send(0x4b7a1c));
   r.stock_calibration_command_for_worker(0x4b7a1c,"G28");
   assert(r.request_calibration_cancel());
   assert(r.suppress_cancelled_calibration_send(0x4b842c));
   assert(r.suppress_cancelled_calibration_send(0x4b869c));
   *nozzle_scrub_vendor().failed=1;assert(r.suppress_cancelled_calibration_send(offset_park));assert(*nozzle_scrub_vendor().failed==0);
   assert(!r.suppress_cancelled_calibration_send(0x12345));
   test_wait([&]{return cancel.calls.load()!=0;});
   assert(cancel.calls==1&&cancel.payload==Json({{"request",request}}));
   assert(r.request_calibration_cancel()&&cancel.calls==1);
   ready["calibration_attempt"]={{"protocol",1},{"session",std::string(32,'a')},{"request",request},{"state","failed"},{"error","Cancelled"},{"cancel_requested",true},{"early_save_available",true},
    {"cancel_cleanup",{{"state","complete"},{"offsets","restored"},{"park","parked"},{"error",""}}}};
   RuntimeReceiptTest::adoption_status(r,ready,Json::object(),clock.now);
   assert(!r.suppress_cancelled_calibration_send(0x4b869c));
   ready["calibration_attempt"]["cancel_cleanup"]["state"]="running";
   RuntimeReceiptTest::adoption_status(r,ready,Json::object(),clock.now);
   assert(r.suppress_cancelled_calibration_send(0x4b869c));
  });
  assert(!r.begin_stock_calibration()); // worker return alone is no stop receipt
  ready["calibration_attempt"]={{"protocol",1},{"session",std::string(32,'a')},{"request",request},{"state","failed"},{"error","Cancelled"},{"cancel_requested",true},
   {"cancel_cleanup",{{"state","complete"},{"offsets","not_needed"},{"park","not_moved"},{"error",""}}}};
  RuntimeReceiptTest::adoption_status(r,ready,Json::object(),clock.now);assert(r.begin_stock_calibration());
 }
 // Queued/running work owns the reservation across Klipper restarts. A pooled
 // worker gets an invocation binding, not whatever a later page displays.
 {
  Http wire;Port clock;wmp_openace::UiChannel ch;Runtime r(wire,clock,ch);
  auto ready=data;ready["fresh"]=true;ready["owner"]="standalone";ready["job"]={{"state","idle"}};ready["calibration_session"]=std::string(32,'a');ready["calibration_failed"]="";ready["calibration_active"]=false;
  for(auto key:{"filament_operation","toolhead_operation","operation"})ready.erase(key);
  ready["calibration_attempt_protocol"]=1;
  RuntimeReceiptTest::adoption_status(r,ready,Json::object(),clock.now);
  assert(r.begin_stock_calibration());const auto first=RuntimeReceiptTest::calibration_request(r);
  auto*page=fake::make(fake::screen);r.stock_calibration_created(page);
  r.stock_calibration_enqueued();r.finish_stock_calibration_start();assert(r.stock_calibration_reserved());
  assert(!r.begin_stock_calibration()); // old job has not entered the pool yet
  std::string old_save;
  r.run_stock_calibration_worker([&]{
   const auto home=r.stock_calibration_command_for_worker(0x4b7a1c,"G28");
   assert(home.find(" SESSION="+std::string(32,'a')+" REQUEST="+first+" SEQUENCE=0")!=std::string::npos);
   assert(r.stock_calibration_command_for_worker(0x12345,"G28")=="G28");
   const auto tool=r.stock_calibration_command_for_worker(0x4b7cb8,"T2");
   assert(tool.find(" SEQUENCE=1")!=std::string::npos);

   ready["calibration_session"]=std::string(32,'b');RuntimeReceiptTest::adoption_status(r,ready,Json::object(),clock.now);
   assert(!r.begin_stock_calibration()); // backend restart does not release worker
   old_save=r.stock_calibration_command_for_worker(0x4b869c,"SAVE_CONFIG");
   assert(old_save.find(" SESSION="+std::string(32,'a')+" REQUEST="+first+" SEQUENCE=2")!=std::string::npos);
   assert(r.stock_calibration_command_for_worker(0x50b134,"SAVE_CONFIG").find(" REQUEST=")==std::string::npos);
   r.update_stock_calibration();assert(!page->children.empty());
  });
  assert(!r.stock_calibration_reserved());
  assert(r.stock_calibration_command_for_worker(0x4b869c,"SAVE_CONFIG").find(" REQUEST=")==std::string::npos); // TLS retired
  assert(r.begin_stock_calibration());const auto second=RuntimeReceiptTest::calibration_request(r);assert(second!=first&&page->children.empty());
  r.stock_calibration_enqueued();r.finish_stock_calibration_start();
  try{r.run_stock_calibration_worker([&]{
   const auto save=r.stock_calibration_command_for_worker(0x4b869c,"SAVE_CONFIG");
   assert(save.find(" SESSION="+std::string(32,'b')+" REQUEST="+second+" SEQUENCE=0")!=std::string::npos);
   unsigned sequence=1;
   for(auto caller:calibration_senders){
    const auto wrapped=r.stock_calibration_command_for_worker(caller,caller==0x4b7cb8?"T2":"M400");
    if(caller>=0x4b7558&&caller<=0x4b869c)
     assert(wrapped.find(" SESSION="+std::string(32,'b')+" REQUEST="+second+" SEQUENCE="+std::to_string(sequence++))!=std::string::npos);
    else assert(wrapped.find(" REQUEST=")==std::string::npos);
   }
   assert(sequence==17); // All sixteen verified Maintenance send sites.
   throw std::runtime_error("worker failed");
  });assert(false);}catch(const std::runtime_error&){}
  assert(!r.stock_calibration_reserved());
  assert(r.begin_stock_calibration());r.finish_stock_calibration_start();assert(!r.stock_calibration_reserved()); // declined/no selection
  assert(r.begin_stock_calibration());r.stock_calibration_enqueued();r.stock_calibration_enqueue_failed();assert(!r.stock_calibration_reserved());
  bool duplicate=false;r.run_stock_calibration_worker([&]{duplicate=true;});assert(!duplicate);
  fake::del(page);
 }
 // The run's session and request are captured at explicit START, never
 // re-read by an old pooled worker after status advances or the backend
 // restarts. No TICKET is sent, and an older printer's ticket fields are not
 // needed or projected.
 {
  Http wire;Port clock;wmp_openace::UiChannel ch;Runtime r(wire,clock,ch);
  auto ready=data;ready["fresh"]=true;ready["owner"]="standalone";ready["job"]={{"state","idle"}};
  ready["calibration_session"]=std::string(32,'a');ready["calibration_failed"]="";ready["calibration_active"]=false;
  for(auto key:{"filament_operation","toolhead_operation","operation"})ready.erase(key);
  ready["calibration_attempt_protocol"]=1;
  RuntimeReceiptTest::adoption_status(r,ready,Json::object(),clock.now);
  assert(r.begin_stock_calibration());r.stock_calibration_enqueued();r.finish_stock_calibration_start();
  const auto first=RuntimeReceiptTest::calibration_request(r);
  r.run_stock_calibration_worker([&]{
   const auto g28=r.stock_calibration_command_for_worker(0x4b7a1c,"G28");
   assert(g28.find(" REQUEST="+first+" SEQUENCE=0")!=std::string::npos&&g28.find("TICKET")==std::string::npos);
   ready["calibration_session"]=std::string(32,'b');
   RuntimeReceiptTest::adoption_status(r,ready,Json::object(),clock.now);
   const auto save=r.stock_calibration_command_for_worker(0x4b869c,"SAVE_CONFIG");
   assert(save.find(" SEQUENCE=1")!=std::string::npos&&save.find(" SESSION="+std::string(32,'a'))!=std::string::npos&&save.find("TICKET")==std::string::npos);
  });
  assert(r.begin_stock_calibration());r.stock_calibration_enqueued();r.finish_stock_calibration_start();
  const auto second=RuntimeReceiptTest::calibration_request(r);assert(second!=first);
  r.run_stock_calibration_worker([&]{
   assert(r.stock_calibration_command_for_worker(0x4b7a1c,"G28").find(" SESSION="+std::string(32,'b')+" REQUEST="+second+" SEQUENCE=0")!=std::string::npos);
  });
  Json raw={{"wmp_recovery",{{"calibration_ticket_protocol",1},{"calibration_next_ticket","1"}}}};
  auto projected=project(raw,Json::object(),false,"test");
  assert(!projected.contains("calibration_ticket_protocol")&&!projected.contains("calibration_next_ticket"));
  raw["wmp_recovery"]["calibration_attempt"]={{"protocol",1},{"session",std::string(32,'a')},{"request",std::string(32,'c')},{"ticket","3"},{"state","pending"},{"error",""}};
  assert(!project(raw,Json::object(),false,"test")["calibration_attempt"].contains("ticket"));
 }
 // A clean, matching refusal explains this attempt without inventing a
 // physical failure or claiming that a different run was cancelled.
 {
  StockCalibrationStatus view;auto*page=fake::make(fake::screen);view.created(page);
  const std::string session(32,'a'),request(32,'b');view.begin(session,request);
  Json receipt={{"protocol",1},{"session",session},{"request",request},{"state","refused"},{"error","Calibration requires an idle printer"}};
  Json state={{"fresh",true},{"calibration_session",session},{"calibration_failed",""},{"calibration_attempt",receipt}};
  view.update(state);bool shown=false;
  for(auto&n:fake::nodes)if(n->live&&n->text.find("Calibration did not start.")==0){shown=true;assert(n->text.find("restart Klipper")==std::string::npos);}
  assert(shown&&calibration_attempt_result(receipt)==receipt);
  view.begin(session,std::string(32,'c'));view.update(state);assert(page->children.empty());
  for(const auto&bad:{Json{{"protocol",true}},Json{{"protocol",2}},Json{{"protocol","1"}}})assert(calibration_attempt_result(bad).empty());
  for(const auto&protocol:{Json(),Json(true),Json("1"),Json::object(),Json::array(),Json(2)}){
   Json raw={{"wmp_recovery",{{"calibration_attempt_protocol",protocol},{"calibration_attempt",receipt}}}};
   const auto projected=project(raw,Json::object(),false,"test");
   assert(projected["calibration_attempt_protocol"]==0&&projected["calibration_attempt"]==receipt);
  }
  fake::del(page);
 }
 // First-run overlays can leave a failed result without claiming completion.
 {
  StockCalibrationStatus view;auto*page=fake::make(fake::screen);view.created(page,true);
  Json state={{"fresh",true},{"calibration_session","guide"}};
  view.update(state,"Setup checkpoint pending");
  fake::Node*body=nullptr;for(auto&n:fake::nodes)if(n->live&&n->text=="Setup checkpoint pending")body=n.get();
  auto*overlay=page->children.front();
  assert(body&&body->font_address==MyriadPro_Regular_22&&overlay->x==0&&overlay->y==0&&overlay->background_opacity==255);
  unsigned backs=0;view.back=[&]{++backs;};fake::Node*back=nullptr;
  for(auto*child:overlay->children)for(auto*label:child->children)if(label->text=="BACK")back=child;
  assert(back);fake::send(back,7);assert(backs==1);
  auto count=fake::nodes.size();view.update(state,"Setup checkpoint pending");assert(fake::nodes.size()==count);
  view.update(state);assert(page->children.empty());fake::del(page);
 }
 // First-run identification covers the full screen and has no bypass action.
 {
  StockIdentification view;auto*page=fake::make(fake::screen);view.created(page,true);
  view.update(Json::object(),"Seat every head",false,false);
  fake::Node*title=nullptr;for(auto&n:fake::nodes)if(n->live&&n->text=="Extruder Setup")title=n.get();
  assert(title&&title->parent->x==0&&title->parent->y==0&&title->parent->w==fake::screen->w);
  for(auto*child:title->parent->children)for(auto*caption:child->children)assert(caption->text!="BACK");
  fake::del(page);
 }
 // A completed identification must not permit restarting an active print.
}
// Reopening a running calibration (owner report 2026-12-03): the stock page
// manager closes a page by moving it to y = -height and deleting its
// children, and runs the page setup again only for a page without children.
// Nothing is added to the closed page, so the vendor content and the CANCEL
// action are built again on reopen.
static void calibration_reopen_tests(){
 const std::string session(32,'a'),request(32,'b');
 auto find=[](void*root,const std::string&s){
  for(auto&n:fake::nodes)if(n->live&&n->text.find(s)==0)for(auto*p=n->parent;p;p=p->parent)if(p==root)return n.get();
  return static_cast<fake::Node*>(nullptr);};
 const Json state={{"fresh",true},{"calibration_session",session},{"calibration_failed",""},{"maintenance_cancel_available",true},
  {"maintenance_worker_returned",false},{"maintenance_cancel_request",request}};
 StockCalibrationStatus view;auto*page=fake::make(fake::screen);page->w=800;page->h=425;
 auto vendor=[&]{
  auto*card=fake::make(page);card->x=90;card->y=55;card->w=695;card->h=357;
  auto*title=static_cast<fake::Node*>(fake::make_label(card));fake::make(card);return title;};
 view.created(page,false,vendor());view.begin(session,request);view.cancel=[]{};
 view.update(state);assert(find(page,"CANCEL"));
 page->y=-425;fake::clean(page);assert(page->children.empty());
 view.update(state);view.update(state);assert(page->children.empty());
 page->y=0;view.created(page,false,vendor());view.begin(session,request);
 view.update(state);assert(find(page,"CANCEL"));
 fake::del(page);
}
// Maintenance Extruder Offsets cancelled while homing, then started again.
// The backend publishes park "held" for a calibration stopped under openACE
// ownership (wmp_calibration_cleanup.py). Once that cleanup is complete, a new
// START is admitted in Rapid and in Accurate mode (Prepare, then CONFIRM);
// until then it is held.
static void cancelled_calibration_restarts_after_held_cleanup(const Json&data){
 for(const bool accurate:{false,true}){
  struct CancelHttp:wmp_openace::HttpPort{
   std::atomic<unsigned>calls{0};
   std::string get(const std::string&)override{assert(false);return {};}
   std::string post(const std::string&path,const std::string&)override{
    assert(path=="/printer/wmp/calibration/cancel");calls.fetch_add(1);return R"({"result":{"state":"requested"}})";
   }
  } cancel;
  ScrubRun t(data,1,{{0,0,0,1}},4);t.r.enable_calibration_cancel(cancel);
  t.ready["calibration_cancel_protocol"]=2;t.ready["calibration_attempt"]=Json::object();t.status();
  // Rapid START; the worker sends its G28 and Cancel is pressed while homing.
  fake::send(t.start,7);assert(ScrubRun::delegated()==1&&t.r.stock_calibration_reserved());
  const auto first=t.request();
  t.r.run_stock_calibration_worker([&]{
   wmp_openace::forward_stock_command(offset_home,"G28");
   assert(t.r.request_calibration_cancel());
   assert(test_wait([&]{return cancel.calls.load()!=0;}));
  });
  assert(!t.r.stock_calibration_reserved()&&ScrubRun::sent().size()==1);
  Json attempt={{"protocol",1},{"session",std::string(32,'a')},{"request",first},{"operation","calibration"},
   {"state","failed"},{"error","Calibration cancellation requested; stopped after G28"},{"cancel_requested",true},
   {"cancel_phase","after G28"},{"executed",true},{"next",1},
   {"cancel_cleanup",{{"state","running"},{"offsets","not_needed"},{"park","not_attempted"},{"error",""}}}};
  t.ready["calibration_attempt"]=calibration_attempt_result(attempt);t.status();t.r.gui_step();
  // Cleanup not yet confirmed: START is held.
  fake::send(t.start,7);
  assert(ScrubRun::delegated()==1&&!t.panel()&&t.request()==first);
  assert(t.r.stock_maintenance_reason()=="Waiting for calibration cancellation to be confirmed.");
  t.r.gui_step();RuntimeReceiptTest::close_maintenance_notice(t.r);t.r.leave_stock_calibration();
  attempt["cancel_cleanup"]={{"state","complete"},{"offsets","not_needed"},{"park","held"},{"error",""}};
  t.ready["calibration_attempt"]=calibration_attempt_result(attempt);t.status();t.r.gui_step();
  assert(t.r.stock_maintenance_reason().empty());
  if(!accurate){
   fake::send(t.start,7);
   assert(ScrubRun::delegated()==2&&t.r.stock_calibration_reserved()&&t.request()!=first);
   continue;
  }
  // BACK, Accurate mode, START: Prepare is offered, CONFIRM admits the run.
  RuntimeReceiptTest::scrub_vendor(t.r,0,{{0,0,0,1}},4);
  fake::send(t.start,7);
  assert(ScrubRun::delegated()==1&&t.label("How will the nozzles be cleaned?"));
  t.tap("CONFIRM");t.r.gui_step();
  assert(ScrubRun::delegated()==2&&t.r.stock_calibration_reserved()&&t.request()!=first);
  assert(RuntimeReceiptTest::scrub_rapid(t.r)==1&&t.state()==ScrubState::StockChecks);
 }
}
