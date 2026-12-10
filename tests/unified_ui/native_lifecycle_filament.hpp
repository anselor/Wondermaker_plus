// Part of native_lifecycle.cpp (included there, one translation unit).
// Filament presence, slot callbacks, filament procedures and the tools page.

static void filament_tool_tests(Json&data,Http&http,Port&port,fake::Node*retained){
 wmp_openace::UiChannel presence_channel;Runtime presence_runtime(http,port,presence_channel);
 // Stock service entry opens the same editor/review, never submits a command.
 for(unsigned selected=0;selected<4;++selected)for(bool loading:{true,false}){
  wmp_openace::UiChannel service_channel;Runtime service(http,port,service_channel);
  auto state=data;state["owner"]="standalone";state["fresh"]=true;state["units"]=Json::array();state["sources"]=Json::array();
  for(auto&head:state["heads"]){const auto id=head.at("id").get<std::string>();head["loaded"]={{"state",loading?"empty":"loaded"},{"source","external:"+id}};
   state["sources"].push_back({{"id","external:"+id},{"kind","external"},{"head",id},{"available",true},{"identity",{{"brand","Generic"},{"material","PLA"},{"color","#888888"}}}});}
  state["capabilities"]={{"load",true},{"unload",true},{"save_identity",true}};
  fake::Node*page=nullptr;unsigned navigation=0;
  service.set_stock_navigation([&](const char*name){assert(std::string(name)=="filament_page");++navigation;
   if(page)fake::del(page);
   page=fake::make(fake::screen);auto*content=fake::make(page);content->w=670;content->h=340;
   StockFilamentWidgets w;w.content=content;w.count=4;
   for(auto&slot:w.slots){slot.card=fake::make(content);slot.number=fake::make(slot.card);slot.colour=fake::make(slot.card);slot.material=fake::make(slot.card);slot.material_label=fake::make(slot.material);}
   RuntimeReceiptTest::attach(service,w,page,fake::make(content),fake::make(content));});
  RuntimeReceiptTest::adoption_status(service,state,Json::object(),port.now-3000);
  service.request_stock_service(selected,loading);service.gui_step();assert(navigation==0);
  RuntimeReceiptTest::adoption_status(service,state,Json::object(),port.now);
  service.gui_step();assert(navigation==0); // No replay when status recovers.
  service.request_stock_service(selected,loading);service.gui_step();service.gui_step();
  assert(navigation==(loading?2u:1u));
  if(loading)assert(RuntimeReceiptTest::ace_source(service).value("head","")=="h"+std::to_string(selected));
  else assert(RuntimeReceiptTest::procedure_active(service));
  assert(RuntimeReceiptTest::tool_receipt(service).empty());
  fake::del(page);
 }
 unsigned presence_navigation=0;fake::Node*presence_page=nullptr;
 std::vector<fake::Node*>presence_pages;
 presence_runtime.set_stock_navigation([&](const char*name){
  assert(std::string(name)=="filament_page");++presence_navigation;
  if(presence_page)presence_page->flags|=1;
  presence_page=fake::make(fake::screen);presence_pages.push_back(presence_page);
  auto*content=fake::make(presence_page);content->w=670;content->h=340;
  auto*actions=fake::make(content);auto*tips=fake::make(content);StockFilamentWidgets w;w.content=content;w.count=4;
  for(auto&slot:w.slots){slot.card=fake::make(content);slot.number=fake::make(slot.card);slot.colour=fake::make(slot.card);slot.material=fake::make(slot.card);slot.material_label=fake::make(slot.material);}
  RuntimeReceiptTest::attach(presence_runtime,w,presence_page,actions,tips);
 });
 RuntimeReceiptTest::adoption_status(presence_runtime,data,http.ace,port.now);
 presence_runtime.request(7);presence_runtime.gui_step();assert(presence_navigation==1);
 auto*owned_picker=fake::make(fake::screen);auto*unrelated_modal=fake::make(fake::screen);RuntimeReceiptTest::picker(presence_runtime,owned_picker);
 auto absent=data;absent["owner"]="standalone";absent["fresh"]=false;
 RuntimeReceiptTest::adoption_status(presence_runtime,absent,Json::object(),port.now);presence_runtime.gui_step();assert(presence_navigation==1&&owned_picker->live);
 absent["fresh"]=true;RuntimeReceiptTest::adoption_status(presence_runtime,absent,Json::object(),port.now);presence_runtime.gui_step();assert(presence_navigation==2&&!owned_picker->live&&unrelated_modal->live);
 fake::del(unrelated_modal);
 presence_runtime.gui_step();assert(presence_navigation==2); // no reconstruction loop
 presence_page->flags|=1;RuntimeReceiptTest::adoption_status(presence_runtime,data,http.ace,port.now);presence_runtime.gui_step();assert(presence_navigation==2);
 presence_page->flags&=~1U;presence_runtime.gui_step();assert(presence_navigation==3);
 // Real stock-page entry -> slot card -> original colour modal -> typed save.
 // Two slots share a head: the saved address must remain the selected slot.
 auto colour_data=data;colour_data["session"]="colour-session";colour_data["job"]["state"]="idle";
 colour_data["sources"][1]["head"]=colour_data["sources"][0]["head"];
 auto colour_raw=http.ace;
 colour_raw["management"]["units"]["ace-1"]=Json::object();
 colour_raw["management"]["source_settings"]["ace-1:0"]=Json::object();
 colour_raw["management"]["identity_settings"]["ace-1:0"]=colour_raw["management"]["identity_settings"]["h0"];
 RuntimeReceiptTest::adoption_status(presence_runtime,colour_data,colour_raw,port.now);presence_runtime.gui_step();
 auto page_button=[&](const std::string&prefix){
  for(const auto&node:fake::nodes)if(node->live&&node->text.compare(0,prefix.size(),prefix)==0){
   for(auto*p=node->parent;p;p=p->parent)if(p==presence_page)return node->parent;
  }
  return static_cast<fake::Node*>(nullptr);
 };
 // Toolhead identity entry follows the loaded source, even when two slots
 // share its head. It must not select the first matching physical head.
 auto tool_identity_data=colour_data;
 const auto loaded_source=tool_identity_data["sources"][1];
 for(auto&h:tool_identity_data["heads"])if(h.value("id","")==loaded_source.value("head",""))
  h["loaded"]={{"state","loaded"},{"source",loaded_source.at("id")},{"identity",loaded_source.at("identity")}};
 RuntimeReceiptTest::adoption_status(presence_runtime,tool_identity_data,colour_raw,port.now);
 presence_runtime.request(9);presence_runtime.gui_step();
 assert(RuntimeReceiptTest::ace_source(presence_runtime).value("id","")==loaded_source.value("id",""));
 auto*identity_back=page_button("BACK");assert(identity_back);
 const auto return_navigation=presence_navigation;fake::send(identity_back,7);presence_runtime.gui_step();
 assert(presence_navigation==return_navigation+1&&page_button("Toolhead management"));

 for(auto&h:tool_identity_data["heads"])if(h.value("id","")==loaded_source.value("head",""))h["loaded"]={{"state","empty"}};
 RuntimeReceiptTest::adoption_status(presence_runtime,tool_identity_data,colour_raw,port.now);
 presence_runtime.request(9);presence_runtime.gui_step();
 assert(RuntimeReceiptTest::ace_source(presence_runtime).is_null()); // choose explicitly
 auto single_source_data=tool_identity_data;
 single_source_data["sources"]=Json::array({loaded_source});
 RuntimeReceiptTest::adoption_status(presence_runtime,single_source_data,colour_raw,port.now);
 presence_runtime.request(9);presence_runtime.gui_step();
 assert(RuntimeReceiptTest::ace_source(presence_runtime).value("id","")==loaded_source.value("id",""));
 for(auto&h:single_source_data["heads"])if(h.value("id","")==loaded_source.value("head",""))h["loaded"]={{"state","unknown"}};
 RuntimeReceiptTest::adoption_status(presence_runtime,single_source_data,colour_raw,port.now);
 presence_runtime.request(9);presence_runtime.gui_step();assert(RuntimeReceiptTest::ace_source(presence_runtime).is_null());
 single_source_data["fresh"]=false;
 RuntimeReceiptTest::adoption_status(presence_runtime,single_source_data,colour_raw,port.now);
 const auto stale_navigation=presence_navigation;presence_runtime.request(9);presence_runtime.gui_step();assert(presence_navigation==stale_navigation);
 RuntimeReceiptTest::adoption_status(presence_runtime,colour_data,colour_raw,port.now);
 presence_runtime.request(7);presence_runtime.gui_step();
 auto*source_card=page_button("Slot 1");assert(source_card);fake::send(source_card,7);presence_runtime.gui_step();
 fake::Node*slot_edit=nullptr;for(const auto&node:fake::nodes)if(node->live&&node->text=="Edit")for(auto*p=node->parent;p;p=p->parent)if(p==presence_page)slot_edit=node->parent;assert(slot_edit);fake::send(slot_edit,7);presence_runtime.gui_step();
 fake::Node*colour_button=nullptr;
 for(const auto&node:fake::nodes)if(node->live&&node->w==88&&node->h==48)for(auto*p=node->parent;p;p=p->parent)if(p==presence_page)colour_button=node.get();
 assert(colour_button);
 // A refused tap says why in the editor itself (WM-74 printer check).
 RuntimeReceiptTest::edit_receipt_set(presence_runtime,"earlier-save");
 fake::send(colour_button,7);presence_runtime.gui_step();
 assert(!presence_runtime.stock_picker_modal());
 {bool said=false;for(const auto&n:fake::nodes)if(n->live&&n->text=="Wait for the filament settings to finish saving.")for(auto*p=n->parent;p;p=p->parent)if(p==presence_page&&lv::shown_chain(n.get(),false))said=true;assert(said);}
 RuntimeReceiptTest::edit_receipt_set(presence_runtime,"");
 for(const auto&node:fake::nodes)if(node->live&&node->w==88&&node->h==48)for(auto*p=node->parent;p;p=p->parent)if(p==presence_page)colour_button=node.get();
 fake::send(colour_button,7);
 auto*actual_modal=static_cast<fake::Node*>(presence_runtime.stock_picker_modal());assert(actual_modal&&actual_modal->parent==presence_page);
 fake::Node*white=nullptr;for(auto*child:actual_modal->children)if(child->background_color==0xffffffffU&&child->y==280)white=child;
 assert(white);fake::send(white,7);assert(!actual_modal->live);presence_runtime.gui_step();
 assert(!RuntimeReceiptTest::pending(presence_runtime,false)); // draft only
 auto*save_colour=page_button("SAVE");assert(save_colour);fake::send(save_colour,7);presence_runtime.gui_step();
 assert(RuntimeReceiptTest::pending(presence_runtime,false));
 auto colour_request=presence_channel.take();
 assert(colour_request.command.find("UNIT=\"ace-1\" SLOT=0")!=std::string::npos);
 assert(colour_request.command.find("COLOR=")!=std::string::npos);
 const auto colour_ticket=std::to_string(colour_request.ticket);
 presence_channel.settle(colour_request.ticket);
 // An acknowledgement alone cannot turn an unchanged source into a saved one.
 RuntimeReceiptTest::observe(presence_runtime,colour_ticket);presence_runtime.gui_step();
 assert(RuntimeReceiptTest::pending(presence_runtime,false));
 colour_data["sources"][0]["identity"]["color"]="#FFFFFF";
 colour_data["receipts"]={{colour_ticket,{{"state","complete"},{"message","Confirmed"}}}};
 RuntimeReceiptTest::adoption_status(presence_runtime,colour_data,colour_raw,port.now);presence_runtime.gui_step();
 assert(!RuntimeReceiptTest::pending(presence_runtime,false));
 assert(!page_button("Filament settings saved.")&&!page_button("SAVE"));
 // openACE clear filament through the same editor: a material change keeps
 // the slot clear (COLOR=FFFFFF00); a colour picked afterwards is opaque.
 {
  colour_data["sources"][0]["identity"]["transparent"]=true;colour_data["receipts"]=Json::object();
  RuntimeReceiptTest::adoption_status(presence_runtime,colour_data,colour_raw,port.now);presence_runtime.gui_step();
  auto edit_slot=[&]{
   fake::send(page_button("Slot 1"),7);presence_runtime.gui_step();
   fake::Node*edit=nullptr;for(const auto&node:fake::nodes)if(node->live&&node->text=="Edit")for(auto*p=node->parent;p;p=p->parent)if(p==presence_page)edit=node->parent;
   assert(edit);fake::send(edit,7);presence_runtime.gui_step();
  };
  edit_slot();assert(page_button("Clear"));
  fake::Node*material=nullptr;for(const auto&node:fake::nodes)if(node->live&&node->options.find("PLA\nPETG")==0)for(auto*p=node->parent;p;p=p->parent)if(p==presence_page)material=node.get();
  assert(material);fake::send(material,31);material->selected=1;fake::send(material,28);presence_runtime.gui_step();
  fake::send(page_button("SAVE"),7);presence_runtime.gui_step();
  auto clear_request=presence_channel.take();
  assert(clear_request.command.find("MATERIAL=\"PETG\"")!=std::string::npos&&clear_request.command.find(" COLOR=FFFFFF00 ")!=std::string::npos);
  presence_channel.settle(clear_request.ticket);
  colour_data["sources"][0]["identity"]["material"]="PETG";colour_data["sources"][0]["identity"].erase("nozzle_temp");
  colour_data["receipts"]={{std::to_string(clear_request.ticket),{{"state","complete"},{"message","Confirmed"}}}};
  RuntimeReceiptTest::adoption_status(presence_runtime,colour_data,colour_raw,port.now);presence_runtime.gui_step();
  assert(!RuntimeReceiptTest::pending(presence_runtime,false));
  if(!page_button("Slot 1")){fake::send(page_button("BACK"),7);presence_runtime.gui_step();}
  edit_slot();
  fake::Node*swatch=nullptr;for(const auto&node:fake::nodes)if(node->live&&node->w==88&&node->h==48)for(auto*p=node->parent;p;p=p->parent)if(p==presence_page)swatch=node.get();
  assert(swatch&&!swatch->children.empty()); // the clear checker
  fake::send(swatch,7);
  auto*modal=static_cast<fake::Node*>(presence_runtime.stock_picker_modal());assert(modal);
  fake::Node*white=nullptr;for(auto*child:modal->children)if(child->background_color==0xffffffffU&&child->y==280)white=child;
  assert(white);fake::send(white,7);presence_runtime.gui_step();
  assert(!page_button("Clear")&&page_button("#ffffff"));
  fake::send(page_button("SAVE"),7);presence_runtime.gui_step();
  auto opaque_request=presence_channel.take();
  assert(opaque_request.command.find(" COLOR=FFFFFF ")!=std::string::npos);
  presence_channel.settle(opaque_request.ticket);
  colour_data["sources"][0]["identity"].erase("transparent");
  colour_data["receipts"]={{std::to_string(opaque_request.ticket),{{"state","complete"},{"message","Confirmed"}}}};
  RuntimeReceiptTest::adoption_status(presence_runtime,colour_data,colour_raw,port.now);presence_runtime.gui_step();
  assert(!RuntimeReceiptTest::pending(presence_runtime,false));
  if(!page_button("Edit unit")){fake::send(page_button("BACK"),7);presence_runtime.gui_step();}
 }
 // Save the stock unit editor through the typed rename backend, with exact readback.
 fake::send(page_button("Edit unit"),7);presence_runtime.gui_step();
 const auto unit_before=RuntimeReceiptTest::unit_draft(presence_runtime);assert(unit_before.is_object());
 const auto unit_id=unit_before.at("id").get<std::string>();
 colour_raw["default_tool_map"]=Json::object();colour_raw["management"]["source_settings"]=Json::object();
 int route_index=0;
 for(const auto&source:colour_data["sources"])if(source.value("unit","")==unit_id){
  const auto source_id=source.at("id").get<std::string>();
  colour_raw["management"]["source_settings"][source_id]=Json::object();
  const auto assigned=unit_before.at("assignments").value(source_id,"");
  if(!assigned.empty())colour_raw["default_tool_map"][std::to_string(route_index++)]={{"unit",unit_id},{"slot",source.at("slot")},{"head",assigned}};
 }
 RuntimeReceiptTest::adoption_status(presence_runtime,colour_data,colour_raw,port.now);presence_runtime.gui_step();
 assert(RuntimeReceiptTest::rename(presence_runtime,"Front ACE"));presence_runtime.gui_step();
 auto*unit_save=page_button("SAVE");assert(unit_save);fake::send(unit_save,7);
 assert(RuntimeReceiptTest::pending(presence_runtime,false));
 fake::send(unit_save,7); // Duplicate click cannot replace the pending operation.
 auto rename_request=presence_channel.take();assert(rename_request.command=="OPENACE_RENAME_UNIT UNIT=\""+unit_id+"\" NAME=\"Front ACE\"");
 presence_channel.settle(rename_request.ticket);
 const auto rename_ticket=std::to_string(rename_request.ticket);
 RuntimeReceiptTest::observe(presence_runtime,rename_ticket);presence_runtime.gui_step();
 assert(RuntimeReceiptTest::pending(presence_runtime,false));assert(RuntimeReceiptTest::unit_draft(presence_runtime).is_object());
 colour_data["receipts"]={{rename_ticket,{{"state","complete"},{"message","Confirmed"}}}};
 for(auto&unit:colour_data["units"])if(unit["id"]==unit_id)unit["name"]="Front ACE";
 auto wrong_assignment=colour_data;
 for(auto&unit:wrong_assignment["units"])if(unit["id"]==unit_id)unit["assignments"]=Json::object();
 RuntimeReceiptTest::adoption_status(presence_runtime,wrong_assignment,colour_raw,port.now);presence_runtime.gui_step();assert(RuntimeReceiptTest::pending(presence_runtime,false));
 RuntimeReceiptTest::adoption_status(presence_runtime,colour_data,colour_raw,port.now);presence_runtime.gui_step();
 assert(!RuntimeReceiptTest::pending(presence_runtime,false));assert(RuntimeReceiptTest::unit_draft(presence_runtime).is_null());
 // Route the actual stock Save event through the helper command and then
 // reconcile its durable, correlated whole-table result.
 colour_data["capabilities"]["save_assignments"]=true;colour_data["tool_map_session"]="mapping-helper";
 colour_raw["capabilities"]["max_virtual_tools"]=32;
 colour_raw["management"]["units"][unit_id]=Json::object();
 colour_raw["units"]=Json::array({{{"id",unit_id},{"name","Front ACE"}}});
 colour_data["ace_session"]=colour_raw.at("session_id");colour_data["ace_config_revision"]=colour_raw.at("config_revision");
 colour_data["tool_map_capacity"]=32;colour_data["tool_map_table"]=colour_raw.at("default_tool_map");
 auto mapping_caption=[&](const std::string&text){
  for(const auto&node:fake::nodes)if(node->live&&node->text==text&&node->parent){
   bool shown=true,on_page=false;for(auto*p=node->parent;p;p=p->parent){if(p->flags&1)shown=false;if(p==presence_page)on_page=true;}
   if(shown&&on_page)return node.get();
  }
  return static_cast<fake::Node*>(nullptr);
 };
 auto mapping_tap=[&](const std::string&text){
  auto*caption=mapping_caption(text);
  if(!caption)throw std::runtime_error("Missing visible mapping control: "+text);
  fake::send(caption->parent,7);
 };
 RuntimeReceiptTest::adoption_status(presence_runtime,colour_data,colour_raw,port.now);presence_runtime.gui_step();
 mapping_tap("Edit unit");presence_runtime.gui_step();
 mapping_tap("All slots to one head");presence_runtime.gui_step();
 mapping_tap("Head 2");presence_runtime.gui_step();
 const auto mapping_draft=RuntimeReceiptTest::unit_draft(presence_runtime);
 mapping_tap("SAVE");assert(RuntimeReceiptTest::pending(presence_runtime,false));
 const auto mapping_request=presence_channel.take();
 assert(mapping_request.command.find("WMP_TOOL_MAP_APPLY SESSION=mapping-helper ID=map-")==0);
 presence_channel.settle(mapping_request.ticket);
 const auto mapping_operation=RuntimeReceiptTest::edit_operation(presence_runtime);
 assert(mapping_operation["action"]=="save_assignments");
 const auto&edit=mapping_request.request.at("edit");
 auto early_delivery=std::make_shared<wmp_openace::UiSnapshot>(wmp_openace::View{},0,wmp_openace::Delivery{},2,nullptr,std::string());
 early_delivery->delivery.ticket=mapping_request.ticket;
 early_delivery->delivery.outcome=wmp_openace::Delivery::Replied;
 early_delivery->delivery.status_generation=1;
 RuntimeReceiptTest::reconcile(presence_runtime,colour_data,early_delivery,mapping_operation);
 assert(colour_data["receipts"][std::to_string(mapping_request.ticket)]["state"]=="pending");
 RuntimeReceiptTest::adoption_status(presence_runtime,colour_data,colour_raw,port.now);presence_runtime.gui_step();
 assert(RuntimeReceiptTest::pending(presence_runtime,false));
 const int mapping_revision=colour_raw.at("config_revision").get<int>()+1;
 colour_data["tool_map_table"]=edit.at("after");colour_data["ace_config_revision"]=mapping_revision;
 colour_data["tool_map_operation"]={{"id",mapping_request.request["id"]},{"session","mapping-helper"},{"request",edit},{"state","complete"},{"config_revision",mapping_revision}};
 for(auto&unit:colour_data["units"])if(unit["id"]==unit_id)unit["assignments"]=mapping_draft.at("assignments");
 colour_raw["default_tool_map"]=edit.at("after");colour_raw["config_revision"]=mapping_revision;
 auto mapping_delivery=std::make_shared<wmp_openace::UiSnapshot>(wmp_openace::View{},0,wmp_openace::Delivery{},2,nullptr,std::string());
 mapping_delivery->delivery.ticket=mapping_request.ticket;mapping_delivery->delivery.outcome=wmp_openace::Delivery::Unknown;mapping_delivery->delivery.status_generation=1;
 RuntimeReceiptTest::reconcile(presence_runtime,colour_data,mapping_delivery,mapping_operation);
 assert(colour_data["receipts"][std::to_string(mapping_request.ticket)]["state"]=="complete");
 RuntimeReceiptTest::adoption_status(presence_runtime,colour_data,colour_raw,port.now);presence_runtime.gui_step();
 assert(!RuntimeReceiptTest::pending(presence_runtime,false)&&
        RuntimeReceiptTest::unit_draft(presence_runtime).is_null());
 assert(!mapping_caption("Slot assignments saved."));
 {
  const auto saved_data=colour_data,saved_raw=colour_raw;
  colour_data["capabilities"]["remove_unit"]=true;
  colour_raw["unit_remove_unmap"]=true;
  RuntimeReceiptTest::adoption_status(presence_runtime,colour_data,colour_raw,port.now);presence_runtime.gui_step();
  mapping_tap("Edit unit");presence_runtime.gui_step();
  assert(!mapping_caption("Slot assignments saved."));
  mapping_tap("Remove");presence_runtime.gui_step();mapping_tap("Confirm");
  assert(RuntimeReceiptTest::pending(presence_runtime,false));
  const auto removal=presence_channel.take();presence_channel.settle(removal.ticket);
  assert(removal.command=="OPENACE_UNIT_REMOVE UNIT="+wmp_openace::safe_gcode_literal(unit_id)+" UNMAP=1");
  assert(removal.request.at("unit")==unit_id);
  const auto operation=RuntimeReceiptTest::edit_operation(presence_runtime);assert(operation["action"]=="remove_unit");
  auto delivery=std::make_shared<wmp_openace::UiSnapshot>(wmp_openace::View{},0,wmp_openace::Delivery{},2,nullptr,std::string());
  delivery->delivery.ticket=removal.ticket;delivery->delivery.outcome=wmp_openace::Delivery::Unknown;delivery->delivery.status_generation=1;
  colour_data["units"]=Json::array();
  RuntimeReceiptTest::reconcile(presence_runtime,colour_data,delivery,operation);
  assert(colour_data["receipts"][std::to_string(removal.ticket)]["state"]=="complete");
  RuntimeReceiptTest::adoption_status(presence_runtime,colour_data,colour_raw,port.now);presence_runtime.gui_step();
  assert(!RuntimeReceiptTest::pending(presence_runtime,false)&&RuntimeReceiptTest::unit_draft(presence_runtime).is_null());
  colour_data=saved_data;colour_raw=saved_raw;
  RuntimeReceiptTest::adoption_status(presence_runtime,colour_data,colour_raw,port.now);presence_runtime.gui_step();
 }
 fake::send(page_button("Edit unit"),7);presence_runtime.gui_step();
 assert(RuntimeReceiptTest::rename(presence_runtime,"Rear ACE"));presence_runtime.gui_step();
 auto paused_unit=colour_data;paused_unit["job"]["state"]="paused";
 RuntimeReceiptTest::adoption_status(presence_runtime,paused_unit,colour_raw,port.now);presence_runtime.gui_step();
 fake::send(page_button("SAVE"),7);assert(!RuntimeReceiptTest::pending(presence_runtime,false));
 RuntimeReceiptTest::adoption_status(presence_runtime,colour_data,colour_raw,port.now);presence_runtime.gui_step();
 fake::send(page_button("SAVE"),7);assert(RuntimeReceiptTest::pending(presence_runtime,false));
 auto uncertain_rename=presence_channel.take();presence_channel.settle(uncertain_rename.ticket);
 const auto uncertain_ticket=std::to_string(uncertain_rename.ticket);
 colour_data["receipts"]={{uncertain_ticket,{{"state","unknown"},{"message","Delivery uncertain"}}}};
 RuntimeReceiptTest::adoption_status(presence_runtime,colour_data,colour_raw,port.now);presence_runtime.gui_step();
 fake::send(page_button("SAVE"),7);assert(RuntimeReceiptTest::pending(presence_runtime,false));
 auto changed_session=colour_data;changed_session["session"]="another-session";
 for(auto&unit:changed_session["units"])if(unit["id"]==unit_id)unit["name"]="Rear ACE";
 changed_session["receipts"][uncertain_ticket]["state"]="complete";
 RuntimeReceiptTest::adoption_status(presence_runtime,changed_session,colour_raw,port.now);presence_runtime.gui_step();
 assert(!RuntimeReceiptTest::pending(presence_runtime,false));assert(RuntimeReceiptTest::unit_draft(presence_runtime).is_null());
 assert(RuntimeReceiptTest::edit_operation(presence_runtime)["state"]=="unknown");
 for(auto*page:presence_pages)fake::del(page);

 // Exercise the real native adapter, including DELETE token capture and scoped
 // stock callback interception. Native capture uses these same attach/tick paths.
 StockFilamentNative stock_native;
 auto stock_page=fake::make(fake::screen);auto stock_panel=fake::make(stock_page);
 stock_panel->w=670;stock_panel->h=340;
 auto actions=fake::make(stock_panel);auto action_button=fake::make(actions);
 auto tips=fake::make(stock_panel);StockFilamentWidgets widgets;
 widgets.content=stock_panel;widgets.count=4;
 for(auto&s:widgets.slots){s.card=fake::make(stock_panel);s.number=fake::make(s.card);
  s.colour=fake::make(s.card);s.material=fake::make(s.card);s.material_label=fake::make(s.material);}
 const auto allocation_count=fake::nodes.size();
 stock_native.attach(widgets,stock_page,actions,tips);
 assert(actions->flags&1); // motion row is inhibited before the first timer tick
 fake::Event early_motion{action_button,7,nullptr};assert(stock_native.intercept(&early_motion));
 stock_native.tick(false,true);assert(actions->flags&1); // geometry not yet migrated
 stock_native.tick(true,true);assert(actions->flags&1);assert(tips->text=="Filament settings");
 assert(fake::nodes.size()==allocation_count); // Navigation now lives in the shared Tools tab.
 fake::Event head_select{static_cast<fake::Node*>(widgets.slots[2].card),7,reinterpret_cast<void*>(6)};
 assert(!stock_native.intercept(&head_select));
 stock_native.tool_data(Json::object(),10,220);
 for(std::uintptr_t code=0;code<4;++code){fake::Event e{action_button,7,reinterpret_cast<void*>(code)};assert(stock_native.intercept(&e));}
 fake::Event colour_event{static_cast<fake::Node*>(widgets.slots[0].colour),7,reinterpret_cast<void*>(8)};
 assert(!stock_native.intercept(&colour_event)); // current stock editor retained
 unsigned picked=99;bool allow=false;
 stock_native.material_entry([&](unsigned head){picked=head;return allow;});
 fake::Event material_event{static_cast<fake::Node*>(widgets.slots[2].material),7,reinterpret_cast<void*>(14)};
 assert(stock_native.intercept(&material_event)&&picked==2);
 allow=true;assert(!stock_native.intercept(&material_event)); // original draws picker
 stock_native.material_labels({{"PLA","PETG","ASA","PC"}});
 stock_native.message("Filament settings confirmed.");stock_native.tick(true,true);
 assert(static_cast<fake::Node*>(widgets.slots[2].material_label)->text=="ASA");
 assert(tips->text=="Filament settings confirmed.");
 stock_native.colour_entry([&](unsigned head){picked=head;return allow;});
 allow=false;assert(stock_native.intercept(&colour_event)&&picked==0);
 allow=true;assert(!stock_native.intercept(&colour_event));
 stock_native.colour_sources({{"stock-white.bin",nullptr,"stock-red.bin",nullptr}});
 stock_native.tick(true,true);
 assert(static_cast<fake::Node*>(widgets.slots[0].colour)->image=="stock-white.bin");
 assert(static_cast<fake::Node*>(widgets.slots[2].colour)->image=="stock-red.bin");
 stock_native.colour_tints({{0xff123456U,0,0xff000000U,0}});stock_native.tick(true,true);
 auto*swatch=static_cast<fake::Node*>(widgets.slots[0].colour);
 assert(swatch->tint[0]==0xff123456U&&swatch->tint[1]==0xff123456U);
 assert(swatch->tint_opa[0]==255&&swatch->tint_opa[1]==255);
 stock_native.colour_tints({{0,0,0,0}});stock_native.tick(true,true);
 assert(swatch->tint_opa[0]==0&&swatch->tint_opa[1]==0);
 assert(fake::nodes.size()==allocation_count);
 fake::Node*import_button=nullptr;
 for(const auto&node:fake::nodes)if(node->live&&node->text=="Import profiles"&&node->parent->parent==stock_panel)import_button=node->parent;
 assert(!import_button&&!stock_native.import_active());
 assert(!stock_native.intercept(&colour_event));
 stock_native.tick(false,false);assert(stock_native.intercept(&colour_event));
 stock_native.tick(false,false);
 assert(tips->text=="Printer status unavailable");
 fake::Event other_page{retained,7,nullptr};assert(!stock_native.intercept(&other_page));
 fake::Event nonclick{action_button,1,nullptr};assert(!stock_native.intercept(&nonclick));
 // Old stock modals cannot send edits into the newer modal's draft.
 StockPickerLifetime picker;
 auto*failed_picker=fake::make(fake::screen);auto*foreign_picker=fake::make(fake::screen);
 fake::fail_binding=true;assert(!picker.bind_owned(failed_picker));fake::fail_binding=false;
 assert(!failed_picker->live&&foreign_picker->live&&!picker.modal());fake::del(foreign_picker);

 auto*old_modal=fake::make(fake::screen);auto*old_choice=fake::make(old_modal);
 auto*new_modal=fake::make(fake::screen);auto*new_choice=fake::make(new_modal);
 assert(picker.bind(old_modal)&&picker.accepts(old_choice));
 assert(picker.bind(new_modal)&&!picker.accepts(old_choice)&&picker.accepts(new_choice));
 fake::del(old_modal);assert(picker.modal()==new_modal&&picker.accepts(new_choice));
 picker.retire();assert(!picker.accepts(new_choice));
 assert(picker.bind(new_modal));fake::del(new_modal);assert(!picker.modal());
 const auto before_brands=fake::nodes.size();
 // Only brand adds widgets: four selectors inside the existing cards.
 unsigned brand_head=99,brand_saves=0;std::string selected_brand;
 stock_native.brand_controls().begin=[&](unsigned h){brand_head=h;return true;};
 stock_native.brand_controls().choose=[&](unsigned h,const std::string&v){assert(h==1);++brand_saves;selected_brand=v;};
 // The full Orca catalogue reaches the widget without the former 32-row cap.
 const auto full_brands=native::filament_brands(Json::array()).get<std::vector<std::string>>();
 stock_native.brands({{"Generic","Sunlu","Generic","Generic"}},full_brands);stock_native.tick(true,true);
 auto*full_brand=static_cast<fake::Node*>(widgets.slots[1].card)->children.back();
 const auto full_options=brand_choices(full_brands,"Sunlu");
 std::string full_text;for(const auto&name:full_options){if(!full_text.empty())full_text+='\n';full_text+=name;}
 assert(full_options.size()>100&&full_options.back()=="Zyltech");
 assert(full_brand->options==full_text&&full_options.at(full_brand->selected)=="Sunlu");
 stock_native.brands({{"Generic","Example","Generic","Generic"}},{"Example","Generic","Other"});
 stock_native.tick(true,true);
 auto*brand=static_cast<fake::Node*>(widgets.slots[1].card)->children.back();
 assert(brand->parent==widgets.slots[1].card&&brand->options=="Example\nGeneric\nOther");
 assert(brand->styles==std::vector<std::uintptr_t>({0x463c8e8,0x463c8f8}));
 assert(brand->y>=164&&brand->y+brand->h<=brand->parent->h);
 assert(fake::nodes.size()==before_brands+4);
 brand->parent->inset_x=2;brand->parent->inset_y=2;stock_native.tick(true,true);
 assert(brand->y>=172&&brand->y+brand->h<=fake::height(brand->parent));
 brand->parent->inset_y=60;stock_native.tick(true,true);assert(brand->flags&1);
 brand->parent->inset_y=2;stock_native.tick(true,true);assert(!(brand->flags&1));
 brand->open=true;fake::send(brand,31);assert(brand_head==1);
 stock_native.brands({{"Generic","Example","Generic","Generic"}},{"Changed"});stock_native.tick(true,true);
 assert(brand->options=="Example\nGeneric\nOther"); // freeze while picker is open
 brand->selected=2;fake::send(brand,28);fake::send(brand,28);
 assert(brand_saves==1&&selected_brand=="Other");
 brand->open=false;stock_native.tick(true,true);assert(brand->options=="Changed\nExample\nGeneric");
 brand->open=true;fake::send(brand,31);stock_native.tick(false,true);brand->selected=0;fake::send(brand,28);
 assert(brand_saves==1&&(brand->state&128));
 // The selected-head identity view reflows the same stock card and pickers.
 stock_native.identity_head(2);stock_native.tick(true,true);
 for(unsigned i=0;i<4;++i)assert(bool(static_cast<fake::Node*>(widgets.slots[i].card)->flags&1)==(i!=2));
 assert(static_cast<fake::Node*>(widgets.slots[2].card)->w==280);
 assert(static_cast<fake::Node*>(widgets.slots[2].material)->w==264);
 assert(tips->text=="Head 3 - filament settings");
 assert(stock_native.intercept(&colour_event)); // old other-head click cannot open its picker
 assert(!stock_native.intercept(&material_event)); // selected head retains its stock picker
 stock_native.brand_controls().retire();brand->open=true;fake::send(brand,31);brand->selected=0;fake::send(brand,28);
 assert(brand_saves==1); // retired page dropdown cannot start or commit another edit
 fake::del(stock_page); // real adapter DELETE callback retires binding
 assert(!stock_native.intercept(&colour_event));
 {
  StockProfileImport view;auto*parent=fake::make(fake::screen);parent->w=670;parent->h=340;
  Json snapshot={{"owner","standalone"},{"fresh",true},{"capabilities",{{"profile_import",true}}}};
  std::vector<std::pair<std::string,std::string>>requests;
  view.requested=[&](const std::string&a,const std::string&v){requests.push_back({a,v});return Receipt{"import-"+std::to_string(requests.size()),"pending",""};};
  view.update(snapshot);assert(view.show(parent));assert(requests.size()==1&&requests.back().first=="scan");
  auto find=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text)for(auto*p=n->parent;p;p=p->parent)if(p==parent)return n->parent;return static_cast<fake::Node*>(nullptr);};
  assert(find("Reading USB profiles...")&&!find("Saving profiles..."));
  {// Frame: a full-content panel in the stock card style holding the FormPage inset by 8 px.
   auto*form=find("Import from USB");auto*frame=form->parent;
   assert(parent->children.size()==1&&frame->parent==parent&&frame->children.size()==1&&frame->children[0]==form);
   assert(frame->x==0&&frame->y==0&&frame->w==670&&frame->h==340&&frame->background_color==lv::theme::panel&&frame->background_opacity==255);
   assert(std::find(frame->styles.begin(),frame->styles.end(),std::uintptr_t(0x463c8d8))!=frame->styles.end());
   assert(form->x==8&&form->y==8&&form->w==654&&form->h==324);
   assert(std::find(form->styles.begin(),form->styles.end(),std::uintptr_t(0x463c8f8))!=form->styles.end());
   assert(find("REFRESH")&&find("REFRESH")->parent==form&&find("BACK")->parent==form);}
  snapshot["profile_import"]={{"id","import-1"},{"state","files"},{"files",Json::array({{{"id",std::string(64,'a')},{"name","PLA.json"}}})}};
  view.update(snapshot);assert(find("PLA.json"));fake::send(find("PLA.json"),7);assert(requests.back().first=="review");assert(find("Reading USB profiles...")&&!find("Saving profiles..."));
  snapshot["profile_import"]={{"id","import-2"},{"state","review"},{"name","PLA.json"},{"token",std::string(48,'b')},{"profiles",Json::array({{{"name","My PLA"},{"identity",{{"brand","Example"},{"material","PLA"},{"nozzle_temp",220}}}}})}};
  view.update(snapshot);auto*save=find("SAVE");assert(save&&!(save->state&128));assert(requests.size()==2);fake::send(save,7);
  assert(requests.size()==3&&requests.back().first=="save"&&requests.back().second==std::string(48,'b'));
  assert(find("BACK")&&find("Saving profiles...")&&!find("Reading USB profiles..."));
  snapshot["profile_import"]={{"id","import-3"},{"state","saved"},{"count",1}};view.update(snapshot);
  assert(!view.active());fake::del(parent);
 }
 // Older helpers and ACE ownership cannot dispatch standalone imports.
 for(bool ace_enabled:{false,true}){
  StockFilamentNative imports;auto*page=fake::make(fake::screen);auto*content=fake::make(page);content->w=670;content->h=340;
  auto*actions=fake::make(content);auto*tips=fake::make(content);StockFilamentWidgets view;view.content=content;view.count=4;
  for(auto&slot:view.slots){slot.card=fake::make(content);slot.number=fake::make(slot.card);slot.colour=fake::make(slot.card);slot.material=fake::make(slot.card);slot.material_label=fake::make(slot.material);}
  imports.ace_mode(ace_enabled);imports.tool_data(data,10,220);imports.attach(view,page,actions,tips);imports.tick(true,true);
  auto find=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text)for(auto*p=n->parent;p;p=p->parent)if(p==content)return n->parent;return static_cast<fake::Node*>(nullptr);};
  assert(!find("Import profiles")&&!imports.import_active());
  if(ace_enabled){
   unsigned finishes=0;imports.onboarding(true);imports.finish_setup=[&](){++finishes;imports.onboarding(false);};imports.tick(true,true);
   auto*finish=find("FINISH");assert(finish&&!(finish->flags&1));
   imports.tick(false,true);fake::send(finish,7);assert(finishes==0);
   imports.tick(true,true);page->flags|=1;fake::send(finish,7);assert(finishes==0);page->flags&=~1U;
   fake::send(finish,7);fake::send(finish,7);assert(finishes==1);
   fake::send(find("Edit unit"),7);assert(imports.ace_controls().unit_draft().is_object());
   assert(imports.ace_controls().rename_draft("Unsaved unit name"));
   page->flags|=1;imports.tick(true,true);assert(imports.ace_controls().unit_draft().is_null());
  }
  fake::del(page);

 }
 // Load/Unload confirmations are the plain centred confirm with a full input
 // shield and one line; progress expands in place.
 for(const auto*action:{"load","unload"}){
  fake::DeferredSizes deferred_layout;
  StockFilamentProcedure modal;auto*parent=fake::make(fake::screen);parent->w=800;parent->h=480;
  const bool unload=std::string(action)=="unload";
  Json data={{"owner","standalone"},{"session","compact-session"},{"revision","recipe"},{"identity_revision","identity"},{"fresh",true},
   {"job",{{"state","idle"}}},{"capabilities",{{"load",true},{"unload",true},{"confirm_filament",true}}},
   {"heads",Json::array({{{"id","h2"},{"loaded",{{"state",unload?"loaded":"empty"},{"source","external:h2"}}}}})},
   {"sources",Json::array({{{"id","external:h2"},{"head","h2"},{"available",true},{"name","External"}}})},
   {"procedures",Json::array({{{"head","h2"},{"source","external:h2"},{"action",action},{"revision","recipe"},
    {"token",std::string(64,'a')},{"target_temperature","210"},{"description","Heat and feed"}}})}};
  const std::string long_note=std::string(900,'x')+" End of transition instructions.";data["procedures"][0]["transition_note"]=long_note;
  unsigned submissions=0;modal.submit=[&](FilamentProcedureReview&){++submissions;return Receipt{"compact-result","pending","Heating nozzle"};};
  assert(!modal.open(nullptr,data,"h2",action)&&modal.open_failure()=="Filament page parent is unavailable.");
  parent->w=300;assert(!modal.open(parent,data,"h2",action));
  assert(modal.open_failure().find("width=300, height=480")!=std::string::npos);parent->w=800;
  fake::fail_binding=true;assert(!modal.open(parent,data,"h2",action));fake::fail_binding=false;
  assert(modal.open_failure()=="Filament dialog allocation or event binding failed.");
  assert(modal.open(parent,data,"h2",action));assert(modal.open_failure().empty());auto*root=parent->children.back();
  // The confirmation is a ConfirmDialog over the hidden workspace.
  auto*confirmation=root->children.back();auto*card=confirmation->children.front();
  auto caption=[&](const std::string&text){for(auto*b:root->children)for(auto*l:b->children)if(l->text==text)return b;return static_cast<fake::Node*>(nullptr);};
  auto card_caption=[&](const std::string&text){for(auto*b:card->children)for(auto*l:b->children)if(l->text==text)return b;return static_cast<fake::Node*>(nullptr);};
  assert(root->w==800&&root->h==480&&root->background_opacity==0&&(root->flags&2)&&(root->children.front()->flags&1));
  assert(confirmation->w==800&&confirmation->h==480&&(confirmation->flags&2));
  assert(card->x==48&&card->y==90&&card->w==704&&card->h==300&&card->background_color==0xff282828U);
  auto*cancel=card_caption("Cancel");auto*begin=card_caption(unload?"Unload":"Load");assert(cancel&&begin);
  assert(begin->h==46&&begin->w==135&&cancel->x<begin->x&&begin->children.front()->font_address==MyriadPro_Bold_24);
  assert(card->children.at(0)->font_address==MyriadPro_Bold_24);
  assert(card->children.at(0)->text==std::string(unload?"Unload filament from Head 3?":"Load filament into Head 3?"));
  assert(begin->y>=0&&begin->y+begin->h<=card->h);
  {
   // One line; no recipe or transition internals.
   auto*body=card->children.at(1);
   auto*description=body->children.back();assert(description->label_long_mode==0&&description->w==640&&description->font_address==MyriadPro_Regular_22);
   assert(description->text=="Keep hands out of the printer while it moves.");
   assert(description->text.find("End of transition instructions.")==std::string::npos);
  }
  fake::send(cancel,7);assert(!modal.active()&&submissions==0);
  assert(modal.open(parent,data,"h2",action));root=parent->children.back();confirmation=root->children.back();card=confirmation->children.front();begin=card_caption(unload?"Unload":"Load");
  fake::send(begin,7);fake::send(begin,7);assert(submissions==1);
  assert(root->background_opacity==255&&!confirmation->live&&caption("STOP")->h==34&&caption("CLOSE"));
  // The header is the FormPage's ActionBar: STOP (128) rightmost, CLOSE (104)
  // 8 px to its left, Bold 20 captions in a box inset 4 px.
  {auto*stop=caption("STOP"),*close=caption("CLOSE");
   assert(stop->parent==root&&stop->x==root->w-140&&stop->w==128&&stop->y==0&&close->x==root->w-252&&close->w==104&&close->h==34);
   auto*label=stop->children.front();assert(label->x==4&&label->y==2&&label->w==120&&label->h==26&&label->font_address==MyriadPro_Bold_20);}
  fake::del(parent);
 }
 {
  // Exercise the production slot callbacks, including loaded-source resolution
  // for Unload, through the WM HTTP boundary without a printer connection.
  for(const auto*mode:{"load","unload","save-and-load"}){
   const auto*action=std::string(mode)=="unload"?"unload":"load";
   const bool saved=std::string(mode)=="save-and-load";
   FilamentPort transport;wmp_openace::UiChannel channel;Runtime runtime(transport,port,channel);
   auto*page=fake::make(fake::screen);auto*content=fake::make(page);content->w=670;content->h=340;
   StockFilamentWidgets widgets;widgets.content=content;widgets.count=4;
   for(auto&slot:widgets.slots){slot.card=fake::make(content);slot.number=fake::make(slot.card);slot.colour=fake::make(slot.card);slot.material=fake::make(slot.card);slot.material_label=fake::make(slot.material);}
   RuntimeReceiptTest::attach(runtime,widgets,page,fake::make(content),fake::make(content));
   transport.choices=Json::array({{{"id","public-choice"},{"head","h2"},{"kind","ace"},{"unit","ace0"},{"slot",2},{"label","ACE slot 3"}}});
   transport.choices.push_back({{"id","other-choice"},{"head","h2"},{"kind","ace"},{"unit","ace0"},{"slot",0},{"label","ACE slot 1"}});
   Json current={{"owner","openace"},{"session","ace-session"},{"revision","rev"},{"fresh",true},
    {"filament_service_protocol",1},{"filament_service_session","wm-session"},{"job",{{"state","idle"}}},
    {"heads",Json::array({{{"id","h2"},{"loaded",{{"state",std::string(action)=="load"?"empty":"loaded"},{"source","ace0:2"}}}}})},
    {"sources",Json::array({{{"id","ace0:2"},{"kind","ace"},{"unit","ace0"},{"slot",2},{"head","h2"},{"available",true}}})}};
   RuntimeReceiptTest::tool_context(runtime,current,port.now);
   if(saved){current["paused_filament"]=Json::object();RuntimeReceiptTest::saved_load(runtime,current,current);}
   else if(std::string(action)=="load")RuntimeReceiptTest::slot_load(runtime,"ace0:2");else RuntimeReceiptTest::slot_unload(runtime,"ace0:2");
   assert(RuntimeReceiptTest::procedure_active(runtime)&&transport.executes==0);
   auto find=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text)for(auto*p=n->parent;p;p=p->parent)if(p==content)return n->parent;return static_cast<fake::Node*>(nullptr);};
   RuntimeReceiptTest::filament_deliver(runtime,transport);
   assert(transport.executes==0);RuntimeReceiptTest::filament_deliver(runtime,transport);
   assert(transport.reviews==2&&transport.executes==0);
   // Metadata save opens the current review; every path requires Begin.
   {auto*begin=find(std::string(action)=="load"?"LOAD":"UNLOAD");assert(begin&&!(begin->state&128));fake::send(begin,7);fake::send(begin,7);}
   RuntimeReceiptTest::filament_deliver(runtime,transport);
   assert(transport.executes==1&&transport.record.at("head")=="h2"&&transport.record.at("action")==action);
   assert(RuntimeReceiptTest::tool_receipt(runtime).empty());
   auto*close=find("CLOSE");assert(close&&(close->flags&1));
   fake::send(close,7);
   assert(RuntimeReceiptTest::procedure_active(runtime)&&transport.reviews==2&&transport.executes==1);
   auto*next=find("CONTINUE");assert(next);fake::send(next,7);RuntimeReceiptTest::filament_deliver(runtime,transport);
   assert(transport.continues==1&&!RuntimeReceiptTest::procedure_active(runtime));
   RuntimeReceiptTest::tool_context(runtime,current,port.now);
   RuntimeReceiptTest::tool_action(runtime,"view-operation");
   assert(!RuntimeReceiptTest::procedure_active(runtime)&&transport.executes==1&&transport.continues==1);
   fake::del(page);
  }
  for(const auto*action:{"load","unload"}){
   FilamentServiceClient client;FilamentPort port;StockFilamentProcedure dialog;
   auto*parent=fake::make(fake::screen);parent->w=670;parent->h=340;
   port.choices=Json::array({{{"id","public-choice"},{"head","h2"},{"kind","ace"},{"unit","ace0"},{"slot",2},{"label","ACE slot 3"}}});
   Json current={{"owner","openace"},{"session","ace-session"},{"revision","rev"},{"fresh",true},
    {"filament_service_protocol",1},{"filament_service_session","wm-session"},{"job",{{"state","idle"}}},
    {"heads",Json::array({{{"id","h2"},{"loaded",{{"state",std::string(action)=="load"?"empty":"loaded"}}}}})},
    {"sources",Json::array({{{"id","ace0:2"},{"kind","ace"},{"unit","ace0"},{"slot",2},{"head","h2"},{"available",true}}})}};
   dialog.service=&client;unsigned wakes=0;dialog.wake_service=[&]{++wakes;};
   auto find=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text)for(auto*p=n->parent;p;p=p->parent)if(p==parent)return n->parent;return static_cast<fake::Node*>(nullptr);};
   assert(dialog.open(parent,current,"h2",action,false,"ace0:2"));
   assert(port.executes==0&&wakes==1);client.deliver(port);dialog.update(current);
   auto*begin=find(std::string(action)=="load"?"LOAD":"UNLOAD");assert(begin&&!(begin->state&128));
   fake::send(begin,7);fake::send(begin,7);
   assert((begin->flags&1)&&!find("WAIT")&&(find("CLOSE")->flags&1));
   client.deliver(port);dialog.update(current);
   assert(port.executes==1&&find("CONTINUE")&&!(find("CONTINUE")->flags&1));
   fake::send(find("CONTINUE"),7);client.deliver(port);dialog.update(current);
   assert(port.continues==1&&!dialog.active()&&!find("DONE"));
   fake::del(parent);
  }
  for(const auto*action:{"load","unload"}){
   FilamentServiceClient client;StockFilamentProcedure direct;
   auto*parent=fake::make(fake::screen);parent->w=670;parent->h=340;
   Json current={{"owner","openace"},{"session","ace-session"},{"revision","rev"},{"fresh",true},
    {"filament_service_protocol",1},{"filament_service_session","wm-session"},{"job",{{"state","idle"}}},{"capabilities",{{"load",true},{"unload",true}}},
    {"heads",Json::array({{{"id","h2"},{"loaded",{{"state",std::string(action)=="load"?"empty":"loaded"},{"source","external:h2"}}}}})},
    {"sources",Json::array({{{"id","external:h2"},{"kind","external"},{"head","h2"},{"available",true}}})},
    {"procedures",Json::array({{{"head","h2"},{"source","external:h2"},{"action",action},{"revision","rev"},{"token",std::string(64,'b')},{"description","Existing WM hand-fed procedure"}}})}};
   struct ExistingWM:Backend{unsigned calls=0;std::string unavailable(const std::string&)const override{return "";}Receipt submit(const Request&)override{++calls;return {"direct","pending","WM hand-fed procedure"};}} existing;
   direct.service=&client;direct.submit=[&](FilamentProcedureReview&review){return review.confirm(current,existing);};
   assert(direct.open(parent,current,"h2",action,false,"external:h2"));direct.begin();
   assert(existing.calls==1&&client.state().empty());
   direct.result({{"state","complete"}});
   assert(direct.active()==(std::string(action)=="unload"));
   if(direct.active()){
    bool removal_prompt=false;
    for(const auto&node:fake::nodes)if(node->live&&node->text=="Filament unloaded. Remove it from Head 3.")removal_prompt=true;
    assert(removal_prompt);
   }
   direct.close();fake::del(parent);
  }
  // A Load of another ACE slot on a loaded head is a swap: the confirm names
  // it, Load sends an ordinary openACE Load, and STOP NOW stays live while
  // openACE holds the stop during the swap's feed/staging phase.
  {
   auto*parent=fake::make(fake::screen);parent->w=670;parent->h=340;
   StockFilamentProcedure swap;
   Json current={{"owner","openace"},{"session","ace-session"},{"revision","rev"},{"fresh",true},
    {"job",{{"state","idle"}}},{"capabilities",{{"load",true}}},
    {"heads",Json::array({{{"id","h3"},{"loaded",{{"state","loaded"},{"source","ace0:2"},{"source_label","A3"}}}}})},
    {"sources",Json::array({{{"id","ace0:2"},{"kind","ace"},{"head","h3"},{"label","A3"},{"available",true}},
                            {{"id","ace1:0"},{"kind","ace"},{"head","h3"},{"label","B1"},{"available",true},
                             {"identity",{{"brand","SUNLU"},{"material","PLA"}}}}})}};
   std::string submitted;std::string stopped_now;unsigned stops=0;
   swap.submit=[&](FilamentProcedureReview&review){submitted=review.source().value("id","");return Receipt{"swap-op","pending",""};};
   swap.cancel=[&](const std::string&){++stops;return true;};
   swap.stop_now=[&](const std::string&id){stopped_now=id;return true;};
   const auto find=[&](const std::string&text){
    for(const auto&node:fake::nodes)if(node->live&&node->text==text)
     for(auto*ancestor=node->parent;ancestor;ancestor=ancestor->parent)if(ancestor==parent)return node.get();
    return static_cast<fake::Node*>(nullptr);
   };
   assert(swap.open(parent,current,"h3","load",false,"ace1:0"));
   assert(find("Swap Head 4 from A3 to B1?"));
   auto*begin=find("Load");assert(begin&&!(begin->parent->state&128));
   fake::send(begin->parent,7);assert(submitted=="ace1:0");
   current["filament_operation"]={{"id","swap-op"},{"head","h3"},{"action","load"},{"state","running"}};
   current["openace_progress"]={{"session","ace-session"},{"operation",{{"id","swap-op"},{"head","h3"},{"kind","select"},{"result",nullptr}}}};
   current["receipts"]["swap-op"]={{"state","pending"}};
   swap.update(current);auto*stop=find("STOP");assert(stop&&!(stop->parent->state&128));
   // The step list follows openACE's phases as they advance, with the same
   // status revision (only openace_progress changes).
   {
    const char*keys[]={"position","heat","unload","feed","capture","purge"};
    for(int active=0;active<6;++active){
     auto&phases=current["openace_progress"]["operation"]["phases"];phases=Json::array();
     for(int i=0;i<6;++i)phases.push_back({{"key",keys[i]},{"state",i<active?"done":i==active?"active":"pending"}});
     swap.update(current);
     const std::string label=std::to_string(active+1)+". ";
     fake::Node*row=nullptr;
     for(const auto&n:fake::nodes)if(n->live&&n->text.compare(0,label.size(),label)==0&&n->text_color==0xffff6600U)row=n.get();
     assert(row);
    }
    current["openace_progress"]["operation"].erase("phases");swap.update(current);
   }
   stop=find("STOP");assert(stop&&!(stop->parent->state&128));
   fake::send(stop->parent,7);assert(stops==1);
   current["filament_operation"]["cancel_requested"]=true;current["openace_progress"]["operation"]["stopping"]=true;
   swap.update(current);auto*now=find("STOP NOW");assert(now&&!(now->parent->state&128));
   fake::send(now->parent,7);assert(stopped_now=="swap-op"&&stops==1);
   current["openace_progress"]["operation"].erase("stopping");current["openace_progress"]["operation"]["result"]="stopped";
   current["receipts"]["swap-op"]={{"state","failed"},{"message","Stopped."}};
   swap.update(current);assert(!find("STOP NOW")&&find("DONE"));
   swap.close();fake::del(parent);
  }
  for(bool unloading:{false,true}){
   auto*parent=fake::make(fake::screen);parent->w=670;parent->h=340;
   StockFilamentProcedure confirmation;
   const std::string action=unloading?"unload":"load";
   Json current={{"owner","openace"},{"session","ace-session"},{"revision","rev"},{"fresh",true},
    {"job",{{"state","idle"}}},{"capabilities",{{action,true}}},
    {"heads",Json::array({{{"id","h3"},{"loaded",unloading
     ?Json{{"state","in_transit"},{"unload_review_source","ace1:0"}}:Json{{"state","empty"}}}}})},
    {"sources",Json::array({{{"id","ace1:0"},{"kind","ace"},{"head","h3"},{"label","B1"},{"available",true},
                              {"identity",{{"brand","SUNLU"},{"material","PLA"}}}}})},
    {"procedures",Json::array({{{"head","h3"},{"source","ace1:0"},{"action",action},
                               {"revision","rev"},{"token",std::string(64,'b')},{"description","Long backend procedure"}}})}};
   unsigned submits=0;
   confirmation.submit=[&](FilamentProcedureReview&review){
    assert(review.source().value("id","")=="ace1:0");++submits;return Receipt{"ace-procedure","pending",""};
   };
   const auto find=[&](const std::string&text){
    for(const auto&node:fake::nodes)if(node->live&&node->text==text)
     for(auto*ancestor=node->parent;ancestor;ancestor=ancestor->parent)
      if(ancestor==parent)return node.get();
    return static_cast<fake::Node*>(nullptr);
   };
   const auto open=[&]{return confirmation.open(parent,current,"h3",action,false,unloading?"":"ace1:0");};
   assert(open());
   assert(find(unloading?"Unload B1 from Head 4?":"Load B1 into Head 4?"));
   assert(find("SUNLU PLA. Keep hands out of the printer while it moves."));
   assert(!find("Long backend procedure"));
   assert(find("Cancel"));fake::send(find("Cancel")->parent,7);
   assert(!confirmation.active()&&submits==0);
   assert(open());
   auto*begin=find(unloading?"Unload":"Load");assert(begin&&!(begin->parent->state&128));
   fake::send(begin->parent,7);
   assert(confirmation.active()&&submits==1);
   assert(find(unloading?"Unload filament - Head 4":"Load filament - Head 4"));
   // openACE reports the stop under way: STOPPING, not pressable.
   current["openace_progress"]={{"session",current["session"]},{"operation",{{"id","ace-procedure"},{"head","h3"},
    {"kind",unloading?"unload":"select"},{"result",nullptr},{"stopping",true}}}};
   current["receipts"]["ace-procedure"]={{"state","pending"}};
   confirmation.update(current);assert(find("STOPPING")&&(find("STOPPING")->parent->state&128));
   // While openACE holds the stop for its pull-back, STOP NOW stays live and
   // sends the immediate stop for that operation.
   std::string stopped_now;confirmation.stop_now=[&](const std::string&id){stopped_now=id;return true;};
   confirmation.update(current);auto*now=find("STOP NOW");assert(now&&!(now->parent->state&128));
   {bool shown=false;for(const auto&n:fake::nodes)if(n->live&&n->text.find("Stopping...")!=std::string::npos&&n->text!="STOPPING")shown=true;assert(shown);}
   fake::send(now->parent,7);assert(stopped_now=="ace-procedure");
   current["openace_progress"]["operation"].erase("stopping");confirmation.update(current);
   assert(!find("STOP NOW"));
   current.erase("openace_progress");
   current["receipts"]["ace-procedure"]={{"state","complete"}};
   confirmation.update(current);assert(!confirmation.active());
   fake::del(parent);
  }
  StockFilamentProcedure dialog;auto*parent=fake::make(fake::screen);parent->w=670;parent->h=340;
  Json procedure_data={{"owner","standalone"},{"session","session"},{"revision","rev"},{"fresh",true},{"job",{{"state","idle"}}},{"capabilities",{{"load",true}}},
   {"heads",Json::array({{{"id","h2"},{"loaded",{{"state","empty"}}}}})},
   {"sources",Json::array({{{"id","s"},{"head","h2"},{"available",true},{"name","Gray PLA"}}})},
   {"procedures",Json::array({{{"head","h2"},{"source","s"},{"action","load"},{"revision","rev"},{"token",std::string(64,'a')},{"target_temperature","210"},{"description","Heat Head 3 to 210 C and feed 20 mm."}}})}};
  struct ProcedureBackend:Backend{unsigned calls=0;std::string unavailable(const std::string&)const override{return "";}Receipt submit(const Request&r)override{assert(r.action=="load"&&r.arguments["head"]=="h2");++calls;return {"p1","pending","Waiting for load completion"};}} procedure_backend;
  dialog.submit=[&](FilamentProcedureReview&review){return review.confirm(procedure_data,procedure_backend);};
  auto find=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text)for(auto*p=n->parent;p;p=p->parent)if(p==parent)return n->parent;return static_cast<fake::Node*>(nullptr);};
  assert(dialog.open(parent,procedure_data,"h2","load")&&procedure_backend.calls==0);
  // The plain centred confirm: one line, no recipe internals.
  assert(find("Load filament into Head 3?")&&find("Keep hands out of the printer while it moves."));
  for(const auto&n:fake::nodes)assert(!n->live||(n->text.find("Mount and heat")==std::string::npos&&n->text.find("Insert filament when prompted")==std::string::npos));
  const auto review_writes=fake::text_writes;
  for(int i=0;i<100;++i)dialog.update(procedure_data);
  assert(fake::text_writes==review_writes);
  // A missing or changed published plan never disables Load or asks for a review.
  auto unavailable_procedure=procedure_data;unavailable_procedure["procedures"]=Json::array();
  dialog.update(unavailable_procedure);
  assert(find("Load")->children[0]->text_color==0xffeeeeeeU);
  dialog.update(procedure_data);
  procedure_data["revision"]="new-recipe";procedure_data["procedures"][0]["revision"]="new-recipe";
  procedure_data["procedures"][0]["target_temperature"]="230";procedure_data["procedures"][0]["token"]=std::string(64,'b');
  const auto recipe_nodes=fake::nodes.size();dialog.update(procedure_data);
  assert(procedure_backend.calls==0&&fake::nodes.size()==recipe_nodes);
  for(const auto&n:fake::nodes)assert(!n->live||n->text.find("Settings changed")==std::string::npos);
  auto*begin=find("Load");assert(begin&&!(begin->state&128));fake::send(begin,7);fake::send(begin,7);
  begin=find("STOP");assert(procedure_backend.calls==1&&begin&&(begin->state&128));
  fake::send(begin,7);assert(procedure_backend.calls==1);
  unsigned stops=0;dialog.cancel=[&](const std::string&id){assert(id=="p1");++stops;return true;};
  auto running=procedure_data;running["filament_cancel_protocol"]=1;
  running["filament_operation"]={{"id","p1"},{"session","session"},{"head","h2"},{"state","running"}};
  dialog.update(running);assert(find("STOP")==begin&&!(begin->state&128));
  running["filament_operation"]["phase"]="heating";
  running["filament_operation"]["steps"]=Json::array({{{"phase","preparing"},{"label","Position head"}},{{"phase","heating"},{"label","Heat nozzle"}},{{"phase","feeding"},{"label","Load filament"}}});
  running["heads"][0]["actual"]=123;running["heads"][0]["target"]=220;
  dialog.update(running);
  auto step=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text&&!(n->flags&1))return n.get();return static_cast<fake::Node*>(nullptr);};
  auto*heat=step("2. Heat nozzle");assert(heat);
  assert(step("1. Prepare head"));
  assert(step("3. Load filament"));
  const auto heating_writes=fake::text_writes;const auto heating_nodes=fake::nodes.size();
  heat->parent->scroll=60;
  for(int i=0;i<100;++i)dialog.update(running);
  assert(fake::text_writes==heating_writes&&fake::nodes.size()==heating_nodes&&heat->parent->scroll==60);
  // Local receipt transitions must repaint even with identical synced data.
  dialog.result({{"state","failed"},{"message","Load interrupted"}});
  assert(find("DONE")==begin&&!(begin->state&128));
  dialog.result({{"state","pending"},{"message","Waiting for load completion"}});
  assert(find("STOP")==begin&&!(begin->state&128));
  // STOP stays available while the procedure runs, even on stale status.
  auto stale_running=running;stale_running["fresh"]=false;dialog.update(stale_running);
  assert(!(begin->state&128));dialog.update(running);assert(!(begin->state&128));
  auto ace_running=running;ace_running["owner"]="openace";ace_running["session"]="42";ace_running["print_helper_session"]="helper";
  ace_running["filament_operation"]["session"]="helper";
  dialog.update(ace_running);assert(!(begin->state&128));assert(step("Heat nozzle  123 / 220 °C"));
  ace_running["filament_operation"]["openace_cancel_supported"]=true;
  dialog.update(ace_running);assert(!(begin->state&128));fake::send(begin,7);assert(stops==1);stops=0;
  ace_running["filament_operation"]["session"]="42";dialog.update(ace_running);assert(!(begin->state&128));
  dialog.update(running);
  const auto stop_disables=begin->disable_writes;
  const auto nodes=fake::nodes.size();running["heads"][0]["actual"]=150;dialog.update(running);
  assert(!(begin->state&128)&&begin->disable_writes==stop_disables);
  assert(step("2. Heat nozzle")==heat&&fake::nodes.size()==nodes);
  auto complete=running;complete["filament_operation"]["state"]="complete";dialog.update(complete);
  assert(!step("3. Load filament")&&!step("2. Heat nozzle"));
  auto foreign=running;foreign["filament_operation"]["id"]="foreign";dialog.update(foreign);
  assert(!step("1. Prepare head"));dialog.update(running);
  parent->flags|=1;fake::send(begin,7);assert(stops==0);parent->flags&=~1U;
  fake::send(begin,7);assert(stops==1&&procedure_backend.calls==1);
  running["filament_operation"]["cancel_requested"]=true;dialog.update(running);
  // Once stopped, the dialog says Stopping... and Stop is not offered again.
  assert(find("STOPPING")==begin&&(begin->state&128)&&!(begin->flags&1));fake::send(begin,7);assert(stops==1);
  {bool shown=false;for(const auto&n:fake::nodes)if(n->live&&n->text.find("Stopping...")!=std::string::npos&&n->text!="STOPPING")shown=true;assert(shown);}
  // An unconfirmed or stopped result offers DONE only; there is no recovery
  // step. The next Load/Unload press does the next sensible thing.
  running["filament_operation"]["id"]="p1";running["filament_operation"]["state"]="unknown";
  dialog.update(running);
  for(const auto*state:{"unknown","partial","failed","refused"}){
   dialog.result({{"state",state},{"message","Inspect the filament."}});
   begin=find("DONE");assert(begin&&!(begin->state&128));
   assert(!find("RECOVER")&&!find("REFRESH")&&!find("STOPPED"));
   fake::send(begin,7);assert(!dialog.active()&&procedure_backend.calls==1);
   assert(dialog.reopen_result(parent,procedure_data));
  }
  dialog.result({{"state","complete"},{"message","Motion completed; inspect filament."}});
  assert(!find("DONE")&&!dialog.active());
  assert(procedure_backend.calls==1);fake::send(begin,7);assert(procedure_backend.calls==1);
  assert(dialog.open(parent,procedure_data,"h2","load"));
  auto stale=procedure_data;stale["fresh"]=false;dialog.update(stale);begin=find("Load");assert(begin->state&128);fake::send(begin,7);assert(procedure_backend.calls==1);
  {bool waiting=false;for(const auto&n:fake::nodes)if(n->live&&n->text.find("Waiting for the printer...")!=std::string::npos)waiting=true;assert(waiting);}
  fake::send(find("Cancel"),7);assert(!dialog.active());
  // Mount/Dock progress uses the same modal shell without offering Load/Unload.
  auto tool_recovery=procedure_data;
  tool_recovery["toolhead_operation"]={{"id","tool-interrupted"},{"session","session"},{"head","h2"},{"action","take"},{"state","failed"}};
  assert(!dialog.open(parent,tool_recovery,"h2","take"));
  tool_recovery["toolhead_operation"]["steps"]=Json::array({{{"phase","moving"},{"label","Mount head"}},{{"phase","verifying"},{"label","Verify attachment sensors"}}});
  tool_recovery["toolhead_operation"]["phase"]="verifying";
  assert(dialog.open_tracking(parent,tool_recovery,"h2","take",Receipt{"tool-interrupted","pending","Mounting head"}));
  assert(step("2. Verify attachment sensors"));assert(procedure_backend.calls==1);
  dialog.close();
  auto ace_head=tool_recovery;ace_head["owner"]="openace";ace_head["print_helper_session"]="session";ace_head["session"]="ace-session";
  ace_head["toolhead_cancel_protocol"]=1;ace_head["toolhead_operation"]["state"]="running";
  ace_head["toolhead_operation"]["openace_cancel_supported"]=true;
  unsigned head_stops=0;dialog.cancel=[&](const std::string&id){assert(id=="tool-interrupted");++head_stops;return true;};
  assert(dialog.open_tracking(parent,ace_head,"h2","take",Receipt{"tool-interrupted","pending","Taking head"}));
  begin=find("STOP");assert(begin&&!(begin->state&128));fake::send(begin,7);assert(head_stops==1);
  ace_head["toolhead_operation"]["cancel_requested"]=true;ace_head["toolhead_operation"]["cancel_dispatched"]=true;
  dialog.update(ace_head);assert(find("STOPPING")==begin&&(begin->state&128));fake::send(begin,7);assert(head_stops==1);
  dialog.result({{"state","failed"},{"message","Head change stopped"}});assert(find("DONE")==begin&&!(begin->state&128));
  dialog.close();
  auto multi_source=procedure_data;multi_source["owner"]="openace";
  multi_source["units"]=Json::array({{{"id","ace-a"},{"name","ACE"}},{{"id","ace-b"},{"name","ACE"}}});
  multi_source["sources"]=Json::array();
  for(const auto*unit:{"ace-a","ace-b"})multi_source["sources"].push_back({{"id",std::string(unit)+":0"},{"kind","ace"},{"unit",unit},{"slot",0},{"name","Slot 1"},{"head","h2"},{"available",true}});
  assert(dialog.open(parent,multi_source,"h2","load"));
  // Two units of the same name are told apart by position, never by id.
  assert(find("ACE 1 - ACE - Slot 1")&&find("ACE 2 - ACE - Slot 1"));
  // Source choices are slot cards: a swatch beside the caption, 66 px rows 72 px apart.
  assert(find("ACE 1 - ACE - Slot 1")->h==66&&find("ACE 1 - ACE - Slot 1")->children.size()==2);
  assert(find("ACE 2 - ACE - Slot 1")->y==find("ACE 1 - ACE - Slot 1")->y+72);
  fake::send(find("CLOSE"),7);
  assert(!dialog.open(parent,multi_source,"h2","load",false,"missing"));
  assert(dialog.open(parent,multi_source,"h2","load",false,"ace-b:0"));
  assert(find("Load")&&!(find("Load")->state&128)); // The printer builds the procedure itself.
  assert(find("Cancel"));fake::send(find("Cancel"),7);
  assert(dialog.open(parent,procedure_data,"h2","load"));fake::del(parent);assert(!dialog.active());
  // Runtime uses the same review and the real typed queue, without performing HTTP.
  wmp_openace::UiChannel procedure_channel;Runtime procedure_runtime(http,port,procedure_channel);
  auto*runtime_page=fake::make(fake::screen);auto*runtime_content=fake::make(runtime_page);runtime_content->w=670;runtime_content->h=340;
  StockFilamentWidgets runtime_widgets;runtime_widgets.content=runtime_content;runtime_widgets.count=4;
  for(auto&slot:runtime_widgets.slots){slot.card=fake::make(runtime_content);slot.number=fake::make(slot.card);slot.colour=fake::make(slot.card);slot.material=fake::make(slot.card);slot.material_label=fake::make(slot.material);}
  RuntimeReceiptTest::attach(procedure_runtime,runtime_widgets,runtime_page,fake::make(runtime_content),fake::make(runtime_content));
  RuntimeReceiptTest::tool_context(procedure_runtime,procedure_data,port.now);
  auto managed=procedure_data;managed["sources"].push_back({{"id","ace:0"},{"kind","ace"},{"head","h2"},{"available",true}});
  RuntimeReceiptTest::tool_context(procedure_runtime,managed,port.now);
  RuntimeReceiptTest::tool_action(procedure_runtime,"load");assert(!RuntimeReceiptTest::procedure_active(procedure_runtime));
  RuntimeReceiptTest::tool_context(procedure_runtime,procedure_data,port.now);
  RuntimeReceiptTest::slot_load(procedure_runtime,"s");assert(RuntimeReceiptTest::procedure_active(procedure_runtime));
  auto runtime_find=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text)for(auto*p=n->parent;p;p=p->parent)if(p==runtime_content)return n->parent;return static_cast<fake::Node*>(nullptr);};
  auto*runtime_begin=runtime_find("Load");assert(runtime_begin);fake::send(runtime_begin,7);
  const auto request_id=RuntimeReceiptTest::tool_receipt(procedure_runtime);assert(!request_id.empty());
  RuntimeReceiptTest::tool_context(procedure_runtime,procedure_data,port.now);
  fake::send(runtime_begin,7);assert(RuntimeReceiptTest::tool_receipt(procedure_runtime)==request_id);
  fake::send(runtime_find("CLOSE"),7);assert(!RuntimeReceiptTest::procedure_active(procedure_runtime));
  // The request reaches Klipper but its reply is lost: the result is unknown.
  {Http lost_wire;lost_wire.on_post=[]{throw std::runtime_error("lost load reply");};RuntimeReceiptTest::deliver_tool(procedure_runtime,lost_wire);}
  auto pending=procedure_data;pending["receipts"]={{request_id,{{"state","unknown"},{"message","Inspect filament"}}}};
  RuntimeReceiptTest::adoption_status(procedure_runtime,pending,Json::object(),port.now);RuntimeReceiptTest::update_tool(procedure_runtime);
  assert(RuntimeReceiptTest::tool_receipt(procedure_runtime).empty()); // Unconfirmed local history is not a machine lock.
  RuntimeReceiptTest::tool_action(procedure_runtime,"view-operation");assert(!RuntimeReceiptTest::procedure_active(procedure_runtime));
  pending["receipts"][request_id]={{"state","failed"},{"message","Procedure stopped; inspect filament."}};
  RuntimeReceiptTest::adoption_status(procedure_runtime,pending,Json::object(),port.now);RuntimeReceiptTest::update_tool(procedure_runtime);
  assert(RuntimeReceiptTest::tool_receipt(procedure_runtime).empty());
  RuntimeReceiptTest::tool_action(procedure_runtime,"view-operation");assert(!RuntimeReceiptTest::procedure_active(procedure_runtime));
  RuntimeReceiptTest::slot_load(procedure_runtime,"s");assert(RuntimeReceiptTest::procedure_active(procedure_runtime));
  auto*cancel_preflight=runtime_find("Cancel");assert(cancel_preflight);
  fake::send(cancel_preflight,7);assert(!RuntimeReceiptTest::procedure_active(procedure_runtime));
  // Explicit overview actions report why they did not open a dialog. Notices
  // replace each other and never create a request or alter admission.
  auto refuse_action=[&](Json snapshot,const std::string&action,const std::string&message){
   RuntimeReceiptTest::tool_context(procedure_runtime,snapshot,port.now);
   RuntimeReceiptTest::slot_action(procedure_runtime,action);
   assert(RuntimeReceiptTest::filament_notice(procedure_runtime)&&runtime_find(message));
   auto count=fake::nodes.size();RuntimeReceiptTest::slot_action(procedure_runtime,action);
   assert(RuntimeReceiptTest::filament_notice(procedure_runtime)&&fake::nodes.size()>count);
   unsigned visible_notices=0;for(const auto&node:fake::nodes)if(node->live&&node->text==message)++visible_notices;
   assert(visible_notices==1);RuntimeReceiptTest::clear_filament_notice(procedure_runtime);
  };
  // Only live, physical reasons refuse; a remembered request or a pending
  // settings save does not.
  for(const auto*action:{"load-source:s","unload-source:s"}){
   auto missing=procedure_data;missing["sources"]=Json::array();
   refuse_action(missing,action,"This filament is no longer listed.");
   auto stale=procedure_data;stale["fresh"]=false;
   refuse_action(stale,action,"Waiting for the printer...");
   auto running=procedure_data;running["filament_operation"]={{"id","other"},{"head","h1"},{"state","running"}};
   refuse_action(running,action,"Wait for the current operation to finish.");
   for(bool tool:{true,false}){
    RuntimeReceiptTest::tool_context(procedure_runtime,procedure_data,port.now);
    RuntimeReceiptTest::pending(procedure_runtime,tool,tool?"pending-tool":"pending-save");
    RuntimeReceiptTest::slot_action(procedure_runtime,action);
    assert(RuntimeReceiptTest::procedure_active(procedure_runtime)&&!RuntimeReceiptTest::filament_notice(procedure_runtime));
    fake::send(runtime_find("Cancel"),7);assert(!RuntimeReceiptTest::procedure_active(procedure_runtime));
    RuntimeReceiptTest::pending(procedure_runtime,tool,"");
   }
  }
  RuntimeReceiptTest::tool_context(procedure_runtime,procedure_data,port.now);
  RuntimeReceiptTest::slot_load(procedure_runtime,"s");assert(RuntimeReceiptTest::procedure_active(procedure_runtime));
  refuse_action(procedure_data,"unload-source:s","Close the current filament dialog first.");
  fake::send(runtime_find("Cancel"),7);assert(!RuntimeReceiptTest::procedure_active(procedure_runtime));
  auto unavailable=procedure_data;unavailable["sources"][0]["available"]=false;
  refuse_action(unavailable,"load-source:s","Head 3 is not available.");
  auto loaded=procedure_data;loaded["heads"][0]["loaded"]={{"state","loaded"},{"source","s"}};
  // A small but valid page still hosts the notice; the procedure needs 400px.
  runtime_content->w=300;
  refuse_action(loaded,"unload-source:s","The filament dialog could not open.");
  runtime_content->w=670;
  // Unload acts on whatever is in the head, even when nothing is recorded.
  RuntimeReceiptTest::tool_context(procedure_runtime,procedure_data,port.now);
  RuntimeReceiptTest::slot_action(procedure_runtime,"unload-source:s");
  assert(RuntimeReceiptTest::procedure_active(procedure_runtime)&&!RuntimeReceiptTest::filament_notice(procedure_runtime));
  fake::del(runtime_page);assert(!RuntimeReceiptTest::filament_notice(procedure_runtime));

 }
 // Take/Dock use the same numbered progress panel as filament operations.
 for(const auto*action:{"take","dock"}){
  StockFilamentProcedure dialog;auto*parent=fake::make(fake::screen);parent->w=670;parent->h=340;
  Json snapshot={{"owner","standalone"},{"session","tool-session"},{"fresh",true},
   {"toolhead_operation",{{"id","tool-progress"},{"session","tool-session"},{"head","h3"},
    {"action",action},{"state","running"},{"phase","moving"},
    {"steps",Json::array({{{"phase","checking"},{"label","Check head attachment"}},
     {{"phase","moving"},{"label",std::string(action)=="take"?"Mount head":"Dock head"}},
     {{"phase","verifying"},{"label","Verify attachment sensors"}}})}}}};
  auto find=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text&&!(n->flags&1))for(auto*p=n->parent;p;p=p->parent)if(p==parent)return n.get();return static_cast<fake::Node*>(nullptr);};
  assert(dialog.open_tracking(parent,snapshot,"h3",action,{"tool-progress","pending","Mounting head"}));
  assert(find("1. Check head attachment"));
  auto*move=find(std::string("2. ")+(std::string(action)=="take"?"Mount head":"Dock head"));
  assert(move&&move->text_color==0xffff6600U);
  assert(find("3. Verify attachment sensors"));
  snapshot["toolhead_operation"]["phase"]="verifying";dialog.update(snapshot);
  assert(find("3. Verify attachment sensors")->text_color==0xffff6600U);
  unsigned cancels=0;dialog.cancel=[&](const std::string&id){assert(id=="tool-progress");++cancels;return true;};
  dialog.update(snapshot);
  // STOP is available for the whole running operation; no protocol flag,
  // status age or session disables it. Once pressed it reads STOPPING.
  auto*stop=find("STOP");assert(stop&&!(stop->parent->state&128));
  for(const auto&change:{std::make_pair("fresh",Json(false)),std::make_pair("toolhead_cancel_protocol",Json(0))}){
   auto other=snapshot;other[change.first]=change.second;dialog.update(other);assert(!(stop->parent->state&128));
  }
  auto other=snapshot;other["toolhead_operation"]["session"]="old";dialog.update(other);assert(!(stop->parent->state&128));
  dialog.update(snapshot);fake::send(stop->parent,7);assert(cancels==1);
  snapshot["toolhead_operation"]["cancel_requested"]=true;dialog.update(snapshot);
  assert(stop->text=="STOPPING"&&(stop->parent->state&128)&&!(stop->parent->flags&1));
  fake::send(stop->parent,7);assert(cancels==1);
  dialog.close();fake::del(parent);
 }
 // Unload progress survives navigation without repeating motion or cancellation.
 // Failure at withdrawal must not paint the later verification stage complete.
 {
  StockFilamentProcedure dialog;auto*parent=fake::make(fake::screen);parent->w=670;parent->h=340;
  Json snapshot={{"owner","standalone"},{"session","unload-session"},{"fresh",true},
   {"heads",Json::array({{{"id","h2"},{"actual",150},{"target",220}}})},
   {"filament_operation",{{"id","unload-existing"},{"session","unload-session"},{"head","h2"},
    {"action","unload"},{"state","running"},{"phase","heating"},
    {"steps",Json::array({{{"phase","preparing"},{"label","Position head"}},
     {{"phase","heating"},{"label","Heat nozzle"}},{{"phase","feeding"},{"label","Form tip, don't pull yet"}},
     {{"phase","finishing"},{"label","Finish"}},{{"phase","removing"},{"label","Pull the filament out"}}})}}}};
  unsigned submitted=0,cancelled=0;
  dialog.submit=[&](FilamentProcedureReview&){++submitted;return Receipt{"unexpected","pending",""};};
  dialog.cancel=[&](const std::string&){++cancelled;return true;};
  auto find=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text&&!(n->flags&1))for(auto*p=n->parent;p;p=p->parent)if(p==parent)return n.get();return static_cast<fake::Node*>(nullptr);};
  assert(dialog.open_tracking(parent,snapshot,"h2","unload",{"unload-existing","pending","Heating Head 3"}));
  assert(find("2. Heat nozzle"));
  fake::send(find("CLOSE")->parent,7);assert(!dialog.active()&&!submitted&&!cancelled);
  snapshot["heads"][0]["actual"]=220;snapshot["filament_operation"]["phase"]="feeding";
  assert(dialog.reopen_result(parent,snapshot));
  assert(find("2. Heat nozzle"));
  auto*withdraw=find("3. Form tip");assert(withdraw);assert(withdraw->text_color==0xffff6600U);
  assert(find("4. Pull the filament out"));
  // The hand-fed "removing" wait offers STOP, and STOP cancels this operation.
  {auto removing=snapshot;removing["filament_operation"]["phase"]="removing";
   dialog.update(removing);
   auto*pull=find("4. Pull the filament out");assert(pull&&pull->text_color==0xffff6600U);
   auto*stop=find("STOP");assert(stop&&!(stop->parent->state&128));
   std::string stopped;dialog.cancel=[&](const std::string&id){stopped=id;++cancelled;return true;};
   fake::send(stop->parent,7);assert(cancelled==1&&stopped=="unload-existing");
   assert(find("STOPPING")&&(find("STOPPING")->parent->state&128));
   cancelled=0;dialog.cancel=[&](const std::string&){++cancelled;return true;};}
  snapshot["filament_operation"]["state"]="failed";
  snapshot["filament_operation"]["message"]="Withdrawal interrupted; inspect filament.";
  const auto nodes=fake::nodes.size();dialog.update(snapshot);
  dialog.result({{"state","failed"},{"message","Withdrawal interrupted; inspect filament."}});
  assert(!find("3. Form tip")&&(withdraw->flags&1)&&fake::nodes.size()==nodes);
  fake::send(find("DONE")->parent,7);assert(!dialog.active());assert(dialog.reopen_result(parent,snapshot));
  assert(!find("3. Form tip"));
  assert(!find("4. Pull the filament out"));
  bool failure_visible=false;for(const auto&n:fake::nodes)if(n->live&&n->text.find("Withdrawal interrupted; inspect filament.")!=std::string::npos)failure_visible=true;
  assert(failure_visible);
  auto*done=find("DONE")->parent;assert(!(done->state&128));fake::send(done,7);
  assert(!dialog.active()&&!submitted&&!cancelled);fake::del(parent);
 }
 // WM-69: after a hand-fed Unload Klipper keeps the nozzle hot for 3 min.
 // The result offers LOAD for that head and counts down; DONE ends the hold.
 {
  StockFilamentProcedure dialog;auto*parent=fake::make(fake::screen);parent->w=670;parent->h=340;
  Json snapshot={{"owner","standalone"},{"session","s"},{"fresh",true},
   {"heads",Json::array({{{"id","h2"},{"actual",219},{"target",220}}})},
   {"filament_operation",{{"id","u1"},{"session","s"},{"head","h2"},{"action","unload"},{"state","complete"},{"phase","removing"},
    {"steps",Json::array({{{"phase","feeding"},{"label","Form tip, don't pull yet"}},{{"phase","finishing"},{"label","Finish"}},{{"phase","removing"},{"label","Pull the filament out"}}})}}},
   {"unload_hold",{{"active",true},{"head","h2"},{"target",220},{"remaining_s",170.2},{"offer","load"},{"ended",""}}}};
  std::vector<Json> loads;unsigned ends=0;
  dialog.retry=[](const Json&){return Receipt{"x","pending",""};};
  dialog.load_after_unload=[&](const Json&offer){loads.push_back(offer);};
  dialog.end_unload_hold=[&]{++ends;};
  auto find=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&!(n->flags&1)&&n->text.find(text)!=std::string::npos)for(auto*p=n->parent;p;p=p->parent)if(p==parent)return n.get();return static_cast<fake::Node*>(nullptr);};
  assert(dialog.open_tracking(parent,snapshot,"h2","unload",{"u1","pending",""}));
  dialog.result({{"state","complete"},{"message",""}});dialog.update(snapshot);
  assert(find("LOAD")&&find("DONE")&&find("Nozzle kept hot · 2:51"));
  fake::send(find("LOAD")->parent,7);
  assert(loads.size()==1&&loads[0]["head"]=="h2"&&loads[0]["action"]=="load"&&loads[0]["source"].is_null()&&!ends);
  // The countdown follows Klipper's remaining time.
  snapshot["unload_hold"]["remaining_s"]=59.0;dialog.update(snapshot);assert(find("Nozzle kept hot · 0:59"));
  // DONE turns the heater off and closes.
  fake::send(find("DONE")->parent,7);assert(ends==1&&!dialog.active());
  // A hold that ended on its own: no LOAD, no countdown; DONE only closes.
  assert(dialog.open_tracking(parent,snapshot,"h2","unload",{"u1","pending",""}));
  dialog.result({{"state","complete"},{"message",""}});
  snapshot["unload_hold"]={{"active",false},{"head","h2"},{"target",220},{"remaining_s",0},{"offer",""},{"ended","timeout"}};
  dialog.update(snapshot);assert(!find("LOAD")&&!find("Nozzle kept hot")&&find("DONE"));
  fake::send(find("DONE")->parent,7);assert(ends==1&&!dialog.active());
  // Another head's hold is not offered here.
  assert(dialog.open_tracking(parent,snapshot,"h2","unload",{"u1","pending",""}));
  dialog.result({{"state","complete"},{"message",""}});
  snapshot["unload_hold"]={{"active",true},{"head","h1"},{"target",220},{"remaining_s",100},{"offer","load"},{"ended",""}};
  dialog.update(snapshot);assert(!find("LOAD")&&!find("Nozzle kept hot"));
  dialog.close();fake::del(parent);
  assert(StockFilamentProcedure::hold_clock(180)=="3:00"&&StockFilamentProcedure::hold_clock(0.2)=="0:01"&&StockFilamentProcedure::hold_clock(-1)=="0:00");
 }
 // An interrupted (unknown) operation from before a screen restart neither
 // locks the Tools page nor offers a recovery step.
 for(bool ace:{false,true})for(bool tool:{false,true}){
  wmp_openace::UiChannel restarted_channel;Runtime restarted(http,port,restarted_channel);
  auto*page=fake::make(fake::screen);auto*content=fake::make(page);content->w=670;content->h=340;
  StockFilamentWidgets widgets;widgets.content=content;widgets.count=4;
  for(auto&slot:widgets.slots){slot.card=fake::make(content);slot.number=fake::make(slot.card);slot.colour=fake::make(slot.card);slot.material=fake::make(slot.card);slot.material_label=fake::make(slot.material);}
  RuntimeReceiptTest::attach(restarted,widgets,page,fake::make(content),fake::make(content));
  Json interrupted={{"owner","standalone"},{"fresh",true},{"session","live-session"},{"revision","rev"},{"job",{{"state","idle"}}},{"filament_recovery_protocol",1},
   {"heads",Json::array({{{"id","h2"},{"loaded",{{"state","loaded"}}}}})},
   {"filament_operation",{{"id","existing-operation"},{"session","live-session"},{"head","h2"},{"action","load"},{"state","unknown"}}}};
  if(tool){
   interrupted["toolhead_recovery_protocol"]=1;
   interrupted["toolhead_operation"]=interrupted["filament_operation"];
   interrupted["toolhead_operation"]["action"]="take";
   interrupted.erase("filament_operation");
  }
  if(ace){
   interrupted["owner"]="openace";interrupted["print_helper_session"]="live-session";
   interrupted["session"]="ace-session";
   interrupted[tool?"toolhead_operation":"filament_operation"]["openace_recovery_supported"]=true;
  }
  RuntimeReceiptTest::tool_context(restarted,interrupted,port.now);
  RuntimeReceiptTest::tool_action(restarted,"view-operation");
  assert(!RuntimeReceiptTest::procedure_active(restarted)&&RuntimeReceiptTest::tool_receipt(restarted).empty());
  for(const auto&n:fake::nodes)assert(!n->live||(n->text!="RECOVER"&&n->text!="Recover"&&n->text!="Refresh result"));
  fake::del(page);
 }
 // A running coordinated head receipt reconnects to Stop after a screen restart.
 {
  wmp_openace::UiChannel channel;Runtime restarted(http,port,channel);
  auto*page=fake::make(fake::screen);auto*content=fake::make(page);content->w=670;content->h=340;
  StockFilamentWidgets widgets;widgets.content=content;widgets.count=4;
  for(auto&slot:widgets.slots){slot.card=fake::make(content);slot.number=fake::make(slot.card);slot.colour=fake::make(slot.card);slot.material=fake::make(slot.card);slot.material_label=fake::make(slot.material);}
  RuntimeReceiptTest::attach(restarted,widgets,page,fake::make(content),fake::make(content));
  Json running={{"owner","openace"},{"fresh",true},{"session","ace-session"},{"print_helper_session","wm-session"},{"revision","rev"},
   {"job",{{"state","idle"}}},{"toolhead_recovery_protocol",1},{"toolhead_cancel_protocol",1},
   {"heads",Json::array({{{"id","h2"},{"loaded",{{"state","unknown"}}}}})},
   {"toolhead_operation",{{"id","running-head"},{"session","wm-session"},{"head","h2"},{"action","take"},{"state","running"},
                         {"openace_recovery_supported",true},{"openace_cancel_supported",true}}}};
  RuntimeReceiptTest::tool_context(restarted,running,port.now);RuntimeReceiptTest::update_tool(restarted);
  assert(RuntimeReceiptTest::tool_receipt(restarted)=="running-head");RuntimeReceiptTest::tool_action(restarted,"view-operation");
  assert(RuntimeReceiptTest::procedure_active(restarted));
  fake::Node*stop=nullptr;
  for(const auto&n:fake::nodes)if(n->live&&n->text=="STOP")for(auto*p=n->parent;p;p=p->parent)if(p==content)stop=n->parent;
  assert(stop&&!(stop->state&128));fake::send(stop,7);fake::del(page);
 }
 // Terminal results have exactly one visible exit and cannot be reopened
 // through an old progress shortcut, including after a UI restart.
 for(const auto*action:{"load","unload","take","dock"})for(const auto*state:{"complete","failed","refused"}){
  auto*parent=fake::make(fake::screen);parent->w=670;parent->h=340;
  StockFilamentProcedure panel;unsigned submitted=0;
  panel.submit=[&](FilamentProcedureReview&){++submitted;return Receipt{};};
  Json snapshot={{"owner","standalone"},{"fresh",true},{"session","current"},{"job",{{"state","idle"}}}};
  assert(panel.open_tracking(parent,snapshot,"h2",action,{"terminal",state,"Operation ended"}));
  if(std::string(state)=="complete"&&std::string(action)!="unload"){
   assert(!panel.active()&&!panel.has_result()&&!submitted);fake::del(parent);continue;
  }
  std::vector<fake::Node*>exits;
  for(const auto&node:fake::nodes){auto*n=node.get();if(!n->live||n->children.empty()||!n->children[0]->is_label)continue;
   const auto text=n->children[0]->text;if(text!="DONE"&&text!="CLOSE"&&text!="STOPPED"&&text!="LOAD"&&text!="UNLOAD"&&text!="LOADED"&&text!="EMPTY")continue;
   bool shown=true,under=false;for(auto*p=n;p;p=p->parent){if(p->flags&1)shown=false;if(p==parent){under=true;break;}}
   if(shown&&under)exits.push_back(n);
  }
  assert(exits.size()==1&&exits[0]->children[0]->text=="DONE");
  fake::send(exits[0],7);assert(!panel.active()&&!submitted);fake::del(parent);
 }
 // A recovery check result stays visible even when a routine Take/Dock closes.
 for(const auto*action:{"take","dock"})for(bool recovered:{false,true}){
  StockFilamentProcedure panel;auto*parent=fake::make(fake::screen);parent->w=670;parent->h=340;
  Json snapshot={{"owner","standalone"},{"fresh",true},{"session","current"},{"revision","rev"},{"job",{{"state","idle"}}},
   {"heads",Json::array({{{"id","h2"}}})},{"toolhead_operation",{{"id","result"},{"session","current"},{"recovered",recovered}}}};
  Receipt receipt;receipt.id="result";receipt.state="complete";
  assert(panel.open_tracking(parent,snapshot,"h2",action,receipt));
  if(!recovered){assert(!panel.active()&&!panel.has_result());fake::del(parent);continue;}
  const std::string expected="Head check complete.";
  auto check=[&]{bool found=false;for(const auto&n:fake::nodes)if(n->live&&n->text==expected)for(auto*p=n->parent;p;p=p->parent)if(p==parent)found=true;assert(found);};
  check();panel.close();assert(panel.reopen_result(parent,snapshot));check();panel.close();fake::del(parent);
 }
 // General's immediate-write nozzle page must open the managed draft editor.
 {
  Http wire;Port clock;clock.now=10000;wmp_openace::UiChannel c;Runtime r(wire,clock,c);
  Json status={{"fresh",true},{"owner","standalone"},{"session","session-a"},{"nozzle_revision","revision-a"},
   {"job",{{"state","idle"}}},{"capabilities",{{"save_nozzle",true}}},
   {"attachment",{{"head","h2"}}},
   {"nozzle_settings",{{"h0",{{"material","Hardened steel"},{"diameter",0.4}}},
                       {"h2",{{"material","Hardened steel"},{"diameter",0.4}}}}}};
  RuntimeReceiptTest::tool_context(r,status,clock.now);
  assert(!r.nozzle_navigation(nullptr)&&!r.nozzle_navigation("other_page"));
  auto stale=status;stale["fresh"]=false;RuntimeReceiptTest::tool_context(r,stale,clock.now);
  assert(r.nozzle_navigation("nozzle_type_page")&&RuntimeReceiptTest::requested(r)==-1);
  auto ace=status;ace["owner"]="openace";RuntimeReceiptTest::tool_context(r,ace,clock.now);
  assert(r.nozzle_navigation("nozzle_type_page")&&RuntimeReceiptTest::requested(r)==32);
  RuntimeReceiptTest::clear_requested(r);
  RuntimeReceiptTest::tool_context(r,status,clock.now);
  RuntimeReceiptTest::pending(r,true,"busy");assert(r.nozzle_navigation("nozzle_type_page")&&RuntimeReceiptTest::requested(r)==32);
  RuntimeReceiptTest::pending(r,true,"");
  auto unmounted=status;unmounted["attachment"]=Json::object();RuntimeReceiptTest::tool_context(r,unmounted,clock.now);
  assert(r.nozzle_navigation("nozzle_type_page")&&RuntimeReceiptTest::requested(r)==30);
  r.request(0);r.gui_step();
  RuntimeReceiptTest::tool_context(r,status,clock.now);
  auto*page=fake::make(fake::screen);auto*content=fake::make(page);content->w=670;content->h=340;
  unsigned navigations=0;
  r.set_stock_navigation([&](const char*name){
   assert(std::string(name)=="filament_page");++navigations;
   StockFilamentWidgets widgets;widgets.content=content;widgets.count=4;
   for(auto&slot:widgets.slots){slot.card=fake::make(content);slot.number=fake::make(slot.card);slot.colour=fake::make(slot.card);slot.material=fake::make(slot.card);slot.material_label=fake::make(slot.material);}
   RuntimeReceiptTest::attach(r,widgets,page,fake::make(content),fake::make(content));
  });
  assert(r.nozzle_navigation("nozzle_type_page")&&RuntimeReceiptTest::requested(r)==32);
  r.gui_step();assert(navigations==0&&RuntimeReceiptTest::nozzle_active(r));
  fake::Node*nozzle_root=nullptr;for(const auto&n:fake::nodes)if(n->live&&n->text=="Head 3 - Nozzle")nozzle_root=n->parent;
  assert(nozzle_root&&RuntimeReceiptTest::tool_receipt(r).empty());
  for(const auto&n:fake::nodes)if(n->live&&n->text=="BACK"&&n->parent&&n->parent->parent==nozzle_root){
   fake::send(n->parent,7);break;
  }
  assert(!RuntimeReceiptTest::nozzle_active(r)&&navigations==0);
  fake::del(page);
 }
 // Nozzle edits are drafts; only explicit Save submits the physical head.
 for(bool ace:{false,true}){
  StockNozzleEditor editor;unsigned saves=0;Json submitted;
  auto*page=fake::make(fake::screen);page->w=670;page->h=340;
  auto*underlay=fake::make(page);auto*previously_hidden=fake::make(page);previously_hidden->flags|=1;
  Json status={{"fresh",true},{"owner","standalone"},{"session","session-a"},{"nozzle_revision","revision-a"},
   {"job",{{"state","idle"}}},{"capabilities",{{"save_nozzle",true}}},
   {"nozzle_settings",{{"h2",{{"material","Hardened steel"},{"diameter",0.4}}}}}};
  if(ace){status["owner"]="openace";status["session"]="17";status["nozzle_session"]="helper-a";}
  editor.submit=[&](const Json&draft){++saves;submitted=draft;return Receipt{"nozzle-1","pending","Saving"};};
  auto find=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text)for(auto*p=n->parent;p;p=p->parent)if(p==page)return n->parent;return static_cast<fake::Node*>(nullptr);};
  auto select=[&](const std::string&prefix,unsigned value){for(const auto&n:fake::nodes)if(n->live&&n->options.find(prefix)==0)for(auto*p=n->parent;p;p=p->parent)if(p==page){fake::send(n.get(),31);n->selected=value;fake::send(n.get(),28);return;}assert(false);};
  editor.update(status);assert(editor.show(page,2,true));assert(find("SAVE")->state&128);
  assert(editor.replacing(page)&&(underlay->flags&1)&&(previously_hidden->flags&1));
  auto stale_status=status;stale_status["fresh"]=false;editor.update(stale_status);assert(find("Waiting for printer status."));
  editor.update(status);assert(!find("Waiting for printer status."));
  select("Select material",2);select("Select diameter",3);assert(saves==0);
  fake::send(find("BACK"),7);assert(!editor.active()&&saves==0);
  assert(!(underlay->flags&1)&&(previously_hidden->flags&1));
  assert(editor.show(page,2));assert(find("SAVE")->state&128);
  select("Select diameter",3);select("Select material",2);
  if(!ace){
  for(const auto*job:{"printing","paused"}){
   status["job"]["state"]=job;status["toolhead_operation"]={{"state","running"}};
   editor.update(status);assert((find("SAVE")->state&128)&&saves==0);
   assert(find("Finish or cancel the print before changing nozzle settings."));
   fake::send(find("SAVE"),7);assert(saves==0);
   for(const auto&n:fake::nodes)if(n->live&&(n->options.find("Select diameter")==0||n->options.find("Select material")==0))
    for(auto*p=n->parent;p;p=p->parent)if(p==page)assert(n->state&128);
  }
  status["job"]["state"]="idle";editor.update(status);assert(!(find("SAVE")->state&128));
  for(const auto*state:{"pending","running"}){
   status["identification"]={{"state",state}};editor.update(status);assert(find("SAVE")->state&128);
   assert(find("Wait for head identification to finish before saving."));fake::send(find("SAVE"),7);assert(saves==0);
  }
  status["identification"]["state"]="complete";editor.update(status);assert(!(find("SAVE")->state&128));
  status["job"]["state"]="idle";status.erase("toolhead_operation");
  }
  if(ace){
   // A helper restart elsewhere does not lock the editor.
   auto changed_helper=status;changed_helper["nozzle_session"]="helper-b";
   editor.update(changed_helper);assert(!(find("SAVE")->state&128)&&!find("Settings changed. Go back and reopen."));
   editor.update(status);
  }
  page->flags|=1;fake::send(find("SAVE"),7);assert(saves==0);page->flags&=~1U;
  fake::send(find("SAVE"),7);assert(saves==1&&submitted["head"]=="h2"&&submitted["diameter"]==0.6&&submitted["material"]=="Stainless steel"&&submitted["expected"]=="revision-a");
  fake::send(find("SAVE"),7);assert(saves==1);
  status["receipts"]={{"nozzle-1",{{"state","complete"},{"message","Saved. Restart required."}}}};
  editor.update(status);assert(!editor.active());
  assert(editor.show(page,2));select("Select diameter",3);
  // A newer settings revision does not refuse SAVE; the current one is sent.
  status["nozzle_revision"]="revision-b";editor.update(status);fake::send(find("SAVE"),7);
  assert(saves==2&&submitted["expected"]=="revision-b");
  editor.close();fake::fail_binding=true;assert(!editor.show(page,2));fake::fail_binding=false;assert(!editor.active());
  assert(editor.show(page,2));fake::del(page);assert(!editor.active());editor.close();
 }
 // Rebind actual stock keypad objects: original heating callback is removed.
 StockTemperatureKeypad keypad;unsigned confirmations=0;int requested_temperature=0;
 auto keypad_fixture=[&](std::array<void*,13>&keys,fake::Node*&text){
  auto*modal=fake::make(fake::screen);text=fake::make(modal);
  fake::bind(text,reinterpret_cast<void(*)(void*)>(number_text_event),7,nullptr);
  fake::bind(text,reinterpret_cast<void(*)(void*)>(number_text_event),31,nullptr);
  for(auto&key:keys){key=fake::make(modal);fake::bind(key,reinterpret_cast<void(*)(void*)>(number_key_event),7,nullptr);}
  return modal;
 };
 std::array<void*,13>keys;fake::Node*entry=nullptr;auto*keypad_modal=keypad_fixture(keys,entry);
 {
  int duration=0;
  assert(keypad.attach(keypad_modal,entry,keys,1440,[&](int n){duration=n;return true;},"Drying duration (minutes)",4));
  fake::send(static_cast<fake::Node*>(keys[11]),7);assert(duration==1440&&!keypad_modal->live);
  keypad_modal=keypad_fixture(keys,entry);
 }
 assert(keypad.attach(keypad_modal,entry,keys,220,[&](int n){++confirmations;if(n>300)return false;requested_temperature=n;return true;}));
 assert(entry->callbacks.empty()); // no vendor READY path remains
 // The caption line is a TextBlock: fixed one-line box, body font, theme text colour.
 auto*keypad_notice=keypad_modal->children.back();
 assert(keypad_notice->is_label&&keypad_notice->text=="Target temperature (C)"&&keypad_notice->x==89&&keypad_notice->y==8);
 assert(keypad_notice->w==696&&keypad_notice->h==24&&keypad_notice->font_address==MyriadPro_Regular_16&&keypad_notice->text_color==0xffeeeeeeU);
 for(unsigned i:{10U,11U}){
  auto*key=static_cast<fake::Node*>(keys[i]);
  assert(key->children.size()==1&&key->children[0]->is_label);
  assert(key->children[0]->text==(i==10?"CANCEL":"SAVE"));
 }
 for(unsigned i=0;i<3;++i)fake::send(static_cast<fake::Node*>(keys[12]),7);
 for(unsigned i:{1U,4U,9U})fake::send(static_cast<fake::Node*>(keys[i]),7);
 assert(entry->text=="250");fake::send(static_cast<fake::Node*>(keys[11]),7);
 assert(confirmations==1&&requested_temperature==250&&!keypad_modal->live);
 keypad_modal=keypad_fixture(keys,entry);
 assert(keypad.attach(keypad_modal,entry,keys,350,[&](int n){++confirmations;return n<=300;}));
 fake::send(static_cast<fake::Node*>(keys[11]),7);assert(keypad_modal->live&&confirmations==2);
 assert(keypad_modal->children.back()->text=="Enter a value within the heater limits.");
 fake::send(static_cast<fake::Node*>(keys[10]),7);assert(!keypad_modal->live&&confirmations==2);
 // A zero target must accept 220 directly, with no leading-zero backspace.
 for(const bool save:{false,true}){
  keypad_modal=keypad_fixture(keys,entry);unsigned commits=0;int value=-1;
  assert(keypad.attach(keypad_modal,entry,keys,0,[&](int n){++commits;value=n;return true;}));
  auto*cancel_label=static_cast<fake::Node*>(keys[10])->children.back();
  auto*save_label=static_cast<fake::Node*>(keys[11])->children.back();
  assert(cancel_label->text=="CANCEL"&&save_label->text=="SAVE");
  assert(!(cancel_label->flags&2)&&!(save_label->flags&2));
 assert(save_label->font_address==MyriadPro_Bold_20&&save_label->text_color==0xffeeeeeeU&&save_label->text_alignment==2);
  for(unsigned i:{9U,9U})fake::send(static_cast<fake::Node*>(keys[i]),7);
  assert(entry->text=="0");
  for(unsigned i:{1U,1U,9U})fake::send(static_cast<fake::Node*>(keys[i]),7);
  assert(entry->text=="220"&&commits==0);
  fake::send(static_cast<fake::Node*>(keys[8]),7);assert(entry->text=="220");
  fake::send(static_cast<fake::Node*>(keys[save?11:10]),7);
  assert(!keypad_modal->live&&commits==(save?1u:0u));if(save)assert(value==220);
 }
 keypad_modal=keypad_fixture(keys,entry);entry->callbacks.clear();
 assert(!keypad.attach(keypad_modal,entry,keys,220,[](int){assert(false);return true;}));assert(!keypad_modal->live);
 // New Toolhead controls occupy stock content, with no screen-sized root.
 auto*tool_page=fake::make(fake::screen);auto*tool_content=fake::make(tool_page);tool_content->w=670;tool_content->h=340;
 auto*tool_rule=fake::make(tool_content);tool_rule->w=650;tool_rule->h=1;
 auto*tool_actions=fake::make(tool_content);auto*tool_tips=fake::make(tool_content);
 StockFilamentWidgets tool_widgets;tool_widgets.content=tool_content;tool_widgets.count=4;
 for(auto&slot:tool_widgets.slots){slot.card=fake::make(tool_content);slot.number=fake::make(slot.card);slot.colour=fake::make(slot.card);slot.material=fake::make(slot.card);slot.material_label=fake::make(slot.material);}
 data["capabilities"]["step"]=true;data["step_reverse"]=true;
 stock_native.tool_mode(true,2);stock_native.attach(tool_widgets,tool_page,tool_actions,tool_tips);
 std::string tool_action;stock_native.tool_controls().action=[&](const std::string&id){tool_action=id;};
 tool_actions->flags&=~1U; // Vendor refresh can re-show its controls.
 data["step_reverse"]=true; // Retracting this head is allowed by its feeder.
 for(auto&head:data["heads"])head["can_extrude"]=true; // Hot enough to extrude or retract.
 stock_native.tool_data(data,25,220);stock_native.tick(true,true);
 assert(tool_actions->flags&1);assert(tool_rule->flags&1);
 // A gradient spool on the head draws all its colours over the stock colour
 // circle, as Home and the Filament cards do; a plain colour draws none.
 {
  // The filament tile (StockToolheadView::filament_tile); its appearance mask.
  const auto swatch=[&]()->fake::Node*{for(auto*n:tool_content->children)if(n->live&&n->x==12&&n->y==86&&n->w==180&&n->h==128)for(auto*m:n->children)if(m->clip_corner&&m->children.size()>2)return m;return nullptr;};
  auto gradient=data;
  for(auto&head:gradient["heads"])if(head.value("id","")=="h2")
   head["loaded"]={{"state","loaded"},{"source","external:h2"},{"identity",{{"brand","Generic"},{"material","PLA"},{"color","#ff0000"},
    {"appearance","gradient"},{"additional_colors",Json::array({"#0000ff"})}}}};
  stock_native.tool_data(gradient,25,220);stock_native.tick(true,true);
  auto*circle=swatch();assert(circle&&!(circle->flags&1)&&circle->children.size()>2);
  assert(circle->clip_corner&&!(circle->flags&2)&&circle->w==180&&circle->h==128);
  assert(circle->children.front()->background_color!=circle->children.back()->background_color);
  for(auto&head:gradient["heads"])if(head.value("id","")=="h2")head["loaded"]["identity"]["appearance"]="standard";
  stock_native.tool_data(gradient,25,220);stock_native.tick(true,true);
  assert(!swatch()||(swatch()->flags&1));
  stock_native.tool_data(data,25,220);stock_native.tick(true,true);
 }
 // Live dev-preview-5: Head 1's brand saved as Generic while openACE still
 // reported the IC3D identity recorded at load. The hand-fed head's card
 // shows its saved profile without reopening the editor.
 {
  Json status={{"extruder",{{"temperature",25.0},{"target",0.0}}}};
  Json ace={{"session_id",11}};
  ace["loaded"]["h0"]={{"state","loaded"},{"destination",{{"head","h0"},{"unit",nullptr},{"slot",nullptr}}},
   {"identity",{{"vendor","IC3D"},{"material","PLA"},{"color","#ffffff"}}}};
  auto loaded_brand=[&](const Json&a){
   const auto view=wmp_ui::native::project(status,a,true,"unused");
   return view.at("heads")[0].at("loaded");
  };
  auto before=loaded_brand(ace);assert(before.at("identity").value("brand","")=="IC3D");
  ace["management"]["identity_settings"]["h0"]["values"]={{"vendor","Generic"},{"material","PLA"},{"color","#ffffff"}};
  auto saved=loaded_brand(ace);
  assert(saved.value("source","")=="external:h0"&&saved.at("identity").value("brand","")=="Generic"&&saved.value("color_known",false));
  // Only a hand-fed head: an ACE slot's record is what is in the head.
  ace["loaded"]["h0"]["destination"]={{"unit","ace0"},{"slot",1}};
  assert(loaded_brand(ace).at("identity").value("brand","")=="IC3D");
  auto shown=data;for(auto&head:shown["heads"])if(head.value("id","")=="h2")head["loaded"]=saved;
  stock_native.tool_data(shown,25,220);stock_native.tick(true,true);
  bool generic=false;for(const auto&n:fake::nodes)if(n->live&&n->is_label&&n->text=="Generic PLA"&&n->parent->parent==tool_content&&n->parent->w==180)generic=true;
  assert(generic);
  stock_native.tool_data(data,25,220);stock_native.tick(true,true);
 }
 tool_rule->flags&=~1U;stock_native.tick(true,true);assert(tool_rule->flags&1);
 assert(tool_content->parent==tool_page&&tool_page->parent==fake::screen);
 for(unsigned i=0;i<4;++i){const auto&slot=tool_widgets.slots[i];
  assert(static_cast<fake::Node*>(slot.card)->parent==tool_content);
  // The stock cards stay hidden: the view draws the filament tile.
  assert(static_cast<fake::Node*>(slot.card)->flags&1);
 }
 fake::Node*retract=nullptr;
 for(const auto&node:fake::nodes)if(node->live&&node->text=="Retract\n25 mm")retract=node->parent;
 assert(retract&&retract->parent==tool_content);
 for(auto*n:tool_content->children){if(n->text=="Distance (mm)"||n->text=="Actual: 28 / 0 C")assert(n->text_color==0xffeeeeeeU);}
 fake::send(retract,7);assert(tool_action=="retract");
 const auto tool_allocations=fake::nodes.size();stock_native.tick(true,true);assert(fake::nodes.size()==tool_allocations);
 // "Head N": the head chip, found by its circled-number icon.
 auto tool_button=[&](const std::string&caption)->fake::Node*{
  if(caption.size()==6&&caption.compare(0,5,"Head ")==0){auto*icon=fake::head_icon(tool_content,caption[5]-'1');return icon?icon->parent:nullptr;}
  for(const auto&node:fake::nodes)if(node->live&&node->text==caption&&node->parent&&node->parent->parent==tool_content)return node->parent;
  return nullptr;};
 // A chip's number colour: the recolour, or the stock (text) colour.
 auto chip_colour=[&](unsigned head)->std::uint32_t{auto*icon=fake::head_icon(tool_content,int(head)-1);assert(icon);return icon->tint_opa[0]?icon->tint[0]:0xffeeeeeeU;};
 // The head chips: 48 px, no caption text, the stock circled numbers.
 for(unsigned i=1;i<=4;++i){auto*chip=tool_button("Head "+std::to_string(i));assert(chip&&chip->h==48&&chip->y==30);
  for(auto*c:chip->children)assert(!c->is_label||c->text.empty());}
 auto*edit_icon=tool_button("\xef\x8c\x84");assert(edit_icon&&edit_icon->background_opacity==0);
 assert(edit_icon->x==12+180-52&&edit_icon->y==86+128-52&&edit_icon->w==48&&edit_icon->h==48);
 tool_action.clear();fake::send(edit_icon,7);assert(tool_action.empty()&&(edit_icon->flags&1));
 tool_action.clear();tool_content->flags|=1;fake::send(edit_icon,7);assert(tool_action.empty());tool_content->flags&=~1U;
 for(int distance:{1,10,25,50})assert(tool_button(std::to_string(distance))->styles.back()==(distance==25?0x463c918U:0x463c908U));
 assert(!tool_button("5"));
 for(int distance:{1,10,25,50}){auto*b=tool_button(std::to_string(distance));assert(b->h==52&&b->w>=70);}
 // Retract/Extrude 138 x 92 with their line chevrons centred above/below.
 assert(retract->w==138&&retract->h==92&&retract->children.size()==2&&retract->children[1]->x==53&&retract->children[1]->y==8);
 auto*extrude=tool_button("Extrude\n25 mm");assert(extrude->h==92&&extrude->children.size()==2&&extrude->children[1]->y==74);
 assert(retract->children[1]->line_point_count==3&&extrude->children[1]->line_point_count==3);
 assert(retract->children[0]->text_alignment==2&&extrude->children[0]->text_alignment==2);
 assert(!tool_button("[25]"));
 stock_native.tool_data(data,10,220);stock_native.tick(true,true);
 assert(tool_button("10")->styles.back()==0x463c918U&&tool_button("25")->styles.back()==0x463c908U);
 auto tool_state=data;tool_state["fresh"]=true;tool_state["capabilities"]["step"]=true;tool_state["step_reverse"]=true;
 tool_state["sources"]=Json::array({{{"id","external:h2"},{"kind","external"},{"head","h2"},{"available",true}}});
 tool_state["heads"]=Json::array({{{"id","h2"},{"actual",28},{"target",0},{"loaded",{{"state","empty"}}}}});
 stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(!(tool_button("Load")->flags&1)&&(tool_button("Unload")->flags&1));
 assert(tool_button("Load")->w==180&&tool_button("Unload")->w==180&&tool_button("Load")->h==48);
 assert(tool_button("Load")->x==tool_button("Unload")->x&&tool_button("Load")->y==86+128+8);
 // Dock/Mount ends where Extrude ends.
 assert(tool_button("Mount state unknown")->h==48&&tool_button("Mount state unknown")->y+48==tool_button("Extrude\n25 mm")->y+tool_button("Extrude\n25 mm")->h);
 assert(tool_button("Load")->children[0]->text_alignment==2);
 // A shown label in the Tools content, the filament tile included.
 auto tool_label=[&](const std::string&caption){for(const auto&node:fake::nodes)if(node->live&&node->is_label&&node->text==caption&&!(node->flags&1)&&(node->parent==tool_content||(node->parent&&node->parent->parent==tool_content)))return true;return false;};
 assert(tool_label("Empty"));
 tool_state["heads"][0]["loaded"]["sensor_present"]=true;
 stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(tool_label("Inserted")&&!tool_label("Empty"));
 assert(!(tool_button("Load")->flags&1)&&(tool_button("Unload")->flags&1));
 tool_state["heads"][0]["loaded"]["sensor_present"]=false;
 stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(tool_label("Empty")&&!tool_label("Inserted"));
 // An empty hand-fed head: light tile, its circled number as the title.
 {fake::Node*tile=nullptr;for(auto*n:tool_content->children)if(n->live&&n->x==12&&n->y==86&&n->w==180)tile=n;
  assert(tile&&tile->background_color==TileArt::empty_fill&&fake::head_icon(tile,2)&&fake::head_icon(tile,2)->x==8);}
 // Error text alone does not disable Take; live SD/pause still does.
 for(bool sd:{false,true})for(bool paused:{false,true}){
  Json error_status={{"webhooks",{{"state","ready"}}},{"print_stats",{{"state","error"}}},{"virtual_sdcard",{{"is_active",sd}}},{"pause_resume",{{"is_paused",paused}}}};
  auto available=tool_state;available["owner"]="standalone";available["job"]=project(error_status,Json::object(),false,"test")["job"];
  available["capabilities"]["toolhead_action"]=true;available["attachment"]={{"state","empty"}};available["heads"][0]["mounting"]="No head mounted";
  stock_native.tool_data(available,25,220);stock_native.tick(true,true);auto*take=tool_button("Mount");assert(take);
  assert(bool(take->state&128)==(sd||paused));tool_action.clear();fake::send(take,7);assert((tool_action=="take-dock")==(!sd&&!paused));
 }
 auto mounted=tool_state;mounted["owner"]="standalone";mounted["job"]={{"state","idle"}};mounted["capabilities"]["toolhead_action"]=true;mounted["heads"][0]["mounting"]="Mounted";
 stock_native.tool_data(mounted,25,220);stock_native.tick(true,true);
 assert(chip_colour(3)==0xffff6600U);
 // Viewing a different head keeps the physical mount indicator on Head 4.
 auto other_mounted=mounted;
 other_mounted["heads"][0]["mounting"]="Not mounted";
 other_mounted["heads"].push_back({{"id","h3"},{"mounting","Mounted"}});
 stock_native.tool_data(other_mounted,25,220);stock_native.tick(true,true);
 assert(tool_button("Head 3")->styles.back()==0x463c918U);
 assert(chip_colour(3)==0xffeeeeeeU);
 assert(chip_colour(4)==0xffff6600U);
 // Exactly one chip is orange: the head on the carriage.
 {unsigned orange=0;for(unsigned i=1;i<=4;++i)if(chip_colour(i)==0xffff6600U)++orange;assert(orange==1);}
 // Nozzle type: normal caption and enabled when the nozzle dialog is
 // available (save_nozzle); disabled (stock disabled style) when refused.
 {auto nozzle_state=other_mounted;nozzle_state["capabilities"]["save_nozzle"]=true;
  stock_native.tool_data(nozzle_state,25,220);stock_native.tick(true,true);
  fake::Node*nozzle=nullptr;
  for(const auto&n:fake::nodes)if(n->live&&n->is_label&&n->text.find(" / ")!=std::string::npos&&n->text.find(" C")==std::string::npos&&n->parent&&n->parent->parent==tool_content)nozzle=n->parent;
  assert(nozzle&&!(nozzle->state&128)&&nozzle->children[0]->text_color==lv::theme::text&&nozzle->background_opacity!=0);
  tool_action.clear();fake::send(nozzle,7);assert(tool_action=="nozzle");
  nozzle_state["capabilities"]["save_nozzle"]=false;stock_native.tool_data(nozzle_state,25,220);stock_native.tick(true,true);
  assert((nozzle->state&128)&&nozzle->children[0]->text_color==lv::theme::text);
  tool_action.clear();fake::send(nozzle,7);assert(tool_action.empty());}
 other_mounted["fresh"]=false;stock_native.tool_data(other_mounted,25,220);stock_native.tick(true,true);
 assert(chip_colour(4)==0xffeeeeeeU);
 stock_native.tool_data(mounted,25,220);stock_native.tick(true,true);
 assert(tool_button("Dock")&&!(tool_button("Dock")->state&128));tool_action.clear();fake::send(tool_button("Dock"),7);assert(tool_action=="take-dock");
 for(bool allowed:{false,true})for(bool fresh:{false,true})for(const auto*op:{"complete","pending","running"}){
  auto fault=mounted;fault["job"]["state"]="paused";fault["fresh"]=fresh;
  fault["toolchange_pause"]={{"manual_toolhead_available",allowed}};fault["toolhead_operation"]={{"state",op}};
  stock_native.tool_data(fault,25,220);stock_native.tick(true,true);
  auto*dock=tool_button(fresh?"Dock":"Mount state unknown");assert(dock);const bool enabled=allowed&&fresh&&std::string(op)=="complete";
  assert(bool(dock->state&128)==!enabled);tool_action.clear();fake::send(dock,7);assert((tool_action=="take-dock")==enabled);
 }
 for(const auto*head:{"h2","h3"})for(const auto*action:{"dock","take"}){
  auto ordinary=mounted;ordinary["job"]["state"]="paused";ordinary.erase("toolchange_pause");
  ordinary["paused_toolhead_actions"]={{"head",head},{"actions",Json::array({action})}};
  stock_native.tool_data(ordinary,25,220);stock_native.tick(true,true);
  const bool allowed=std::string(head)=="h2"&&std::string(action)=="dock";
  assert(bool(tool_button("Dock")->state&128)==!allowed);
  tool_action.clear();fake::send(tool_button("Dock"),7);assert((tool_action=="take-dock")==allowed);
 }
 mounted["toolhead_operation"]={{"state","running"}};stock_native.tool_data(mounted,25,220);stock_native.tick(true,true);
 assert(tool_button("Dock")->state&128);tool_action.clear();fake::send(tool_button("Dock"),7);assert(tool_action.empty());
 mounted["toolhead_operation"]=Json::object();mounted["heads"][0]["mounting"]="Not mounted";
 stock_native.tool_data(mounted,25,220);stock_native.tick(true,true);assert(tool_button("Mount")&&!(tool_button("Mount")->state&128));
 auto inserted=mounted;inserted["capabilities"]["confirm_filament"]=true;
 inserted["heads"][0]["loaded"]={{"state","empty"},{"sensor_present",true}};
 stock_native.tool_data(inserted,25,220);stock_native.tick(true,true);
 assert(!tool_button("Check filament"));
 assert(tool_button("Load")&&!(tool_button("Load")->state&128));
 inserted["heads"][0]["loaded"]["state"]="loaded";
 stock_native.tool_data(inserted,25,220);stock_native.tick(true,true);
 assert(stock_native.tool_controls().edit_allowed());
 assert(!tool_button("Check filament"));
 mounted["owner"]="openace";
 stock_native.tool_data(mounted,25,220);stock_native.tick(true,true);
 assert(tool_button("Mount")&&!(tool_button("Mount")->state&128));
 for(bool supported:{false,true})for(bool attached:{false,true}){
  auto paused_head=mounted;paused_head["job"]["state"]="paused";
  paused_head["toolhead_paused_available"]=supported;
  paused_head["heads"][0]["mounting"]=attached?"Mounted":"Not mounted";
  stock_native.tool_data(paused_head,25,220);stock_native.tick(true,true);
  auto*button=tool_button(attached?"Dock":"Mount");assert(button);
  assert(bool(button->state&128)==!supported);
  tool_action.clear();fake::send(button,7);
  assert(tool_action==(supported?"take-dock":""));
 }
 mounted["capabilities"]["toolhead_action"]=false;
 stock_native.tool_data(mounted,25,220);stock_native.tick(true,true);
 assert(tool_button("Mount")->state&128);
 auto ace_empty=tool_state;ace_empty["sources"].push_back({{"id","ace:0"},{"kind","ace"},{"head","h2"},{"available",false}});
 stock_native.tool_data(ace_empty,25,220);stock_native.tick(true,true);
 assert(tool_button("Load")->flags&1);assert(!stock_native.tool_controls().edit_allowed());
 stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);

 // Filament part-way in the tube names its slot and shows that slot's colour.
 {
  auto transit=tool_state;
  transit["heads"][0]["loaded"]={{"state","in_transit"},{"source_label","A3"},{"unload_review_source","ace0:2"},
   {"transit_identity",{{"brand","SUNLU"},{"material","PLA"},{"color","#CD001A"}}}};
  stock_native.tool_data(transit,25,220);stock_native.tick(true,true);
  // The tile names the slot ("A3", circled 3 right) and takes the slot's colour.
  const auto tile=[&]()->fake::Node*{for(auto*n:tool_content->children)if(n->live&&n->x==12&&n->y==86&&n->w==180)return n;return nullptr;};
  const auto in_tile=[&](const std::string&text){for(auto*n:tile()->children)if(n->is_label&&n->text==text)return true;return false;};
  assert(tile()&&tile()->background_color==0xffcd001aU&&in_tile("A3")&&in_tile("In the tube")&&fake::head_icon(tile(),2));
  transit["heads"][0]["loaded"].erase("transit_identity");transit["heads"][0]["loaded"].erase("source_label");
  stock_native.tool_data(transit,25,220);stock_native.tick(true,true);
  assert(in_tile("In the tube")&&!in_tile("A3")&&tile()->background_color==TileArt::unknown_fill);
 }
 tool_state["heads"][0]["loaded"]={{"state","loaded"}};
 stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert((tool_button("Load")->flags&1)&&!(tool_button("Unload")->flags&1));
 assert(!tool_button("Filament identity unknown\nLoaded"));
 // Loaded with no recorded identity: grey tile reading "Unknown filament".
 assert(tool_label("Unknown filament"));
 // An interrupted backend operation must block controls even after the UI
 // loses its local busy record. Synthetic clicks must not bypass disabling.
 for(const auto*operation:{"filament_operation","toolhead_operation"}){
  auto history=tool_state;history[operation]={{"state","unknown"}};
  stock_native.tool_data(history,25,220);stock_native.tick(true,true);
  auto*unload=tool_button("Unload");assert(unload&&!(unload->state&128));
  tool_action.clear();fake::send(unload,7);assert(tool_action=="unload");
  auto running=tool_state;running[operation]={{"state","running"}};
  stock_native.tool_data(running,25,220);stock_native.tick(true,true);
  for(const auto*caption:{"Load","Unload","Retract\n25 mm","Extrude\n25 mm"}){
   auto*control=tool_button(caption);assert(control&&(control->state&128));
   tool_action.clear();fake::send(control,7);assert(tool_action.empty());
  }
  // Heater Off is never held by a running operation.
  auto*off=tool_button("X");assert(off&&!(off->state&128));
  tool_action.clear();fake::send(off,7);assert(tool_action=="off");
 }
 stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 tool_action.clear();fake::send(tool_button("Unload"),7);assert(tool_action=="unload");
 tool_action.clear();fake::send(tool_button("Load"),7);assert(tool_action.empty());

 {
  auto coordinated=tool_state;coordinated["filament_service_hold"]=true;
  coordinated["filament_service"]={{"head","h2"},{"action","load"},{"state","waiting"},
   {"cancel_requested",false},{"result",{{"waiting",{{"kind","insert_filament"}}}}}};
  stock_native.tool_data(coordinated,25,220);stock_native.tick(true,true);
  bool progress_visible=false;
  for(auto*n:tool_content->children){
   if(n->text=="Load - Head 3\nInsert filament")progress_visible=!(n->flags&1);
   if(n->text=="Distance (mm)")assert(n->flags&1);
  }
  assert(progress_visible);
  for(const auto*caption:{"Load","Unload","Retract\n25 mm","Extrude\n25 mm"}){
   auto*control=tool_button(caption);assert(control&&(control->state&128));
   tool_action.clear();fake::send(control,7);assert(tool_action.empty());
  }
  // Heater Off is never held by a running operation.
  auto*off=tool_button("X");assert(off&&!(off->state&128));
  tool_action.clear();fake::send(off,7);assert(tool_action=="off");
  stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
  for(auto*n:tool_content->children)if(n->text=="Distance (mm)")assert(!(n->flags&1));
 }

 tool_state["tool_ui_busy"]={{"pending",true},{"action","retract"},{"head","h2"}};
 stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(tool_button("Retracting...")&&(tool_button("Retracting...")->state&128));
 tool_state["tool_ui_busy"]["can_stop_step"]=true;stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(tool_button("Stop retracting")&&!(tool_button("Stop retracting")->state&128));
 tool_action.clear();fake::send(tool_button("Stop retracting"),7);assert(tool_action=="retract");
 // Stopping a movement does not depend on status age.
 tool_state["fresh"]=false;stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(tool_button("Stop retracting")&&!(tool_button("Stop retracting")->state&128));
 tool_state["fresh"]=true;tool_state["tool_ui_busy"]["can_stop_step"]=false;
 stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(edit_icon->state&128);tool_action.clear();fake::send(edit_icon,7);assert(tool_action.empty());
 assert(tool_button("Extrude\n25 mm")->state&128);
 for(unsigned i=0;i<4;++i)assert(tool_button("Head "+std::to_string(i+1))->styles.back()==(i==2?0x463c918U:0x463c908U));
 tool_state["tool_ui_busy"]["queue_jog"]=true;tool_state["step_reverse"]=true;
 for(auto&head:tool_state["heads"])head["can_extrude"]=true;
 stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(!(tool_button("Retract\n25 mm")->state&128));
 assert(!(tool_button("Extrude\n25 mm")->state&128));
 tool_action.clear();fake::send(tool_button("Extrude\n25 mm"),7);assert(tool_action=="extrude");
 tool_state["tool_ui_busy"].erase("queue_jog");
 // A running operation offers Progress; there is no Refresh/Recover step.
 tool_state["tool_ui_busy"]["reviewable"]=true;
 stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(tool_button("Progress")&&!(tool_button("Progress")->flags&1)&&!tool_button("Refresh result"));
 tool_action.clear();fake::send(tool_button("Progress"),7);assert(tool_action=="view-operation");
 tool_state["tool_ui_busy"]["reviewable"]=false;
 tool_state["tool_ui_busy"]["pending"]=false;stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(!(tool_button("Retract\n25 mm")->state&128));
 tool_state["step_reverse"]=false;stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(tool_button("Retract\n25 mm")->state&128);
 tool_action.clear();fake::send(tool_button("Retract\n25 mm"),7);assert(tool_action.empty());
 tool_state["step_reverse"]=true;stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 tool_state["step_reverse_heads"]={{"h0",true},{"h2",false}};
 stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(tool_button("Retract\n25 mm")->state&128);
 tool_state["step_reverse_heads"]["h2"]=true;
 stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(!(tool_button("Retract\n25 mm")->state&128));
 tool_state.erase("step_reverse_heads");
 tool_state["heads"][0]["loaded"]={{"state","unknown"}};
 stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(!tool_button("Filament identity unknown\nCheck filament"));
 // Unknown filament: Load is offered (the procedure asks to insert).
 assert(!(tool_button("Load")->flags&1)&&(tool_button("Unload")->flags&1));
 tool_state["owner"]="standalone";stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 tool_state["tool_ui_busy"]["pending"]=true;stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(!(edit_icon->state&128));tool_action.clear();fake::send(edit_icon,7);assert(tool_action=="edit-filament");
 tool_state["tool_ui_busy"]["pending"]=false;stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(!tool_button("Check filament"));
 tool_state["heads"][0]["mounting"]="Mounted";
 stock_native.tool_data(tool_state,25,220);stock_native.message("");stock_native.tick(true,true);
 assert(tool_tips->text=="Toolhead management - Mounted"&&tool_tips->y+tool_tips->h<=32);assert(tool_button("Dock")&&(tool_button("Dock")->state&128));
 stock_native.message("Operation refused");stock_native.tick(true,true);assert(tool_tips->text=="Operation refused");stock_native.message("");
 // The banner follows live status: a press's message ends once status moves
 // on, and progress comes from the operation that is actually running.
 {
  stock_native.message("Running filament procedure.");stock_native.tick(true,true);assert(tool_tips->text=="Running filament procedure.");
  auto live=tool_state;live["filament_operation"]={{"id","l1"},{"head","h3"},{"action","load"},{"state","running"}};
  stock_native.tool_data(live,25,220);stock_native.tick(true,true);assert(tool_tips->text=="Loading filament into Head 4...");
  live["filament_operation"]["cancel_requested"]=true;stock_native.tool_data(live,25,220);stock_native.tick(true,true);assert(tool_tips->text=="Stopping...");
  live["filament_operation"]["state"]="failed";stock_native.tool_data(live,25,220);stock_native.tick(true,true);
  assert(tool_tips->text=="Toolhead management - Mounted");
  auto heating=tool_state;heating["heads"][0]["target"]=180;heating["heads"][0]["actual"]=100;
  stock_native.tool_data(heating,25,220);stock_native.tick(true,true);assert(tool_tips->text=="Head 3 heating to 180 °C.");
  heating["heads"][0]["actual"]=180;stock_native.tool_data(heating,25,220);stock_native.tick(true,true);
  assert(tool_tips->text=="Toolhead management - Mounted");
  stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 }
 // A running jog on this head shows a finger-sized Stop, from the live
 // movement record only, even when status is stale.
 {
  auto jog=tool_state;jog["extruder_service"]={{"id","j1"},{"head","h2"},{"state","running"}};
  stock_native.tool_data(jog,25,220);stock_native.tick(true,true);
  auto*stop=tool_button("Stop");assert(stop&&!(stop->flags&1)&&!(stop->state&128)&&stop->h>=44&&stop->w>=180);
  assert(tool_button("Load")->flags&1);
  tool_action.clear();fake::send(stop,7);assert(tool_action=="stop-jog");
  jog["fresh"]=false;stock_native.tool_data(jog,25,220);stock_native.tick(true,true);
  assert(!(tool_button("Stop")->flags&1)&&!(tool_button("Stop")->state&128));
  stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);assert(tool_button("Stop")->flags&1);
 }
 tool_state["heads"][0]["mounting"]="Not mounted";stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(tool_tips->text=="Toolhead management - Not mounted");assert(tool_button("Mount"));
 tool_state["heads"][0]["mounting"]="bogus";stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(tool_tips->text=="Toolhead management - Attachment unknown");
 stock_native.tick(false,false);assert(tool_tips->text=="Printer status unavailable");stock_native.tick(true,true);

 tool_state["tool_ui_busy"]={{"pending",true},{"action","load"},{"head","h2"}};
 stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(tool_button("Progress")&&!(tool_button("Progress")->flags&1));
 // An interrupted operation offers no Recover step.
 tool_state["tool_ui_busy"]={{"interrupted",true}};stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(!tool_button("Recover")&&(tool_button("Progress")->flags&1));
 tool_state["tool_ui_busy"]={{"reviewable",true}};stock_native.tool_data(tool_state,25,220);
 for(int content_width:{640,670})for(int content_height:{300,320,340}){
  tool_content->w=content_width;
  tool_content->h=content_height;stock_native.tick(true,true);assert(!tool_button("Check filament"));
  auto*result=tool_button("Progress");assert(!(result->flags&1)&&result->x+result->w<=content_width);
  for(const auto*caption:{"Mount state unknown","X"}){
   auto*other=tool_button(caption);assert(result->x+result->w<=other->x||other->x+other->w<=result->x||result->y+result->h<=other->y||other->y+other->h<=result->y);
  }
 }
 tool_content->h=340;stock_native.tick(true,true);

 // Preserve stock identity objects while switching heads; tabs never dispatch
 // a vendor take/load callback. Stock colour/material clicks enter WM+ editing.
 unsigned tool_head_selected=99;
 stock_native.select_tool=[&](unsigned h){tool_head_selected=h;stock_native.tool_mode(true,h);};
 stock_native.message("Old head result");fake::send(tool_button("Head 1"),7);assert(tool_head_selected==0);
 stock_native.tick(true,true);
 assert(tool_tips->text.find("Old head result")==std::string::npos);
 // The stock cards stay hidden in Tools; head 1's chip is now the selected one.
 for(unsigned i=0;i<4;++i)assert(static_cast<fake::Node*>(tool_widgets.slots[i].card)->flags&1);
 assert(tool_button("Head 1")->styles.back()==0x463c918U&&tool_button("Head 3")->styles.back()==0x463c908U);
 fake::Event stock_material_click{static_cast<fake::Node*>(tool_widgets.slots[0].material),7,reinterpret_cast<void*>(12)};
 tool_action.clear();assert(stock_native.intercept(&stock_material_click));assert(tool_action.empty());
 stock_native.interaction_blocked(true);tool_action.clear();tool_head_selected=99;
 fake::send(tool_button("Head 2"),7);assert(tool_head_selected==99);
 assert(stock_native.intercept(&stock_material_click)&&tool_action.empty());
 stock_native.interaction_blocked(false);stock_native.tick(false,false);
 fake::send(tool_button("Head 2"),7);assert(tool_head_selected==99);
 assert(stock_native.intercept(&stock_material_click)&&tool_action.empty());
 stock_native.tool_mode(true,2);stock_native.tick(true,true);
 auto known_identity=tool_state;
 known_identity["heads"][0]["loaded"]={{"state","loaded"},{"identity",{{"brand","Example"},{"material","PETG"},{"color","#cd001a"}}}};
 stock_native.tool_data(known_identity,25,220);stock_native.tick(true,true);
 // The tile shows the identity once: fill colour and "Example PETG".
 assert(tool_label("Example PETG"));
 for(auto*n:tool_content->children)assert(n->text!="PETG");
 {fake::Node*tile=nullptr;for(auto*n:tool_content->children)if(n->live&&n->x==12&&n->y==86&&n->w==180)tile=n;assert(tile&&tile->background_color==0xffcd001aU);
  // Hand-fed: the circled number is the title; a tap on the tile edits, as the pencil does.
  assert(fake::head_icon(tile,2)&&fake::head_icon(tile,2)->x==8&&fake::head_words(tool_content)==0);
  tool_action.clear();fake::send(tile,7);assert(tool_action==(stock_native.tool_controls().edit_allowed()?"edit-filament":""));
  // ACE-fed: the slot id left, the circled number right on the same line.
  auto ace_fed=known_identity;ace_fed["sources"]=Json::array({{{"id","ace0:2"},{"kind","ace"},{"unit","ace0"},{"slot",2},{"label","A3"},{"head","h2"},{"available",true}}});
  ace_fed["heads"][0]["loaded"]["source"]="ace0:2";
  stock_native.tool_data(ace_fed,25,220);stock_native.tick(true,true);
  fake::Node*id=nullptr;for(auto*n:tile->children)if(n->is_label&&n->text=="A3")id=n;
  auto*icon=fake::head_icon(tile,2);
  assert(id&&icon&&icon->x+icon->w==180-8&&icon->y<id->y+id->h&&id->y<icon->y+icon->h&&tool_label("Example PETG"));
  // A tap on an ACE-fed tile refuses in the hint line, by the slot's name.
  assert(!stock_native.tool_controls().edit_allowed());tool_action.clear();fake::send(tile,7);assert(tool_action.empty());
  stock_native.tick(true,true);assert(tool_tips->text.find("Edit A3 on the Filament tab.")!=std::string::npos);
  // Without an openACE label: the unit's display name and slot, as the
  // Filament tray names the unit, never the unit id ("ace0").
  const auto no_unit_ids=[&]{for(const auto&n:fake::nodes){if(!n->live||!n->is_label)continue;
    bool under=false;for(auto*p=n.get();p;p=p->parent)if(p==tool_content)under=true;
    if(under)for(char d='0';d<='9';++d)assert(n->text.find(std::string("ace")+d)==std::string::npos);}};
  auto unlabelled=ace_fed;unlabelled["sources"][0].erase("label");
  unlabelled["units"]=Json::array({{{"id","ace0"},{"name",""},{"connected",true}}});
  stock_native.tool_data(unlabelled,25,220);stock_native.tick(true,true);
  tool_action.clear();fake::send(tile,7);stock_native.tick(true,true);
  assert(tool_action.empty()&&tool_tips->text.find("Edit ACE 1 / Slot 3 on the Filament tab.")!=std::string::npos);
  assert(tool_label("ACE 1 / Slot 3"));no_unit_ids();
  // A unit named by its id, and a lettered unit.
  unlabelled["units"][0]["name"]="ace0";stock_native.tool_data(unlabelled,25,220);stock_native.tick(true,true);
  fake::send(tile,7);stock_native.tick(true,true);
  assert(tool_tips->text.find("Edit ACE 1 / Slot 3 on the Filament tab.")!=std::string::npos);no_unit_ids();
  unlabelled["units"][0]["label"]="A";stock_native.tool_data(unlabelled,25,220);stock_native.tick(true,true);
  fake::send(tile,7);stock_native.tick(true,true);
  assert(tool_tips->text.find("Edit ACE A / Slot 3 on the Filament tab.")!=std::string::npos&&tool_label("ACE A / Slot 3"));no_unit_ids();
  // A unit that is not listed: the tile names the slot, the hint "this slot".
  unlabelled.erase("units");stock_native.tool_data(unlabelled,25,220);stock_native.tick(true,true);
  fake::send(tile,7);stock_native.tick(true,true);
  assert(tool_tips->text.find("Edit this slot on the Filament tab.")!=std::string::npos&&tool_label("Slot 3"));no_unit_ids();
  stock_native.tool_data(known_identity,25,220);stock_native.tick(true,true);}
 {auto*chip=tool_button("Head 1");tool_content->flags|=1;tool_head_selected=99;fake::send(chip,7);assert(tool_head_selected==99);tool_content->flags&=~1U;}

 tool_state["owner"]="openace";stock_native.tool_data(tool_state,25,220);stock_native.tick(true,true);
 assert(!tool_button("Check filament"));


 // Reconstruct stock page for ACE mode (same structure as the stock constructor).
 fake::del(tool_page);stock_native.tick(true,true);
 auto*integrated_page=fake::make(fake::screen);auto*integrated_content=fake::make(integrated_page);integrated_content->w=670;integrated_content->h=340;
 auto*integrated_actions=fake::make(integrated_content);auto*integrated_tips=fake::make(integrated_content);
 StockFilamentWidgets integrated;integrated.content=integrated_content;integrated.count=4;
 for(auto&slot:integrated.slots){slot.card=fake::make(integrated_content);slot.number=fake::make(slot.card);slot.colour=fake::make(slot.card);slot.material=fake::make(slot.card);slot.material_label=fake::make(slot.material);}
 stock_native.ace_mode(true,1);stock_native.tool_data(data,10,220);stock_native.attach(integrated,integrated_page,integrated_actions,integrated_tips);stock_native.tick(true,true);
 assert(integrated_tips->flags&1);assert(integrated_actions->flags&1);
 for(const auto&slot:integrated.slots){
  auto*card=static_cast<fake::Node*>(slot.card);
  auto*number=static_cast<fake::Node*>(slot.number);
  assert(card->children.size()==3&&number->parent==card&&!(number->flags&1));
  assert(number->x==(card->w-35)/2&&number->y==2);
 }
 unsigned chosen_head=99;stock_native.select_tool=[&](unsigned h){chosen_head=h;stock_native.ace_mode(true,h);};
 fake::Event ace_head_click{static_cast<fake::Node*>(integrated.slots[2].card),7,reinterpret_cast<void*>(6)};
 assert(stock_native.intercept(&ace_head_click)&&chosen_head==2);stock_native.tick(true,true);
 fake::Node*integrated_scroll=nullptr;
 // No FINISH outside setup: the trays take the 46 px footer too (340-52-4).
 for(auto*child:integrated_content->children)if(child->dir==12){integrated_scroll=child;assert(child->y==52&&child->h==284);}
 assert(integrated_scroll&&integrated_scroll->background_opacity==0);
 // During setup the bottom 46 px hold FINISH and its notice.
 stock_native.onboarding(true);stock_native.tick(true,true);assert(integrated_scroll->h==238);
 stock_native.onboarding(false);stock_native.tick(true,true);assert(integrated_scroll->h==284);
 assert(stock_native.intercept(&ace_head_click));stock_native.tick(true,true);
 for(unsigned i=0;i<4;++i)assert(static_cast<fake::Node*>(integrated.slots[i].card)->styles.back()==0x463c908U);
 // Modal edges must not reveal overview head tabs, even after vendor refresh.
 fake::Node*edit_unit=nullptr;
 for(const auto&node:fake::nodes)if(node->live&&node->text=="Edit unit")for(auto*p=node->parent;p;p=p->parent)if(p==integrated_content)edit_unit=node->parent;
 assert(edit_unit);fake::send(edit_unit,7);stock_native.tick(true,true);
 assert(stock_native.ace_controls().modal_active()&&integrated_scroll->background_opacity==255);
 for(const auto&slot:integrated.slots){auto*card=static_cast<fake::Node*>(slot.card);assert(card->flags&1);card->flags&=~1U;}
 stock_native.tick(true,true);
 for(const auto&slot:integrated.slots)assert(static_cast<fake::Node*>(slot.card)->flags&1);
 stock_native.ace_controls().discard_drafts();stock_native.tick(true,true);
 assert(integrated_scroll->background_opacity==0);
 for(const auto&slot:integrated.slots)assert(!(static_cast<fake::Node*>(slot.card)->flags&1));
 fake::del(integrated_page);stock_native.tick(true,true);

 // A loaded external source offers Unload; selecting it only requests a review.
 {
  auto external=data;external["units"]=Json::array();external["candidates"]=Json::array();
  external["sources"]=Json::array({{{"id","external:h0"},{"kind","external"},{"head","h0"},{"name","Head 1"},{"available",true},{"identity",{{"brand","Generic"},{"material","PLA"},{"color","#888888"}}}}});
  external["heads"][0]["loaded"]={{"state","loaded"},{"source","external:h0"}};
  auto*parent=fake::make(fake::screen);StockAceFilaments view;std::string action;
  view.action=[&](const std::string&id){action=id;};view.mount(parent);view.update(external,"",670,340);
  auto find=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text)for(auto*p=n->parent;p;p=p->parent)if(p==parent)return n->parent;return static_cast<fake::Node*>(nullptr);};
  // Unrecorded filament: grey tile, "Unknown filament", Unload (48 px).
  assert(find("Unknown filament")&&find("Unload")&&find("Unload")->h==48&&!find("Generic PLA"));
  assert(find("Connect an ACE unit to begin setup."));
  auto named=external;
  named["units"]=Json::array({{{"id","ace0"},{"label","A"},{"name",""},{"connected",true}}});
  view.update(named,"",670,340);
  assert(find("ACE A")&&!find("ACE A - connected"));
  named["units"][0]["name"]="left";
  view.update(named,"",670,340);
  assert(find("ACE A - left")&&!find("ACE A - left - connected"));
  named["units"][0]["connected"]=false;
  view.update(named,"",670,340);
  assert(find("ACE A - left")->flags&1);
  auto standalone_empty=external;standalone_empty["owner"]="standalone";view.update(standalone_empty,"",670,340);
  assert(!find("Connect an ACE unit to begin setup."));
  auto stale_empty=external;stale_empty["fresh"]=false;view.update(stale_empty,"",670,340);
  assert(find("ACE status unavailable. Waiting for connection."));
  view.update(external,"",670,340);
  // Presence identity, rather than configured defaults, drives the card, and
  // changing it while still loaded must invalidate the cached layout.
  external["heads"][0]["loaded"]["identity"]={{"brand","SUNLU"},{"material","PETG"},{"color","#00FF00"}};
  view.update(external,"",670,340);
  assert(find("SUNLU")&&find("PETG")&&!find("Unknown filament")&&!find("Generic PLA"));
  external["heads"][0]["loaded"]["identity"]={{"brand","Kexcelled"},{"material","PLA Matte"},{"color","#7D8A92"}};
  view.update(external,"",670,340);
  assert(find("Kexcelled")&&find("PLA Matte")&&!find("Kexcelled PLA Matte"));
  auto*identity_card=find("Kexcelled");assert(identity_card==find("PLA Matte"));
  for(auto*n:identity_card->children)if(n->text=="Kexcelled"||n->text=="PLA Matte")assert(n->h==20&&n->y+n->h<=identity_card->h);
  // Hand-fed tiles show their circled number as the title, nothing right of it.
  {auto*title=fake::head_icon(identity_card,0);assert(title&&title->parent==identity_card&&title->x==8&&!fake::head_icon(identity_card,-1));
   assert(fake::head_words(identity_card)==0);}
  external["heads"][0]["loaded"]["state"]="empty";view.update(external,"",670,340);
  assert(find("Load")&&!find("Kexcelled")&&!find("PLA Matte")&&!find("Unknown filament"));
  fake::send(find("Load"),7);assert(action=="load-source:external:h0");action.clear();
  // A stale or unavailable direct Load must not dispatch through this shortcut.
  external["sources"][0]["available"]=false;view.update(external,"",670,340);
  fake::send(find("Load"),7);assert(action.empty());
  external["sources"][0]["available"]=true;external["fresh"]=false;view.update(external,"",670,340);
  fake::send(find("Load"),7);assert(action.empty());external["fresh"]=true;

  // A paused external head can open the real load editor, but an open
  // editor must not silently transfer to another pause or to idle.
  auto paused=external;paused["owner"]="standalone";paused["job"]["state"]="paused";
  paused["paused_filament"]={{"available",true},{"head","h0"},{"origin",{{"head","h0"},{"session",paused.value("session","")},{"id",std::string(32,'a')},{"file_position",120}}}};
  paused["brands"]=native::filament_brands(Json::array());
  view.update(paused,"",670,340);view.open_load("external:h0");view.update(paused,"",670,340);
  assert(view.loading()&&view.identity_ready());
  assert(find("NEXT")&&!find("SAVE"));
  // Brand grid is a draft-only subdialog. It retains controls during sync,
  // paginates the full list and Cancel preserves the parent load editor.
  assert(find("Generic"));
  auto*brand_field=find("Generic");
  assert(brand_field->children.front()->text_alignment==0&&brand_field->children.front()->x==0);
  fake::send(brand_field,7);view.update(paused,"",670,340);
  assert(find("Select brand")&&find("Generic")&&find("Next"));
  assert(find("Generic")->background_color==0xffbf4900U);
  while(!(find("Previous")->state&128)){fake::send(find("Previous"),7);view.update(paused,"",670,340);}
  assert(find("3D BEST-Q"));
  auto*first_brand=find("3D BEST-Q");const auto brand_nodes=fake::nodes.size();
  auto refreshed=paused;refreshed["heads"][0]["actual"]=123;
  view.update(refreshed,"",670,340);assert(find("3D BEST-Q")==first_brand&&fake::nodes.size()==brand_nodes);
  fake::send(find("Next"),7);view.update(paused,"",670,340);
  assert(!find("3D BEST-Q")&&find("Previous"));
  unsigned grid_pages=1;
  while(!(find("Next")->state&128)){assert(++grid_pages<20);fake::send(find("Next"),7);view.update(paused,"",670,340);}
  assert(find("Zyltech"));
  while(!(find("Previous")->state&128)){fake::send(find("Previous"),7);view.update(paused,"",670,340);}
  assert(find("3D BEST-Q"));
  fake::send(find("3D BEST-Q"),7);view.update(paused,"",670,340);
  assert(view.draft_identity()["brand"]=="3D BEST-Q"&&view.loading()&&action.empty());
  fake::send(find("3D BEST-Q"),7);view.update(paused,"",670,340);
  auto stale_brands=paused;stale_brands["fresh"]=false;view.update(stale_brands,"",670,340);
  fake::send(find("3D-Fuel"),7);assert(view.draft_identity()["brand"]=="3D BEST-Q");
  fake::send(find("BACK"),7);view.update(stale_brands,"",670,340);
  assert(view.loading()&&!find("Select brand")&&view.draft_identity()["brand"]=="3D BEST-Q");
  view.update(paused,"",670,340);

  auto no_position=paused;no_position["filament_position"]={{"ready",false},{"reason","Z position was lost. Keep the print paused; do not home Z over the print."}};
  view.update(no_position,"",670,340);assert(!view.identity_ready());
  assert(find("Z position was lost. Keep the print paused; do not home Z over the print."));
  for(const auto&n:fake::nodes)if(n->live&&n->text=="Z position was lost. Keep the print paused; do not home Z over the print.")assert(n->h!=-1);
  assert(find("NEXT")&&(find("NEXT")->state&128));
  view.update(paused,"",670,340);assert(view.identity_ready());
  auto changed_pause=paused;changed_pause["paused_filament"]["origin"]["id"]=std::string(32,'b');
  // A pause or source change elsewhere does not lock the draft.
  view.update(changed_pause,"",670,340);assert(view.identity_ready());
  view.discard_drafts();view.update(paused,"",670,340);view.open_load("external:h0");view.update(paused,"",670,340);
  assert(view.identity_ready());view.discard_drafts();
  // Hand-fed M600: the slicer's filament is a hint line; a mismatch warning
  // from the Load plan is a line too, never a confirmation.
  {
   auto m600=paused;m600["paused_filament"]["filament_change"]=true;
   m600["paused_filament"]["declared_filament"]={{"id",3},{"file_tool",0},{"material","PETG"},{"color","#00ff00"},{"name","Leaf"}};
   m600["procedures"]=Json::array({{{"head","h0"},{"action","load"},{"source","external:h0"},
    {"temperature_description","Load temperature: 240 C. Slicer filament is PETG #00ff00; the selected filament is PLA #ffffff. The print continues with the selected filament."}}});
   auto contains=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text.find(text)!=std::string::npos)return true;return false;};
   view.update(m600,"",670,340);view.open_load("external:h0");view.update(m600,"",670,340);
   assert(contains("Slicer filament: Leaf (PETG) #00ff00")&&contains("The print continues with the selected filament."));
   assert(view.identity_ready()&&find("NEXT")&&!(find("NEXT")->state&128)&&!find("CONTINUE")&&!find("Confirm"));
   m600["paused_filament"]["declared_filament"]=nullptr;view.update(m600,"",670,340);assert(!contains("Slicer filament: Leaf"));
   view.discard_drafts();
  }

  // External Load exposes the backend-selected temperature, including changes
  // that do not alter spool metadata or rebuild the whole screen.
  auto thermal=external;thermal["owner"]="standalone";thermal["job"]={{"state","idle"}};
  thermal["procedures"]=Json::array({{{"head","h0"},{"action","load"},{"source","external:h0"},{"temperature_description","Load temperature: 245 C. Material transition."}}});
  view.update(thermal,"",670,340);view.open_load("external:h0");view.update(thermal,"",670,340);
  assert(find("Load temperature: 245 C. Material transition."));
  thermal["procedures"][0]["temperature_description"]="Load temperature: 240 C. Material transition.";
  view.update(thermal,"",670,340);
  assert(find("Load temperature: 240 C. Material transition.")&&!find("Load temperature: 245 C. Material transition."));
  thermal["procedures"]=Json::array();thermal["procedure_errors"]={{"h0:load","No shared nozzle temperature range"}};
  view.update(thermal,"",670,340);assert(find("No shared nozzle temperature range"));
  thermal["fresh"]=false;view.update(thermal,"",670,340);
  assert(find("Printer status unavailable.")&&!find("No shared nozzle temperature range"));
  view.discard_drafts();

  external["heads"][0]["loaded"]["state"]="loaded";view.update(external,"",670,340);
  auto*card=fake::head_icon(parent,0)->parent;assert(card);fake::send(card,7);view.update(external,"",670,340);
  auto*unload=find("Unload");assert(unload&&!(unload->state&128)&&!find("Load"));assert(action.empty());
  fake::send(unload,7);assert(action=="unload-source:external:h0");
  external["sources"].push_back({{"id","external:h1"},{"kind","external"},{"head","h1"},{"name","Head 2"},{"available",true}});
  unsigned focused=99;view.focus_head=[&](unsigned h){focused=h;};view.update(external,"",670,340);
  fake::send(fake::head_icon(parent,0)->parent,7);view.update(external,"",670,340);assert(focused==0);
  auto*old_edit=find("Edit");assert(old_edit);
  fake::send(fake::head_icon(parent,1)->parent,7);assert(focused==1);view.update(external,"",670,340);
  assert(!old_edit->live&&find("Edit")&&find("Edit")!=old_edit);
  fake::send(find("Cancel"),7);view.update(external,"",670,340);assert(!find("Edit"));
  fake::del(parent);
 }
}
