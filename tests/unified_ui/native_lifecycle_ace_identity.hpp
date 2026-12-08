// Part of native_lifecycle.cpp (included there, one translation unit).
// openACE unit-is-its-UID (int-11): a unit with no recorded identity is
// offered Remove, a new ACE is a candidate with its firmware UID, a known UID
// is never offered for adoption, and openACE's own words are shown as they are.
// Fixtures: tests/fixtures/openace/*unit_identity*.json, absent_unit_paused.

static Json identity_fixture(char**argv,const std::string&name){
 std::string path=argv[1];
 path=path.substr(0,path.rfind("client-preload/"))+"tests/fixtures/openace/"+name;
 std::ifstream in(path);assert(in);Json out;in>>out;return out;
}

static Json identity_view(const Json&ui,const Json&editor,const std::string&print_state){
 Json status={{"webhooks",{{"state","ready"}}},{"print_stats",{{"state",print_state}}},
  {"extruder",Json::object()},{"extruder1",Json::object()},{"extruder2",Json::object()},{"extruder3",Json::object()},
  {"wm_material",{{"tool_map_protocol",1},{"atomic_adoption_available",true},{"session_id","helper"}}},
  {"openace_editor_supported",true},{"openace_unclaimed_candidates",ui.value("unclaimed_candidates",0)}};
 if(editor.is_object()){status["openace_editor"]=editor;status["openace_editor_revision"]=editor.at("revision");}
 return native::project(status,native::openace_ui_projection(ui),true,"");
}

static void ace_identity_tests(char**argv){
 const auto ui=identity_fixture(argv,"openace_ui.unit_identity.json");
 const auto editor=identity_fixture(argv,"openace_editor.unit_identity.json");
 auto data=identity_view(ui,editor,"standby");
 assert(data["job"]["state"]=="idle"&&data["capabilities"]["remove_unit"]==true);
 assert(data["capabilities"]["adopt_atomic"]==true&&!data["capabilities"].contains("accept_replacement"));
 auto*host=fake::make(fake::screen);host->w=670;host->h=340;
 StockAceFilaments view;std::string action;view.action=[&](const std::string&id){action=id;};view.mount(host);
 const auto find=[&](const std::string&text){
  for(const auto&node:fake::nodes)if(node->live&&node->text==text)
   for(auto*p=node->parent;p;p=p->parent)if(p==host)return node->parent;
  return static_cast<fake::Node*>(nullptr);
 };
 const auto tap=[&](const std::string&text){auto*node=find(text);assert(node);fake::send(node,7);};
 const std::string line="ACE B has no recorded identity. Remove it and add the attached ACE again.";
 const std::string adopt="Adopt ACE C - USB serial: 5B5F011090";

 // Overview: the unidentified unit names itself and offers Remove; the absent
 // ACE A does not. Only the new ACE is offered; A's own UID on another port is
 // A coming back, not a candidate.
 view.update(data,"h0",670,340);
 assert(find(line)&&find("Remove")&&!(find("Remove")->state&128));
 assert(find("Remove")->h>=48);
 assert(find(adopt)&&!find("Adopt ACE C - USB serial: 5B5F011092"));
 assert(!find("ACE A has no recorded identity. Remove it and add the attached ACE again."));
 assert(!find("Review replacement")&&!find("ACCEPT"));
 // An ACE whose UID openACE has not confirmed yet: "Identifying…", no Adopt.
 const std::string waiting="Adopt ACE C - USB serial: 5B5F011093";
 const auto muted_identifying=[&]{
  for(const auto&node:fake::nodes)if(node->live&&node->text=="Identifying\xe2\x80\xa6"&&node->text_color==lv::theme::muted)
   for(auto*p=node->parent;p;p=p->parent)if(p==host)return true;
  return false;
 };
 assert(find(waiting)&&(find(waiting)->state&128)&&muted_identifying());
 tap(waiting);view.update(data,"h0",670,340);assert(!view.modal_active());
 // The UID arrives: Adopt is offered without reopening anything.
 {
  auto confirmed=editor;confirmed["candidates"][2]["uid"]="uid:99887766554433221100aabb";confirmed["revision"]=13;
  auto ready=identity_view(ui,confirmed,"standby");
  view.update(ready,"h0",670,340);
  assert(find(waiting)&&!(find(waiting)->state&128)&&!muted_identifying());
  // A known UID is still not offered.
  assert(!find("Adopt ACE C - USB serial: 5B5F011092"));
  view.update(data,"h0",670,340);
 }

 // Remove asks "Remove <unit>?"; Cancel returns to the overview.
 tap("Remove");view.update(data,"h0",670,340);
 assert(view.unit_draft().value("id","")=="ace1"&&find("Remove ACE B - Dry box?"));
 tap("Cancel");view.update(data,"h0",670,340);
 assert(!view.unit_draft().is_object()&&find(line)&&action.empty());
 // Confirm sends the existing unit removal.
 tap("Remove");view.update(data,"h0",670,340);
 assert(find(line));      // the unit view repeats openACE's words
 tap("Confirm");assert(action=="remove-confirm");
 view.unit_saved(view.unit_draft());view.update(data,"h0",670,340);action.clear();

 // Not during a print: the line stays, Remove is disabled.
 {
  auto printing=identity_view(ui,editor,"printing");
  view.update(printing,"h0",670,340);
  assert(find(line)&&(find("Remove")->state&128));
  tap("Remove");assert(!view.unit_draft().is_object());
 }

 // A disconnected unit keeps the editor lookup on, so `unidentified` is seen
 // even when no new ACE is attached.
 {
  auto none=ui;none["unclaimed_candidates"]=0;
  auto quiet=editor;quiet["candidates"]=Json::array();
  auto idle=identity_view(none,quiet,"standby");
  assert(idle["openace_adoption_available"]==false);
  view.update(idle,"h0",670,340);
  assert(view.editor_lookup_needed()&&find(line)&&!find(adopt));
  auto connected=none;for(auto&unit:connected["units"])unit["connected"]=true;
  view.update(identity_view(connected,Json(),"standby"),"h0",670,340);
  assert(!view.editor_lookup_needed());
 }

 // int-10 editor rows (`replacement`, no `unidentified`, candidates without a
 // UID): nothing to remove, no Accept, both candidates offered.
 {
  auto int10=editor;
  for(auto&row:int10["units"]){row.erase("unidentified");row["replacement"]=true;}
  for(auto&candidate:int10["candidates"])candidate.erase("uid");
  auto older=identity_view(ui,int10,"standby");
  view.update(older,"h0",670,340);
  assert(!find(line)&&!find("Review replacement")&&!find("ACCEPT"));
  assert(find(adopt)&&find("Adopt ACE C - USB serial: 5B5F011092"));
  assert(find(waiting)&&!(find(waiting)->state&128)&&!muted_identifying());
 }

 // Adoption review shows the ACE's firmware UID, shortened and muted, and
 // openACE's refusal as it is.
 {
  view.update(data,"h0",670,340);
  Json request;unsigned sends=0;
  view.adopt_configured=[&](const AceAdoption&pending){
   ++sends;
   request={{"id","adopt-1"},{"session","helper"},{"edit",{{"backend_session",286379},{"config_revision",7},{"adopt",pending.settings()}}}};
   return std::make_pair(Receipt{"atomic-ticket","pending","Waiting for unit"},request);
  };
  tap(adopt);view.update(data,"h0",670,340);
  auto*uid=find("ID 1a2b3c4d\xe2\x80\xa6");
  assert(uid&&find("C1")&&find("C4"));
  for(const auto&node:fake::nodes)if(node->live&&node->text=="ID 1a2b3c4d\xe2\x80\xa6")assert(node->text_color==lv::theme::muted);
  tap("ADOPT");assert(sends==1);
  // The helper record carries openACE's reason; the receipt shows it as is.
  auto refused=data;
  refused["tool_map_operation"]={{"id","adopt-1"},{"session","helper"},{"request",request["edit"]},
   {"state","refused"},{"code","refused"},{"reason","that is ACE A; nothing added"},{"config_revision",7}};
  refused["ace_session"]=286379;
  const auto readback=AceAdoption::atomic_readback(refused,request);
  assert(readback["state"]=="refused"&&readback["message"]=="that is ACE A; nothing added");
  refused["receipts"]["atomic-ticket"]={{"owner","openace"},{"session",refused["session"]},{"action","adopt_atomic"},
   {"state","refused"},{"message",readback["message"]}};
  view.update(refused,"h0",670,340);
  assert(find("that is ACE A; nothing added"));
  tap("BACK");view.update(data,"h0",670,340);
  // The print refusal (code busy) is shown as written too.
  tap(adopt);view.update(data,"h0",670,340);tap("ADOPT");assert(sends==2);
  const std::string busy="a print is in progress; adopt the unit when it has finished";
  auto held=data;held["ace_session"]=286379;
  held["tool_map_operation"]={{"id","adopt-1"},{"session","helper"},{"request",request["edit"]},
   {"state","refused"},{"code","busy"},{"reason",busy},{"config_revision",7}};
  const auto busy_readback=AceAdoption::atomic_readback(held,request);
  assert(busy_readback["state"]=="refused"&&busy_readback["message"]==busy);
  held["receipts"]["atomic-ticket"]={{"owner","openace"},{"session",held["session"]},{"action","adopt_atomic"},
   {"state","refused"},{"message",busy_readback["message"]}};
  view.update(held,"h0",670,340);
  assert(find(busy));
  tap("BACK");view.update(data,"h0",670,340);
 }

 // openace_ui unit rows carry `unidentified` and `error`: no editor lookup is
 // needed for the flag, and the unit's error is shown as written until cleared.
 {
  auto rows=identity_fixture(argv,"openace_ui.unit_identity_rows.json");
  rows["unclaimed_candidates"]=0;
  const std::string waiting_line="ACE A: waiting: another ACE is being identified on its USB connection";
  auto shown=identity_view(rows,Json(),"standby");
  view.update(shown,"h0",670,340);
  assert(!view.editor_lookup_needed()&&find(line)&&find(waiting_line));
  assert(!find("ACE B - Dry box: ACE B has no recorded identity; remove it and add the attached ACE again"));
  rows["units"][0]["error"]="the previous connection to ACE A has not ended; openACE will not open a second connection "
   "over it. It is connected again once that connection ends";
  view.update(identity_view(rows,Json(),"standby"),"h0",670,340);
  assert(!find(waiting_line)&&find("ACE A: "+rows["units"][0]["error"].get<std::string>()));
  rows["units"][0]["error"]=nullptr;
  view.update(identity_view(rows,Json(),"standby"),"h0",670,340);
  for(const auto&node:fake::nodes)if(node->live&&node->text.compare(0,5,"ACE A")==0&&node->text.find("connection")!=std::string::npos)
   for(auto*p=node->parent;p;p=p->parent)assert(p!=host);
  // openace_ui's `unidentified` wins over the editor row.
  rows["units"][1]["unidentified"]=false;
  view.update(identity_view(rows,editor,"standby"),"h0",670,340);
  assert(!find(line));
  view.update(data,"h0",670,340);
 }
 fake::del(host);

 // Mid-print: an absent unit pauses asking for that ACE to be reconnected;
 // RESUME stays hidden until it is back. An unconfirmed stop asks the same.
 {
  const auto paused_ui=identity_fixture(argv,"openace_ui.absent_unit_paused.json");
  auto paused=identity_view(paused_ui,Json(),"paused");
  const auto message=paused_ui["attention"]["message"].get<std::string>();
  assert(paused["openace_pause_attention"]["message"]==message);
  StockPausePrompt prompt;prompt.resume=[]{return true;};
  const auto visible=[&](const std::string&text){
   for(const auto&n:fake::nodes)if(n->live&&n->text==text&&n->parent&&!(n->parent->flags&1))return n.get();
   return static_cast<fake::Node*>(nullptr);
  };
  prompt.update(paused);
  assert(visible("Print paused - Head 2")&&visible(message)&&!visible("RESUME")&&visible("CLOSE"));
  const std::string stop="ACE B is disconnected and has not confirmed that it stopped; reconnect it, then press Resume";
  paused["openace_pause_attention"]={{"code","operation_failed"},{"head","h1"},{"source","ace0:1"},{"tool",1},
   {"message",stop},{"resume",true}};
  prompt.update(paused);
  assert(visible(stop)&&visible("RESUME"));
  prompt.close();
 }
}
