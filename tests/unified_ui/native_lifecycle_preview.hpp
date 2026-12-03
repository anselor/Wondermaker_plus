// Part of native_lifecycle.cpp (included there, one translation unit).
// Print preview, file pages, keyboard, wizards and the stock preview handoff.

static StockPreviewWidgets make_preview(){
 StockPreviewWidgets w;w.page=fake::make(fake::screen);w.content=fake::make(w.page);w.title=fake::make(w.content);
 for(unsigned i=0;i<3;++i){w.options[i]=fake::make(w.content);fake::bind(w.options[i],reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(i));}
 for(auto&source:w.sources)source=fake::make(w.content);
 for(auto&destination:w.destinations)destination=fake::make(w.content);
 auto*start=fake::make(w.content);auto*cancel=fake::make(w.content);
 fake::bind(start,reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(4));
 fake::bind(cancel,reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(3));
 return w;
}

static void preview_page_tests(char**argv,Json&data,Json&preview_fixture){
 {
  StockTextKeyboardHost host;
  auto&state=test_text_keyboard_state();
  state.modal=fake::make(fake::screen);state.background=fake::make(state.modal);state.text=fake::make(state.modal);
  state.edit_type=9;state.count=1;state.keys[0]=fake::make(state.background);
  state.layout=reinterpret_cast<void*>(123);state.widths=reinterpret_cast<void*>(456);
  const auto original=state;
  auto restored=[&](){assert(state.modal==original.modal&&state.background==original.background&&state.text==original.text);
   assert(state.edit_type==original.edit_type&&state.count==original.count&&state.keys==original.keys);
   assert(state.layout==original.layout&&state.widths==original.widths&&state.wifi==0);};
  std::string saved;
  assert(host.open(fake::screen,"ACE",[&](const std::string&name){saved=name;return true;}));restored();
  auto*modal=fake::screen->children.back();auto*text=modal->children[0];auto*keys=modal->children[1];
  auto press=[&](const std::string&value){for(auto*n:keys->children)if(n->options==value){fake::send(n,7);return;}assert(false);};
  press("space");press("a");assert(text->text=="ACE a");
  press("大写");restored();assert(text->text=="ACE a");
  press("A");press("123");restored();press("next");restored();
  press("enter");assert(saved=="ACE aA"&&!host.active()&&!modal->live);restored();
  const auto children=fake::screen->children.size();
  state.wifi=1;assert(!host.open(fake::screen,"ACE",{}));assert(fake::screen->children.size()==children);state.wifi=0;
  fake::text_constructor_fails=true;assert(!host.open(fake::screen,"ACE",{}));fake::text_constructor_fails=false;
  restored();assert(fake::screen->children.size()==children);
  fake::del(original.modal);state=StockTextKeyboardState();
 }
 {
  StockTextKeyboard keyboard;auto*modal=fake::make(fake::screen);auto*text=fake::make(modal);
  std::vector<StockTextKeyboard::Widget>keys;
  auto make_keys=[&](){keys.clear();for(const auto*value:{"A","2","space","del","enter","back","大写","é"}){
   auto*key=fake::make(modal);fake::bind(key,reinterpret_cast<void(*)(void*)>(text_key_event),7,nullptr);
   fake::bind(key,reinterpret_cast<void(*)(void*)>(text_key_event),31,nullptr);keys.push_back({key,value});
  }};
  make_keys();unsigned commits=0,layouts=0;std::string submitted;bool accept=false;
  auto commit=[&](const std::string&name){++commits;submitted=name;return accept;};
  auto layout=[&](const std::string&name){assert(name=="大写");++layouts;auto old=keys;for(const auto&key:old)fake::del(static_cast<fake::Node*>(key.object));make_keys();return keyboard.replace_keys(keys);};
  assert(keyboard.attach(modal,text,keys,"ACE",commit,layout));
  auto keypress=[&](const std::string&value){for(const auto&key:keys)if(key.value==value){fake::send(static_cast<fake::Node*>(key.object),7);return;}assert(false);};
  for(const auto&key:keys)for(const auto&binding:static_cast<fake::Node*>(key.object)->callbacks)assert(binding.fn!=reinterpret_cast<void(*)(void*)>(text_key_event));
  keypress("space");keypress("2");keypress("é");keypress("del");assert(text->text=="ACE 2");
  modal->flags|=1;keypress("A");assert(text->text=="ACE 2");modal->flags&=~1U;
  keypress("大写");assert(layouts==1&&text->text=="ACE 2");
  keypress("enter");assert(commits==1&&submitted=="ACE 2"&&keyboard.active());
  for(int i=0;i<5;++i)keypress("del");
  accept=true;keypress("enter");
  assert(commits==2&&submitted.empty()&&!keyboard.active()&&!modal->live);
  modal=fake::make(fake::screen);text=fake::make(modal);make_keys();
  assert(keyboard.attach(modal,text,keys,"Original",commit,layout));keypress("A");keypress("back");assert(commits==2&&!keyboard.active());
  modal=fake::make(fake::screen);text=fake::make(modal);make_keys();
  assert(keyboard.attach(modal,text,keys,"Original",commit,layout));fake::del(modal);assert(!keyboard.active());
  modal=fake::make(fake::screen);text=fake::make(modal);make_keys();fake::fail_binding=true;
  assert(!keyboard.attach(modal,text,keys,"Original",commit,layout));fake::fail_binding=false;assert(!modal->live&&!keyboard.active());
  modal=fake::make(fake::screen);text=fake::make(modal);make_keys();
  assert(!keyboard.attach(modal,text,keys,std::string(65,'x'),commit,layout));assert(!modal->live);
  modal=fake::make(fake::screen);text=fake::make(modal);make_keys();
  auto partial=keys;partial.erase(partial.begin()); // omitted key still has a vendor handler
  assert(!keyboard.attach(modal,text,partial,"Original",commit,layout));assert(!modal->live&&!keyboard.active());
  modal=fake::make(fake::screen);text=fake::make(modal);make_keys();
  assert(keyboard.attach(modal,text,keys,"Original",commit,[](const std::string&)->bool{throw std::runtime_error("Rebuild failed");}));
  keypress("大写");assert(!keyboard.active()&&!modal->live);
  modal=fake::make(fake::screen);text=fake::make(modal);make_keys();
  assert(keyboard.attach(modal,text,keys,"Original",commit,layout));
  assert(!keyboard.replace_keys({})&&!keyboard.active()&&!modal->live);
 }
 // Stock Home keeps the shared top layer hidden.
 fake::top->flags|=1;
 {
  StockNozzleScrub wizard;
  auto*page=fake::make(fake::screen);
  wizard.created(page);
  fake::Node*art=nullptr;
  for(const auto&node:fake::nodes)
   if(node->live&&node->w==nozzle_scrub_art_width&&node->h==nozzle_scrub_art_height)
    for(auto*p=node->parent;p;p=p->parent)if(p==page)art=node.get();
  assert(art&&(art->flags&1));
  ScrubView state{};state.heads=4;state.brush=true;state.state=ScrubState::Scrub;
  state.heading="Scrub the nozzle on head 1";
  state.body="Brush the nozzle tip until it is clean, then press Confirm.";
  state.note="The nozzle is hot.";
  wizard.update(state);assert(!(art->flags&1));
  state.state=ScrubState::Heating;wizard.update(state);assert(art->flags&1);
  state.state=ScrubState::Scrub;state.brush=false;wizard.update(state);assert(art->flags&1);
  fake::del(page);assert(!art->live);
 }
 {
  assert(printed_blob_popup(88)&&printed_blob_popup(89)&&!printed_blob_popup(87)&&!printed_blob_popup(90));
  auto*popup=fake::make(fake::top);
  fake::size(popup,772,383);
  auto*body=fake::make(popup);
  fake::size(body,700,138);fake::pos(body,36,124);
  auto*label=static_cast<fake::Node*>(fake::make_label(body));
  fake::size(label,700,80);fake::pos(label,36,124);
  label->text="Remove the purged debris from the nozzle tip.";
  auto*ok=fake::make(popup);fake::size(ok,135,45);fake::pos(ok,320,266);
  unsigned confirmations=0;
  fake::bind(ok,[](void*event){++*static_cast<unsigned*>(fake::userdata(event));},7,&confirmations);
  // A translated label may need the full stock row. Keep its width and
  // original OK action when the illustration would overflow the row.
  fake::size(label,700,150);
  assert(!illustrate_printed_blob(popup,ok));
  assert(body->w==700&&label->w==700&&popup->children.size()==2&&confirmations==0);
  fake::size(label,700,80);
  assert(illustrate_printed_blob(popup,ok));
  auto*art=popup->children.back();
  assert(body->w==428&&art->w==256&&art->h==128&&art->x==480);
  assert(art->y+art->h<=ok->y&&ok->y==266&&label->text=="Remove the purged debris from the nozzle tip.");
  assert(!illustrate_printed_blob(popup,ok)); // A relaid-out row cannot be added twice.
  fake::send(ok,7);assert(confirmations==1);
  fake::del(popup);assert(!art->live);
 }
 {
  StockBedLevel leveling;auto*layer=fake::make(fake::screen);
  std::vector<std::string> actions;
  leveling.dispatch=[&](const std::string&action){actions.push_back(action);};
  assert(leveling.create(layer));
  auto find=[&](const std::string&value)->fake::Node*{
   for(auto&node:fake::nodes)if(node->live&&node->text==value)
    for(auto*p=node->parent;p;p=p->parent)if(p==layer)return node.get();
   return nullptr;
  };
  leveling.update({{"fresh",true}});
  fake::send(find("MEASURE")->parent,7);
  leveling.update({{"state","measuring"},{"point",2},{"fresh",true}});
  assert(find("Measuring screw 2 of 4")&&(find("CLOSE")->parent->flags&1));
  fake::send(find("STOP")->parent,7);
  assert((actions==std::vector<std::string>{"MEASURE","STOP"}));
  const Json rows=Json::array({{{"corner",1},{"direction","CCW"},{"turns","00:12"}},
                              {{"corner",0},{"reference",true}},
                              {{"corner",3},{"turns","00:00"}},
                              {{"corner",2},{"direction","CW"},{"turns","00:08"}}});
  leveling.update({{"state","complete"},{"fresh",true},{"rows",rows}});
  assert(find("Front right\nReference")&&find("Rear left\nClockwise 00:08"));
  leveling.update({{"state","stopped"},{"fresh",true},{"rows",rows}});
  assert(!find("Rear left\nClockwise 00:08"));
  leveling.dismiss();fake::del(layer);
 }
 fake::top->flags&=~1U;fake::screen=fake::make(nullptr);
 // Construction-time guard distinguishes each local/USB content lifetime.
 StockPreviewEventGate preview_gate;auto*gate_page=fake::make(fake::screen);
 auto*local_content=fake::make(gate_page);auto*local_start=fake::make(local_content);
 assert(!preview_gate.consume(local_start,7));
 preview_gate.begin(gate_page,true);assert(preview_gate.consume(local_start,7));
 assert(preview_gate.finish(local_content));assert(preview_gate.consume(local_start,7));
 assert(preview_gate.metadata_ticket(local_content)==0);
 assert(preview_gate.scheduled_origin().ticket==0);
 assert(!preview_gate.consume(local_start,33));
 auto*usb_content=fake::make(gate_page);auto*usb_start=fake::make(usb_content);
 preview_gate.begin(gate_page,false);assert(preview_gate.finish(usb_content));
 const auto usb_ticket=preview_gate.metadata_ticket(usb_content);assert(usb_ticket);
 assert(preview_gate.scheduled_origin().content==usb_content&&preview_gate.scheduled_origin().ticket==usb_ticket);
 assert(preview_gate.metadata_allowed(usb_content,usb_content,usb_ticket));
 assert(!preview_gate.metadata_allowed(usb_content,local_content,usb_ticket));
 assert(!preview_gate.metadata_allowed(local_content,usb_content,0));
 assert(!preview_gate.consume(usb_start,7)&&preview_gate.consume(local_start,7));
 auto*usb_modal=fake::make(gate_page);auto*usb_choice=fake::make(usb_modal);
 assert(preview_gate.consume(usb_choice,7));
 assert(!preview_gate.usb_modal(local_start,usb_modal));
 assert(preview_gate.usb_modal(usb_start,usb_modal)&&!preview_gate.consume(usb_choice,7));
 fake::del(usb_modal);assert(preview_gate.consume(usb_choice,7));
 // Failed capture is still protected, even after a successful USB preview.
 auto*failed_content=fake::make(gate_page);auto*failed_start=fake::make(failed_content);
 preview_gate.begin(gate_page,true);assert(!preview_gate.finish(nullptr));
 assert(!preview_gate.metadata_allowed(usb_content,usb_content,usb_ticket));
 assert(preview_gate.scheduled_origin().ticket==0);
 assert(preview_gate.consume(failed_start,7)&&!preview_gate.consume(usb_start,7));
 fake::del(local_content);assert(preview_gate.consume(local_start,7));
 auto*failed_usb=fake::make(gate_page);preview_gate.begin(gate_page,false);
 fake::fail_binding=true;assert(!preview_gate.finish(failed_usb));fake::fail_binding=false;
 assert(preview_gate.consume(failed_usb,7));fake::del(gate_page);
 // Stock preview identity comes from captured objects and callback/action pairs,
 // never translated button text or geometry. Inventory is read-only.
 StockPreviewWidgets preview_widgets;preview_widgets.page=fake::make(fake::screen);
 preview_widgets.content=fake::make(preview_widgets.page);preview_widgets.title=fake::make(preview_widgets.content);
 for(unsigned i=0;i<3;++i){preview_widgets.options[i]=fake::make(preview_widgets.content);fake::bind(preview_widgets.options[i],reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(i));}
 for(auto&source:preview_widgets.sources)source=fake::make(preview_widgets.content);
 for(auto&destination:preview_widgets.destinations)destination=fake::make(preview_widgets.content);
 auto*stock_footer=fake::make(preview_widgets.content);auto*stock_start=fake::make(stock_footer);auto*stock_cancel=fake::make(stock_footer);
 fake::bind(stock_start,reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(4));
 fake::bind(stock_cancel,reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(3));
 auto*thumbnail_panel=fake::make(preview_widgets.content);thumbnail_panel->w=thumbnail_panel->h=149;
 auto*thumbnail=fake::make(thumbnail_panel);thumbnail->is_image=true;
 assert(StockPreviewInventory::find_thumbnail(preview_widgets.content)==thumbnail);
 thumbnail->is_image=false;assert(!StockPreviewInventory::find_thumbnail(preview_widgets.content));thumbnail->is_image=true;
 auto*ambiguous_panel=fake::make(preview_widgets.content);ambiguous_panel->w=ambiguous_panel->h=149;
 auto*ambiguous_image=fake::make(ambiguous_panel);ambiguous_image->is_image=true;
 assert(!StockPreviewInventory::find_thumbnail(preview_widgets.content));fake::del(ambiguous_panel);
 auto*extra_child=fake::make(thumbnail_panel);assert(!StockPreviewInventory::find_thumbnail(preview_widgets.content));fake::del(extra_child);
 const auto inventory_allocations=fake::nodes.size();
 assert(StockPreviewInventory::resolve(preview_widgets));
 assert(preview_widgets.start==stock_start&&preview_widgets.cancel==stock_cancel&&preview_widgets.thumbnail==thumbnail);
 assert(fake::nodes.size()==inventory_allocations&&stock_start->callbacks.size()==1);
 auto broken_preview=preview_widgets;broken_preview.sources[1]=broken_preview.sources[0];
 assert(!StockPreviewInventory::resolve(broken_preview)&&!broken_preview.start);
 auto*outsider=fake::make(fake::screen);broken_preview=preview_widgets;broken_preview.title=outsider;
 assert(!StockPreviewInventory::resolve(broken_preview));fake::del(outsider);
 auto*duplicate_start=fake::make(stock_footer);fake::bind(duplicate_start,reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(4));
 assert(!StockPreviewInventory::resolve(preview_widgets)&&!preview_widgets.start);fake::del(duplicate_start);
 assert(StockPreviewInventory::resolve(preview_widgets));
 fake::bind(preview_widgets.content,reinterpret_cast<void(*)(void*)>(preview_refresh_event),30,nullptr);
 fake::bind(stock_start,reinterpret_cast<void(*)(void*)>(preview_event),31,reinterpret_cast<void*>(4));
 auto*start_caption=fake::make(stock_start);start_caption->text="PRINT";
 auto*cancel_caption=fake::make(stock_cancel);cancel_caption->text="CANCEL";
 auto*preview_title=static_cast<fake::Node*>(preview_widgets.title);
 preview_title->text=std::string(240,'W')+".gcode";preview_title->x=33;preview_title->y=12;
 preview_title->w=3649;preview_title->h=20;
 static_cast<fake::Node*>(preview_widgets.content)->w=695;
 stock_start->x=580;stock_start->y=0;stock_start->w=90;stock_start->h=40;
 stock_cancel->x=470;stock_cancel->y=0;stock_cancel->w=100;stock_cancel->h=40;
 StockPreviewControls preview_controls;std::vector<unsigned>preview_actions;
 assert(preview_controls.attach(preview_widgets,[&](unsigned action){preview_actions.push_back(action);}));
 assert(preview_controls.active()&&(stock_start->state&128));
 assert(preview_title->label_long_mode==1&&preview_title->w==425&&preview_title->h==20);
 assert(preview_title->text==std::string(240,'W')+".gcode");
 const auto header_layouts=static_cast<fake::Node*>(preview_widgets.content)->layout_updates;
 for(unsigned i=0;i<10;++i)preview_controls.readiness(false,false);
 assert(static_cast<fake::Node*>(preview_widgets.content)->layout_updates==header_layouts);

 assert(start_caption->text_color==0xff888888U&&cancel_caption->text_color==0xffeeeeeeU);
 for(const auto&cb:stock_start->callbacks)assert(cb.fn!=reinterpret_cast<void(*)(void*)>(preview_event));
 fake::send(stock_start,7);assert(preview_actions.empty());
 preview_controls.readiness(true,false);fake::send(static_cast<fake::Node*>(preview_widgets.options[0]),7);assert(preview_actions==std::vector<unsigned>{0});
 fake::send(stock_start,7);assert(preview_actions.size()==1);
 preview_controls.readiness(true,true);assert(start_caption->text_color==0xffeeeeeeU);static_cast<fake::Node*>(preview_widgets.page)->flags|=1;
 fake::send(stock_start,7);assert(preview_actions.size()==1);
 static_cast<fake::Node*>(preview_widgets.page)->flags&=~1U;
 fake::send(stock_start,7);fake::send(stock_start,7);assert(preview_actions==std::vector<unsigned>({0,4}));
 assert(start_caption->text_color==0xff888888U);
 preview_controls.readiness(true,true);fake::send(stock_start,7);assert(preview_actions.size()==2); // refresh cannot rearm admission
 fake::send(stock_cancel,7);assert(preview_actions.back()==3); // escape stays usable while waiting
 preview_controls.retire();fake::send(stock_cancel,7);assert(preview_actions.size()==3);
 fake::del(preview_widgets.page);assert(!preview_controls.active());
 assert(!StockPreviewInventory::resolve(preview_widgets));
 // Failure after inventory must close only the newly owned preview content.
 auto invalid_inventory=make_preview();invalid_inventory.sources[1]=invalid_inventory.sources[0];
 assert(!preview_controls.attach(invalid_inventory,{}));assert(!fake::live(invalid_inventory.content)&&fake::live(invalid_inventory.page));fake::del(invalid_inventory.page);
 auto no_refresh=make_preview();
 assert(!preview_controls.attach(no_refresh,{}));assert(!fake::live(no_refresh.content)&&fake::live(no_refresh.page));fake::del(no_refresh.page);
 auto binding_failure=make_preview();fake::bind(binding_failure.content,reinterpret_cast<void(*)(void*)>(preview_refresh_event),30,nullptr);
 fake::fail_binding=true;assert(!preview_controls.attach(binding_failure,{}));fake::fail_binding=false;
 assert(!fake::live(binding_failure.content)&&fake::live(binding_failure.page)&&!preview_controls.active());fake::del(binding_failure.page);
 // Optional stock controls may be absent or retain globals from an old page.
 for(unsigned missing:{1U,2U,3U}){
  auto optional=make_preview();
  fake::bind(optional.content,reinterpret_cast<void(*)(void*)>(preview_refresh_event),30,nullptr);
  auto*stale=fake::make(fake::screen);
  for(unsigned i=1;i<3;++i)if(missing&(1U<<(i-1))){fake::del(optional.options[i]);optional.options[i]=stale;optional.option_icons[i]=stale;}
  assert(StockPreviewInventory::resolve(optional));
  for(unsigned i=1;i<3;++i)if(missing&(1U<<(i-1)))assert(!optional.options[i]&&!optional.option_icons[i]);
  unsigned sent=0;StockPreviewControls controls;
  assert(controls.attach(optional,[&](unsigned){++sent;}));
  fake::send(static_cast<fake::Node*>(optional.start),7);assert(sent==0);
  controls.readiness(true,true);fake::send(static_cast<fake::Node*>(optional.start),7);assert(sent==1);
  fake::del(optional.page);fake::del(stale);
 }
 // Replacing a page retires its callbacks even before the old stock page dies.
 auto old_preview=make_preview();auto new_preview=make_preview();
 fake::bind(old_preview.content,reinterpret_cast<void(*)(void*)>(preview_refresh_event),30,nullptr);
 fake::bind(new_preview.content,reinterpret_cast<void(*)(void*)>(preview_refresh_event),30,nullptr);
 assert(StockPreviewInventory::resolve(old_preview)&&StockPreviewInventory::resolve(new_preview));
 unsigned preview_dispatches=0;
 assert(preview_controls.attach(old_preview,[&](unsigned){++preview_dispatches;}));preview_controls.readiness(true,true);
 assert(preview_controls.attach(new_preview,[&](unsigned){++preview_dispatches;}));preview_controls.readiness(true,true);
 fake::send(static_cast<fake::Node*>(old_preview.start),7);assert(preview_dispatches==0);
 fake::del(old_preview.page);assert(preview_controls.active());
 fake::send(static_cast<fake::Node*>(new_preview.start),7);assert(preview_dispatches==1);
 fake::del(new_preview.page);assert(!preview_controls.active());
 // USB copy uses the stock footer; it cannot dispatch print/options/mapping.
 {
  auto usb_widgets=make_preview();
  fake::bind(usb_widgets.content,reinterpret_cast<void(*)(void*)>(preview_refresh_event),30,nullptr);
  assert(StockPreviewInventory::resolve(usb_widgets));
  auto*start=static_cast<fake::Node*>(usb_widgets.start);auto*cancel=static_cast<fake::Node*>(usb_widgets.cancel);
  fake::make(start)->text="Start";fake::make(cancel)->text="Cancel";
  StockUsbPreview usb;unsigned copies=0,reviews=0;std::string reviewed;
  usb.copy=[&]{++copies;};usb.review=[&](const std::string&path){++reviews;reviewed=path;};
  assert(usb.attach(usb_widgets));usb.update(Json::object(),true);
  assert(start->children[0]->text=="COPY");
  for(auto*option:usb_widgets.options){assert(static_cast<fake::Node*>(option)->state&128);fake::send(static_cast<fake::Node*>(option),7);}
  assert(copies==0&&reviews==0);
  fake::send(start,7);fake::send(start,7);assert(copies==1&&start->children[0]->text=="COPYING");
  const Json receipt={{"state","copied"},{"destination","WM_USB_aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa/part.gcode"}};
  usb.update(receipt,false);fake::send(start,7);assert(reviews==0);
  usb.update(receipt,true);assert(start->children[0]->text=="OPEN FILE");
  const auto usb_header_layouts=static_cast<fake::Node*>(usb_widgets.content)->layout_updates;
  const auto usb_button_layouts=start->layout_updates;
  const auto*option=static_cast<fake::Node*>(usb_widgets.options[0]);
  const auto disables=option->disable_writes;
  for(int i=0;i<20;++i)usb.update(receipt,true);
  assert(option->disable_writes==disables);
  assert(static_cast<fake::Node*>(usb_widgets.content)->layout_updates==usb_header_layouts);
  assert(start->layout_updates==usb_button_layouts);

  for(const auto&node:fake::nodes)if(node->live&&node->parent==fake::parent(usb_widgets.sources[0]))
   assert(node->text.find("1. Check USB file")==std::string::npos&&node->text.find("2. Copy to printer")==std::string::npos);
  fake::send(start,7);fake::send(start,7);assert(reviews==1&&reviewed==receipt["destination"]&&copies==1);
  const std::string long_destination="WM_USB_aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa/"+std::string(240,'x')+".gcode";
  usb.update({{"state","unknown"},{"destination",long_destination},{"message","Copy result unconfirmed."}},false);
  bool locator=false;for(const auto&node:fake::nodes)if(node->live&&node->text.find(long_destination)!=std::string::npos){
   locator=true;assert(node->parent==fake::parent(usb_widgets.sources[0])&&node->parent->dir==12&&(node->parent->flags&16));
  }
  assert(locator);fake::send(start,7);assert(copies==1&&reviews==1);
  fake::send(cancel,7);assert(!usb.active()&&fake::live(usb_widgets.page));fake::del(usb_widgets.page);
 }
 // Mapping extension uses the existing panel and first four colour pairs.
 auto*rows_page=fake::make(fake::screen);auto*rows_content=fake::make(rows_page);auto*rows_panel=fake::make(rows_content);
 StockPreviewWidgets row_widgets;row_widgets.page=rows_page;row_widgets.content=rows_content;
 for(auto&source:row_widgets.sources)source=fake::make(rows_panel);
 for(auto&destination:row_widgets.destinations)destination=fake::make(rows_panel);
 auto*stock_filename=fake::make(rows_content);stock_filename->text="part.gcode";
 StockPreviewRows mapping_rows;assert(mapping_rows.mount(row_widgets,"stock-white.bin"));
 Json mapping_state={{"fresh",true},{"editable",true},{"rows",Json::array()}};
 for(unsigned i=0;i<6;++i)mapping_state["rows"].push_back({{"id",std::to_string(i)},{"sliced",{{"color","#123456"},{"material","PLA"},{"brand","Generic"}}},{"route",nullptr},{"source",nullptr}});
 mapping_state["rows"][0]["sliced"]["filament_used_g"]=49.31;
 std::string selected_row;mapping_rows.select=[&](const std::string&id){selected_row=id;};
 mapping_rows.update(mapping_state,389);assert(rows_panel->dir==12&&stock_filename->text=="part.gcode");
 bool usage_visible=false;for(const auto&n:fake::nodes)if(n->live&&n->parent==rows_panel&&n->text=="T0: PLA\nGeneric\n49.31 g"){usage_visible=true;assert(n->h>=66);}assert(usage_visible);
 assert(fake::live(row_widgets.sources[0])&&fake::parent(row_widgets.sources[0])==rows_panel);
 assert(static_cast<fake::Node*>(row_widgets.sources[0])->tint[0]==0xff123456);
 rows_panel->scroll=84;auto row_allocations=fake::nodes.size();mapping_rows.update(mapping_state,389);
 assert(fake::nodes.size()==row_allocations&&rows_panel->scroll==84);
 fake::Node*last_destination=nullptr;unsigned destination_count=0;
 for(const auto&n:fake::nodes)if(n->live&&n->text=="Choose source"&&n->parent->parent==rows_panel){last_destination=n->parent;++destination_count;}
 assert(destination_count==6&&last_destination);
 mapping_state["revision"]="status-refresh";mapping_rows.update(mapping_state,389);
 assert(fake::nodes.size()==row_allocations&&last_destination->live);
 fake::send(last_destination,7);assert(selected_row=="5");
 mapping_state["fresh"]=false;mapping_rows.update(mapping_state,389);selected_row.clear();
 assert(fake::nodes.size()==row_allocations&&last_destination->live&&(last_destination->state&128));
 for(const auto&n:fake::nodes)if(n->live&&n->text=="Choose source"&&n->parent->parent==rows_panel)fake::send(n->parent,7);
 assert(selected_row.empty()&&rows_panel->scroll==84);
 mapping_state["fresh"]=true;mapping_rows.update(mapping_state,389);
 assert(fake::nodes.size()==row_allocations&&last_destination->live&&!(last_destination->state&128));
 fake::send(last_destination,7);assert(selected_row=="5");selected_row.clear();
 mapping_state["editable"]=false;mapping_rows.update(mapping_state,389);
 assert(fake::nodes.size()==row_allocations&&last_destination->live&&(last_destination->state&128));
 fake::send(last_destination,7);assert(selected_row.empty());
 mapping_state["fresh"]=true;mapping_state["editable"]=true;
 mapping_state["rows"][0]["route"]={{"label","Head 3 · External"}};mapping_state["rows"][0]["eligible"]=true;
 mapping_rows.update(mapping_state,389);bool route_caption_visible=false;
 for(const auto&n:fake::nodes)if(n->live&&n->parent&&n->parent->parent==rows_panel&&n->text=="Head 3\nExternal"){
  route_caption_visible=true;assert(n->h>=44&&n->parent->h>=54);assert(n->y>=0&&n->y+n->h<=n->parent->h);
 }
 assert(route_caption_visible);
 assert(fake::nodes.size()==row_allocations&&last_destination->live);
 mapping_state["rows"][5]["sliced"]["color"]="#abcdef";
 mapping_state["rows"][5]["sliced"]["filament_used_g"]=12.5;
 mapping_rows.update(mapping_state,410);
 assert(fake::nodes.size()==row_allocations&&last_destination->live&&rows_panel->scroll==84);
 std::reverse(mapping_state["rows"].begin(),mapping_state["rows"].end());mapping_rows.update(mapping_state,410);
 assert(fake::nodes.size()==row_allocations&&last_destination->live&&last_destination->y==8);
 selected_row.clear();fake::send(last_destination,7);assert(selected_row=="5");selected_row.clear();
 // Reordering does not rebind a retained button to the item at its old position.
 std::reverse(mapping_state["rows"].begin(),mapping_state["rows"].end());
 mapping_state["rows"].erase(mapping_state["rows"].begin());mapping_rows.update(mapping_state,410);
 assert(fake::nodes.size()==row_allocations&&last_destination->live);
 mapping_state["rows"].insert(mapping_state["rows"].begin(),Json{{"id","new-row"},{"sliced",{{"material","PLA"},{"color","#123456"}}},{"route",{{"label","Head 3 · External"}}},{"source",nullptr},{"eligible",true}});
 mapping_rows.update(mapping_state,389);assert(fake::nodes.size()==row_allocations+3&&last_destination->live);
 mapping_state["rows"][0]["eligible"]=false;mapping_rows.update(mapping_state,389);bool unavailable_caption_visible=false;
 for(const auto&n:fake::nodes)if(n->live&&n->parent&&n->parent->parent==rows_panel&&n->text=="Head 3\nExternal\nUnavailable"){
  unavailable_caption_visible=true;assert(n->h>=66&&n->parent->h>=74);assert(n->y+n->h<=n->parent->h);
 }
 assert(unavailable_caption_visible);
 mapping_state["fresh"]=true;mapping_state["editable"]=false;
 mapping_state["rows"][0]["route"]={{"label","T0 - ACE 1 - Slot 1"}};mapping_state["rows"][0]["eligible"]=false;
 mapping_rows.update(mapping_state,389);bool invalid_mapping_visible=false;
 for(const auto&n:fake::nodes)if(n->live&&n->parent&&n->parent->parent==rows_panel&&n->text.find("Unavailable")!=std::string::npos){invalid_mapping_visible=true;fake::send(n->parent,7);}
 assert(invalid_mapping_visible&&selected_row.empty());
 mapping_state["rows"][0]["source"]={{"identity",{{"color","#123456"},{"appearance","translucent"}}}};
 mapping_rows.update(mapping_state,389);fake::Node*preview_mask=nullptr;
 for(const auto&n:fake::nodes)if(n->live&&n->clip_corner&&n->w==40&&n->h==40){for(auto*p=n->parent;p;p=p->parent)if(p==rows_panel)preview_mask=n.get();}
 assert(preview_mask&&preview_mask->radius==32767&&preview_mask->x==5&&preview_mask->y==5);
 int covered=0;for(auto*tile:preview_mask->children)covered+=tile->w*tile->h;assert(covered==1600);
 const auto clipped_allocations=fake::nodes.size();for(int i=0;i<100;++i)mapping_rows.update(mapping_state,389);
 assert(fake::nodes.size()==clipped_allocations);
 mapping_state["rows"][0]["source"]["identity"]["appearance"]="standard";mapping_rows.update(mapping_state,389);
 assert(preview_mask->flags&1);
 mapping_state["rows"].erase(mapping_state["rows"].begin());mapping_rows.update(mapping_state,389);assert(!preview_mask->live);
 // Exercise metadata -> native row rendering, retaining sparse sliced IDs.
 // Missing weight must show length rather than an invented gram estimate.
 for(unsigned scenario=0;scenario<3;++scenario){
  Json metadata={{"filament_type","PLA;PETG;PLA;ABS"},
   {"preset_colours",Json::array({"#FF0000","#00FF00","#0000FF","#FFFF00"})},
   {"filament_used_mm",Json::array({0,125,0,250})}};
  if(scenario==0)metadata["filament_used_g"]=Json::array({0,0.38,0,0.75});
  if(scenario==2)metadata.erase("filament_used_mm");
  const auto parsed=preview_file("usage.gcode",metadata,"");
  Json rendered={{"fresh",true},{"editable",true},{"rows",Json::array()}};
  for(const auto&row:parsed["sliced"])rendered["rows"].push_back({{"id",row["id"]},{"sliced",row},{"route",nullptr},{"source",nullptr}});
  mapping_rows.update(rendered,389);
  std::vector<std::string>captions;std::vector<fake::Node*>buttons;
  for(const auto&node:fake::nodes)if(node->live){
   if(node->parent==rows_panel&&!node->text.empty())captions.push_back(node->text);
   if(node->text=="Choose source"&&node->parent&&node->parent->parent==rows_panel)buttons.push_back(node->parent);
  }
  const std::vector<std::string>expected=scenario==0?std::vector<std::string>{"T1: PETG\n0.38 g","T3: ABS\n0.75 g"}:
   scenario==1?std::vector<std::string>{"T1: PETG\n125.00 mm","T3: ABS\n250.00 mm"}:
   std::vector<std::string>{"T0: PLA","T1: PETG","T2: PLA","T3: ABS"};
  std::vector<fake::Node*>row_labels;
  for(const auto&node:fake::nodes)if(node->live&&node->parent==rows_panel&&!node->text.empty())row_labels.push_back(node.get());
  std::sort(row_labels.begin(),row_labels.end(),[](fake::Node*a,fake::Node*b){return a->y<b->y;});
  captions.clear();for(auto*node:row_labels)captions.push_back(node->text);
  std::sort(buttons.begin(),buttons.end(),[](fake::Node*a,fake::Node*b){return a->y<b->y;});
  assert(captions==expected&&buttons.size()==expected.size());
  for(std::size_t i=0;i<buttons.size();++i){selected_row.clear();fake::send(buttons[i],7);assert(selected_row==parsed["sliced"][i]["id"]);}
 }
 fake::del(rows_page);mapping_rows.update(mapping_state,389);
 // Loading suppression is scoped, including nested USB construction and unwinding.
 assert(!StockPreviewLoadingScope::suppress());
 // The real LVGL ABI returns 1 for success, 0 for failure. Successfully
 // queued data must survive the wrapper and be freed by the callback only.
 struct AsyncProbe{bool*destroyed;~AsyncProbe(){*destroyed=true;}};
 bool async_destroyed=false;
 auto consume_async=[](void*p){delete static_cast<AsyncProbe*>(p);};
 assert(queue_stock_async(fake::async_success,consume_async,std::unique_ptr<AsyncProbe>(new AsyncProbe{&async_destroyed})));
 assert(!async_destroyed&&fake::async_data&&fake::async_callback);
 fake::async_callback(fake::async_data);fake::async_data=nullptr;fake::async_callback=nullptr;assert(async_destroyed);
 async_destroyed=false;
 assert(!queue_stock_async(fake::async_failure,consume_async,std::unique_ptr<AsyncProbe>(new AsyncProbe{&async_destroyed})));
 assert(async_destroyed&&!fake::async_data&&!fake::async_callback);
 try {StockPreviewLoadingScope managed(true);assert(StockPreviewLoadingScope::suppress());
  {StockPreviewLoadingScope usb(false);assert(!StockPreviewLoadingScope::suppress());}
  assert(StockPreviewLoadingScope::suppress());throw 1;
 }catch(int){}
 assert(!StockPreviewLoadingScope::suppress());
 // Integrated page adapter: stock controls + reused rows + source chooser
 // submit through the shared controller, without constructing a screen shell.
 struct AdmissionBackend:Backend{unsigned submissions=0;Request request;std::string unavailable(const std::string&)const override{return "";}Receipt submit(const Request&r)override{++submissions;request=r;return {"admission-test","pending","Queued"};}} admission_backend;
 std::ifstream preview_input(argv[1]);preview_input>>preview_fixture;preview_fixture["capabilities"]["start_print"]=true;
 App preview_app(admission_backend);preview_app.print_options(true,false,true);preview_app.update(preview_fixture);preview_app.event("file:demo-file");
 auto*page_parent=fake::make(fake::screen);auto*preserved_sidebar=fake::make(page_parent);
 StockPreviewWidgets combined;combined.page=page_parent;combined.content=fake::make(page_parent);
 static_cast<fake::Node*>(combined.content)->w=670;static_cast<fake::Node*>(combined.content)->h=400;
 combined.title=fake::make(combined.content);static_cast<fake::Node*>(combined.title)->text="Original filename";
 auto*combined_panel=fake::make(combined.content);combined_panel->w=389;
 for(auto&source:combined.sources)source=fake::make(combined_panel);
 for(auto&destination:combined.destinations)destination=fake::make(combined_panel);
 for(unsigned i=0;i<3;++i){combined.options[i]=fake::make(combined.content);fake::bind(combined.options[i],reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(i));}
 for(unsigned i=0;i<3;++i)combined.option_icons[i]=fake::make(combined.options[i]);
 auto*combined_start=fake::make(combined.content);auto*combined_cancel=fake::make(combined.content);
 auto*combined_cancel_label=fake::make(combined_cancel);combined_cancel_label->text="Cancel";
 fake::bind(combined_start,reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(4));fake::bind(combined_cancel,reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(3));
 fake::bind(combined.content,reinterpret_cast<void(*)(void*)>(preview_refresh_event),30,nullptr);
 auto*combined_thumbnail_panel=fake::make(combined.content);combined_thumbnail_panel->w=combined_thumbnail_panel->h=149;
 auto*combined_thumbnail=fake::make(combined_thumbnail_panel);combined_thumbnail->is_image=true;combined_thumbnail->image="/tmp/part-thumbnail.png";
 StockPreviewPage preview_page(preview_app);assert(preview_page.attach(combined,"stock-white.bin"));
 // Actual stock preview renders the prefilled draft without sending a command.
 {
  auto suggested=preview_fixture;
  suggested["sources"][0]["present"]=true;
  suggested["sources"][0]["identity"]["color"]="#000000";
  suggested["sources"][2]["present"]=true;
  suggested["sources"][2]["identity"]["color"]="#69aaff";
  for(auto&route:suggested["routes"]){
   if(route["id"]=="route-0-0")route["label"]="Black filament";
   if(route["id"]=="route-0-2")route["label"]="Light blue filament";
  }
  suggested["files"][0]["sliced"]=Json::array({
   {{"id","0"},{"material","PLA"},{"color","#001030"}},
   {{"id","1"},{"material","PLA"},{"color","#000000"}}
  });
  preview_app.update(suggested);preview_app.event("file:demo-file");preview_page.tick(true);
  auto button=[&](const std::string&caption)->fake::Node*{
   for(const auto&node:fake::nodes)if(node->live&&node->text==caption)
    for(auto*parent=node->parent;parent;parent=parent->parent)
     if(parent==combined.content)return node->parent;
   return nullptr;
  };
  assert(button("Black filament")&&button("Light blue filament"));
  assert(preview_app.preview_state()["rows"][0]["route"]["id"]=="route-0-2");
  assert(preview_app.preview_state()["rows"][1]["route"]["id"]=="route-0-0");
  fake::send(button("Light blue filament"),7);
  assert(preview_app.source_picker_state()["picker_open"]&&admission_backend.submissions==0);
  auto*other=button("Slot 1");assert(other);fake::send(other,7);
  preview_app.update(suggested);preview_page.tick(true);
  assert(preview_app.preview_state()["rows"][0]["route"]["id"]=="route-0-0");
  assert(admission_backend.submissions==0);
  preview_app.update(preview_fixture);preview_app.event("file:demo-file");
 }
 preview_page.tick(true);
 const auto steady_preview_writes=fake::text_writes;
 for(int i=0;i<20;++i)preview_page.tick(true);
 assert(fake::text_writes==steady_preview_writes);
 assert(page_parent->children.size()==2&&preserved_sidebar->live&&static_cast<fake::Node*>(combined.title)->text=="Original filename");
 fake::send(static_cast<fake::Node*>(combined.options[0]),7);
 assert(static_cast<fake::Node*>(combined.option_icons[0])->image.find("no_select.bin")!=std::string::npos);
 auto combined_tap=[&](const std::string&text){fake::Node*target=nullptr;for(const auto&node:fake::nodes)if(node->live&&node->text==text){for(auto*p=node->parent;p;p=p->parent)if(p==combined.content){target=node->parent;break;}if(target)break;}assert(target);fake::send(target,7);};
 // Enlarging the actual thumbnail preserves the original widget and selections.
 const auto before_image=preview_app.preview_state();
 fake::send(combined_thumbnail,7);
 fake::Node*stock_expanded_image=nullptr;
 for(const auto&node:fake::nodes)if(node->live&&node.get()!=combined_thumbnail&&node->image==combined_thumbnail->image)stock_expanded_image=node.get();
 assert(stock_expanded_image&&stock_expanded_image->parent->parent==combined.content);
 assert(stock_expanded_image->zoom_factor==408&&stock_expanded_image->x==16&&stock_expanded_image->y==65);
 assert(combined_thumbnail->parent==combined_thumbnail_panel&&preserved_sidebar->live);
 assert((combined_thumbnail_panel->flags&1)&&(combined_start->flags&1));
 assert(stock_expanded_image->parent->background_opacity==0);
 fake::send(static_cast<fake::Node*>(combined.options[0]),7);combined_tap("Choose source");fake::send(combined_start,7);
 assert(admission_backend.submissions==0&&preview_app.preview_state()["options"]==before_image["options"]&&!preview_app.source_picker_state().value("picker_open",false));
 combined_tap("CLOSE");assert(!stock_expanded_image->live&&combined_thumbnail->live&&preview_page.active());
 assert(!(combined_thumbnail_panel->flags&1)&&!(combined_start->flags&1));
 combined_thumbnail->image="/home/t13dp/TM_T1/access/screen_preview_img.bin";
 fake::send(combined_thumbnail,7);combined_tap("CLOSE");assert(combined_thumbnail->live);
 combined_thumbnail->image="/tmp/part-thumbnail.png";
 fake::decoder_fails=true;fake::send(combined_thumbnail,7);combined_tap("CLOSE");fake::decoder_fails=false;
 // The knife-pairing control is hidden and a stray press does nothing.
 const auto before_knife=preview_app.preview_state()["options"];
 assert(static_cast<fake::Node*>(combined.options[1])->flags&1);
 fake::send(static_cast<fake::Node*>(combined.options[1]),7);
 for(const auto&node:fake::nodes)assert(!node->live||node->text.find("Knife pairing")==std::string::npos);
 assert(preview_app.preview_state()["options"]==before_knife&&admission_backend.submissions==0&&preserved_sidebar->live);
 assert(static_cast<fake::Node*>(combined.option_icons[1])->image.find("no_select.bin")!=std::string::npos);
 assert(preview_page.active()&&admission_backend.submissions==0);
 // Native source picker uses the same uppercase header action and cancels
 // without changing the selected routes or dispatching a print.
 const auto before_picker_cancel=preview_app.preview_state();
 auto* hidden_preview_child=fake::make(static_cast<fake::Node*>(combined.content));
 fake::flag(hidden_preview_child,1);
 combined_tap("Choose source");assert(preview_app.source_picker_state()["picker_open"]==true);
 assert((combined_start->flags&1)&&(combined_cancel->flags&1));
 fake::Node*picker_cancel=nullptr;
 for(const auto&node:fake::nodes)if(node->live&&node->text=="CANCEL"&&node->parent!=combined_cancel){
  for(auto*p=node->parent;p;p=p->parent)if(p==combined.content){picker_cancel=node->parent;break;}
 }
 assert(picker_cancel&&picker_cancel->parent->parent==combined.content&&picker_cancel->parent->background_opacity==0);
 fake::send(picker_cancel,7);assert(preview_app.source_picker_state()["picker_open"]==false);
 assert(preview_app.preview_state()==before_picker_cancel&&admission_backend.submissions==0);
 assert(!(combined_start->flags&1)&&!(combined_cancel->flags&1)&&(hidden_preview_child->flags&1));
 for(unsigned i=0;i<6;++i){combined_tap("Choose source");assert(preview_app.source_picker_state()["picker_open"]==true);combined_tap("Slot 1");assert(preview_app.source_picker_state()["picker_open"]==false);}
 assert(preview_app.preview_state()["can_start"]==true&&!(combined_start->state&128));
 fake::send(combined_start,7);preview_page.tick();fake::send(combined_start,7);
 assert(admission_backend.submissions==1&&admission_backend.request.action=="start_print");
 assert(admission_backend.request.arguments["routes"].size()==6);
 assert(combined_start->state&128);assert(combined_cancel_label->text=="CANCEL");
 // A second stock decoration must not turn standalone Back into a print lock.
 fake::make(combined_cancel);preview_page.tick();assert(combined_cancel->state&128);
 preview_fixture["owner"]="standalone";preview_app.update(preview_fixture);preview_page.tick();
 assert(!(combined_cancel->state&128));const auto retained_start=preview_app.operation().at("id");fake::send(combined_cancel,7);
 assert(preview_app.operation().at("id")==retained_start);
 assert(!preview_page.active()&&preserved_sidebar->live);fake::del(page_parent);
 // A stock-scoped explanation must retire on parent deletion and must not
 // leave an input-blocking object behind if its callback binding fails.
 StockImagePreview detached_image;auto*image_parent=fake::make(fake::screen);auto*image_thumb=fake::make(image_parent);image_thumb->image="/tmp/file.png";
 assert(detached_image.show(image_parent,image_thumb));fake::del(image_parent);assert(!detached_image.active());detached_image.close();
 image_parent=fake::make(fake::screen);image_thumb=fake::make(image_parent);image_thumb->image="/tmp/file.png";
 fake::fail_binding=true;assert(!detached_image.show(image_parent,image_thumb));fake::fail_binding=false;
 assert(image_parent->children.size()==1&&image_thumb->live);fake::del(image_parent);
 StockNotice notice;auto*notice_parent=fake::make(fake::screen);
 auto*retained_widget=fake::make(notice_parent);retained_widget->text="Stock page";
 assert(notice.show(notice_parent,"Unavailable"));assert(notice.active());
 auto*backdrop=notice_parent->children.back();
 assert(backdrop->background_opacity==0&&(backdrop->flags&2)&&!(backdrop->flags&16));
 assert(retained_widget->live&&retained_widget->text=="Stock page");
 assert(backdrop->children.size()==1&&backdrop->children[0]->background_opacity==255);
 fake::del(notice_parent);assert(!notice.active());
 notice_parent=fake::make(fake::screen);fake::fail_binding=true;
 assert(!notice.show(notice_parent,"Unavailable"));fake::fail_binding=false;
 assert(!notice.active()&&notice_parent->children.empty());fake::del(notice_parent);
 // Confirmation is a separate explicit click; dismissal never executes it.
 {
  auto*parent=fake::make(fake::screen);parent->w=670;parent->h=400;
  fake::DeferredSizes deferred_layout;
  StockNotice confirm;int accepted=0,dismissed=0;confirm.confirmed=[&]{++accepted;};confirm.dismissed=[&]{++dismissed;};
  auto tap=[&](const char*text){fake::Node*button=nullptr;for(const auto&n:fake::nodes)if(n->live&&n->text==text)for(auto*p=n->parent;p;p=p->parent)if(p==parent)button=n->parent;assert(button);fake::send(button,7);};
  assert(confirm.show(parent,"Verify selected filament.","PRINT"));
  auto*overlay=parent->children.back();auto*card=overlay->children[0];
  assert(overlay->w==670&&overlay->h==400&&(overlay->flags&2)&&overlay->background_opacity==0);
  assert(card->w==560&&card->h==280&&card->x==55&&card->y==60);
  auto*body=card->children[0];assert(body->flags&16);
  assert(body->children[0]->font_address==MyriadPro_Regular_22&&body->children[0]->text=="Verify selected filament.");
  for(auto*button:card->children)if(button!=body){assert(button->h==56&&button->children[0]->h==40&&button->children[0]->font_address==MyriadPro_Bold_24);}
  tap("CANCEL");assert(accepted==0&&dismissed==1&&!confirm.active());
  assert(confirm.show(parent,"Verify selected filament.","PRINT"));tap("PRINT");assert(accepted==1&&dismissed==1&&!confirm.active());
  assert(confirm.show_centered_confirmation(parent,"Remove ACE B?"));
  card=parent->children.back()->children[0];
  assert(card->children[0]->text_alignment==2);
  auto*cancel=card->children[1];auto*accept=card->children[2];
  assert(cancel->x<accept->x&&cancel->radius==6&&accept->radius==6);
  assert(cancel->w==135&&accept->w==135&&cancel->h==46&&accept->h==46);
  assert(cancel->children[0]->text_alignment==2&&accept->children[0]->text_alignment==2);
  tap("Cancel");assert(accepted==1&&dismissed==2&&!confirm.active());
  fake::del(parent);
 }
 // ConfirmDialog: the primary fires confirmed, the secondary fires dismissed,
 // closing fires neither, and a disabled primary is ignored.
 {
  auto*parent=fake::make(fake::screen);parent->w=800;parent->h=480;
  ConfirmDialog dialog;int accepted=0,dismissed=0;dialog.confirmed=[&]{++accepted;};dialog.dismissed=[&]{++dismissed;};
  auto button=[&](const char*text){fake::Node*found=nullptr;for(const auto&n:fake::nodes)if(n->live&&n->text==text)for(auto*p=n->parent;p;p=p->parent)if(p==parent)found=n->parent;return found;};
  ConfirmDialog::Options options;options.title="Load B1 into Head 4?";options.body="Keep hands clear.";options.primary="Load";
  assert(dialog.show(parent,options));
  auto*card=parent->children.back()->children[0];
  assert(card->x==48&&card->y==90&&card->w==704&&card->h==300&&card->background_color==0xff282828U);
  auto*title=card->children[0];assert(title->text=="Load B1 into Head 4?"&&title->font_address==MyriadPro_Bold_24&&title->text_alignment==2);
  auto*body=card->children[1];assert(body->x==16&&body->y==72&&(body->flags&16));
  assert(body->children[0]->text=="Keep hands clear."&&body->children[0]->w==640&&body->children[0]->font_address==MyriadPro_Regular_22);
  auto*cancel=button("Cancel");auto*load=button("Load");assert(cancel&&load&&cancel->x<load->x);
  assert(cancel->w==135&&cancel->h==46&&load->h==46&&load->y==228&&load->background_color==0xffff5000U);
  assert(load->children[0]->font_address==MyriadPro_Bold_24);
  dialog.set_body("Changed.");assert(body->children[0]->text=="Changed.");
  dialog.set_primary_enabled(false);assert((load->state&128)&&load->children[0]->text_color==lv::theme::muted);
  fake::send(load,7);assert(accepted==0&&dialog.active());
  dialog.set_primary_enabled(true);assert(!(load->state&128));
  fake::send(cancel,7);assert(accepted==0&&dismissed==1&&!dialog.active());
  assert(dialog.show(parent,options));fake::send(button("Load"),7);assert(accepted==1&&dismissed==1&&!dialog.active());
  assert(dialog.show(parent,options));dialog.close();assert(accepted==1&&dismissed==1&&!dialog.active());
  // Compact layout with a destructive primary and custom captions.
  options.centered=false;options.destructive=true;options.primary="REMOVE";options.secondary="KEEP";options.title.clear();
  assert(dialog.show(parent,options));card=parent->children.back()->children[0];
  assert(card->w==560&&card->h==280&&card->background_color==lv::theme::card);
  auto*remove=button("REMOVE");auto*keep=button("KEEP");assert(remove&&keep&&remove->x<keep->x);
  assert(remove->h==56&&keep->h==56&&remove->background_color==0xffb42318U);
  fake::send(keep,7);assert(accepted==1&&dismissed==2);
  assert(dialog.show(parent,options));fake::send(button("REMOVE"),7);assert(accepted==2&&dismissed==2);
  assert(dialog.show(parent,options));fake::del(parent);assert(!dialog.active()&&accepted==2&&dismissed==2);
 }
 {auto*parent=fake::make(fake::screen);auto*child=fake::make(parent);
  assert(stock_object_visible(child));fake::flag(parent,1);assert(!stock_object_visible(child));fake::unflag(parent,1);
  auto*inactive=fake::make(nullptr);auto*hidden_page=fake::make(inactive);assert(!stock_object_visible(hidden_page));
  fake::del(parent);assert(!stock_object_visible(child));fake::del(inactive);
 }
 // Home indicators are direct children of the stock button.
 {
  struct PauseTransport : wmp_openace::HttpPort {
   std::atomic<unsigned> calls{0};
   std::string get(const std::string&)override{return {};}
   std::string post(const std::string&path,const std::string&body)override{
    assert(path=="/printer/openace/abort");
    const auto request=Json::parse(body);
    const unsigned count=++calls;
    assert(request.at("id")==(count==1?"select-2":count==2?"select-3":"select-4")&&request.at("intent")=="pause");
    if(count==3)return R"({"result":{"accepted":false,"reason":"Not accepted"}})";
    return R"({"result":{"aborting":true,"reason":""}})";
   }
  } pause;
  Http wire;Port clock;wmp_openace::UiChannel channel;Runtime runtime(wire,clock,channel);
  unsigned sends=0;
  runtime.set_calibration_sender([&](const std::string&command){assert(command=="RESUME");++sends;return true;});
  Json paused={{"fresh",true},{"owner","openace"},{"session","owner-1"},
               {"job",{{"id","part.gcode"},{"state","paused"}}},
               {"openace_pause_attention",{{"code","unit_disconnected"},{"resume",false}}}};
  RuntimeReceiptTest::adoption_status(runtime,paused,Json::object(),clock.now);
  assert(runtime.main_resume_hold()=="RESUME"&&!runtime.send_resume()&&sends==0);
  paused["openace_pause_attention"]["code"]="stop_unconfirmed";
  RuntimeReceiptTest::adoption_status(runtime,paused,Json::object(),clock.now);
  assert(runtime.main_resume_hold().empty());
  paused["openace_pause_attention"]={{"code","unit_disconnected"},{"resume",true}};
  RuntimeReceiptTest::adoption_status(runtime,paused,Json::object(),clock.now);
  assert(runtime.main_resume_hold().empty()&&runtime.send_resume()&&sends==1);
  assert(runtime.main_resume_hold()=="RESUMING"&&!runtime.send_resume()&&sends==1);
  paused["openace_resuming"]="filament";
  RuntimeReceiptTest::adoption_status(runtime,paused,Json::object(),clock.now);
  assert(runtime.main_resume_hold()=="RESUMING"&&!runtime.send_resume()&&sends==1);
  runtime.enable_background(wire,wire,pause);
  auto publish=[&]{RuntimeReceiptTest::adoption_status(runtime,paused,Json::object(),clock.now);};
  paused["openace_progress"]={{"session","owner-1"},{"operation",{{"id","select-1"},{"kind","select"},{"result",nullptr}}}};
  publish();assert(runtime.main_resume_hold()=="PAUSE");
  // The first press pauses the change running now, even when Home still
  // shows the caption drawn for the change before it.
  paused["openace_progress"]["operation"]["id"]="select-2";publish();
  assert(runtime.pause_filament_change()&&runtime.main_resume_hold()=="PAUSING");
  assert(runtime.pause_filament_change()&&runtime.main_resume_hold()=="PAUSING");
  assert(runtime.home_activity_caption()=="Pausing...");
  test_wait([&]{return pause.calls!=0;},[]{std::this_thread::sleep_for(std::chrono::milliseconds(2));});
  assert(pause.calls==1&&sends==1);
  paused["openace_resuming"]="printer";publish();
  assert(runtime.main_resume_hold()=="RESUMING"&&!runtime.pause_filament_change()&&pause.calls==1);
  paused.erase("openace_resuming");paused["openace_progress"]["operation"]["result"]="stopped";
  paused["openace_pause_attention"]={{"code","operation_failed"},{"resume",true}};
  clock.now+=3100;publish();assert(runtime.main_resume_hold().empty());
  assert(!runtime.pause_filament_change()&&runtime.send_resume()&&sends==2);
  paused["job"]["state"]="printing";
  auto&operation=paused["openace_progress"]["operation"];
  operation["id"]="select-3";operation["result"]=nullptr;
  paused["print_preparation"]={{"active",true},{"phase","initial_tool"}};
  publish();assert(runtime.main_resume_hold().empty()&&!runtime.pause_filament_change());
  paused["print_preparation"]["active"]=false;
  operation["kind"]="unload";publish();assert(!runtime.pause_filament_change());
  operation["kind"]="select";publish();assert(runtime.main_resume_hold().empty());
  assert(runtime.pause_filament_change()&&runtime.pause_filament_change());
  assert(runtime.main_resume_hold()=="PAUSING"&&runtime.home_activity_caption()=="Pausing...");
  test_wait([&]{return pause.calls!=1;},[]{std::this_thread::sleep_for(std::chrono::milliseconds(2));});
  assert(pause.calls==2);
  operation["result"]="stopped";
  publish();assert(runtime.main_resume_hold().empty()&&!runtime.pause_filament_change());
  // A change that finished before Home redrew does not swallow the stock Pause.
  operation["id"]="select-4";operation["result"]=nullptr;publish();runtime.main_resume_hold();
  operation["result"]="complete";publish();assert(!runtime.pause_filament_change());
  assert(runtime.home_activity_caption()!="Pausing...");
  operation["id"]="select-4";operation["result"]=nullptr;
  publish();assert(runtime.main_resume_hold().empty());
  assert(runtime.pause_filament_change());
  test_wait([&]{return runtime.main_resume_hold()!="PAUSING";},[]{std::this_thread::sleep_for(std::chrono::milliseconds(2));});
  assert(pause.calls==3&&runtime.main_resume_hold().empty());
  assert(runtime.home_activity_caption()=="Pause was refused. The filament change is still running.");
  assert(runtime.pause_filament_change()&&runtime.main_resume_hold()=="PAUSING");
  test_wait([&]{return pause.calls!=3;},[]{std::this_thread::sleep_for(std::chrono::milliseconds(2));});
  assert(pause.calls==4);
  operation["stopping"]=true;
  publish();
  assert(runtime.main_resume_hold()=="PAUSE NOW");
  assert(runtime.home_activity_caption()=="Finishing pullback…");
  assert(runtime.pause_filament_change());
  test_wait([&]{return pause.calls!=4;},[]{std::this_thread::sleep_for(std::chrono::milliseconds(2));});
  assert(pause.calls==5);
  operation["result"]="stopped";
  publish();
  assert(runtime.main_resume_hold().empty());
 }
 auto main=fake::make(fake::screen);auto mini_button=fake::make(main);auto stock_icon=fake::make(mini_button);mini_button->w=126;mini_button->h=57;
 HomeMini mini;auto home_data=data;home_data["fresh"]=true;home_data["owner"]="openace";home_data["candidates"]=Json::array({{{"id","new"}}});
 mini.update(home_data,main,stock_icon);
 assert(mini_button->children.size()>1&&(stock_icon->flags&1));
 for(auto*child:mini_button->children)if(child!=stock_icon)assert(!(child->flags&2));
 const auto mini_children=mini_button->children;
 mini.update(home_data,main,stock_icon);assert(mini_button->children==mini_children);
 home_data["fresh"]=false;
 home_data["display_fresh"]=true;
 const auto steady_text_writes=fake::text_writes;
 mini.update(home_data,main,stock_icon);
 assert(mini_button->children==mini_children&&fake::text_writes==steady_text_writes);
 home_data["display_fresh"]=false;mini.update(home_data,main,stock_icon);
 assert(stock_icon->live&&(stock_icon->flags&1));
 assert(mini_button->children.back()->text=="Status\nunavailable");
 home_data["fresh"]=true;home_data.erase("display_fresh");
 main->flags|=1;
 mini.update(home_data,main,stock_icon);
 assert(mini_button->children.back()->text=="Status\nunavailable");
 main->flags&=~1u;
 mini.refresh(main,stock_icon);
 assert(std::none_of(mini_button->children.begin(),mini_button->children.end(),[](const fake::Node* child){
  return !(child->flags&1)&&child->text=="Status\nunavailable";
 }));
 assert(std::any_of(mini_button->children.begin(),mini_button->children.end(),[stock_icon](const fake::Node* child){
  return child!=stock_icon&&!(child->flags&1);
 }));
 fake::del(main);mini.clear(); // stock deletion must clear owned pointers safely
 auto second=fake::make(fake::screen);auto button2=fake::make(second);auto icon2=fake::make(button2);button2->w=126;button2->h=57;mini.update(home_data,second,icon2);assert(button2->children.size()>1);mini.clear();assert(button2->children.size()==1);fake::del(second);
 {
  auto*page=fake::make(fake::screen);auto*button=fake::make(page);auto*stock=fake::make(button);
  button->w=126;button->h=57;
  HomeMini mixed;
  Json data={{"fresh",true},{"owner","openace"},{"units",Json::array({
    {{"id","ace0"},{"connected",true}},{{"id","ace1"},{"connected",true}}})},
    {"sources",Json::array({{{"id","ace0:0"},{"kind","ace"},{"unit","ace0"},{"slot",0},{"head","h1"},
     {"identity",{{"color","#008060"}}}}})},{"heads",Json::array()}};
  const std::string colors[]={"#aa1122","#667788","#1155bb","#22aa33"};
  for(unsigned i=0;i<4;++i){
   const auto head="h"+std::to_string(i),source="external:"+head;
   data["sources"].push_back({{"id",source},{"kind","external"},{"head",head}});
   data["heads"].push_back({{"id",head},{"feed",i==1?"unit":"direct"},{"loaded",{{"state","loaded"},{"source",i==1?"ace0:0":source},
    {"identity",{{"color",colors[i]}}}}}});
  }
  mixed.update(data,page,stock);
  auto*container=button;
  unsigned boxes=0,spools=0;int rightmost_box=0,leftmost_spool=126;
  std::vector<std::uint32_t>spool_colors;
  std::vector<fake::Node*>spool_nodes;
  for(auto*child:container->children){
   if(child==stock||child->flags&1)continue;
   if(child->radius>2){++spools;leftmost_spool=std::min(leftmost_spool,child->x);spool_colors.push_back(child->background_color);spool_nodes.push_back(child);}
   else if(child->children.size()==4){++boxes;rightmost_box=std::max(rightmost_box,child->x+child->w);}
  }
  assert(boxes==2&&spools==3&&rightmost_box>=95&&rightmost_box<=leftmost_spool);
  for(unsigned i=0;i<spools;++i){
   const auto*spool=spool_nodes[i];
   assert(spool->x==spool_nodes[0]->x&&spool->y>=0&&spool->y+spool->h<=button->h);
   if(i)assert(spool_nodes[i-1]->y+spool_nodes[i-1]->h<=spool->y);
  }
  assert((spool_colors==std::vector<std::uint32_t>{0xffaa1122,0xff1155bb,0xff22aa33}));
  const auto allocations=fake::nodes.size();
  const auto writes=fake::text_writes;
  data["sources"][0]["identity"]["name"]="Label outside the mini view";
  mixed.update(data,page,stock);
  assert(fake::nodes.size()==allocations&&fake::text_writes==writes);
  data["units"][0]["connected"]=false;
  mixed.update(data,page,stock);
  unsigned visible_boxes=0, visible_spools=0;
  for(auto*child:container->children){
   if(child==stock||child->flags&1)continue;
   if(child->radius>2)++visible_spools;
   else if(child->children.size()==4)++visible_boxes;
  }
  assert(visible_boxes==1&&visible_spools==3);
  data["openace_adoption_available"]=true;
  mixed.update(data,page,stock);
  for(const auto*spool:spool_nodes)assert(spool->y>=19&&spool->y+spool->h<=button->h);
  data["owner"]="standalone";
  mixed.update(data,page,stock);
  std::vector<const fake::Node*>horizontal;
  for(const auto*child:container->children)
   if(child!=stock&&!(child->flags&1)&&child->radius>2)horizontal.push_back(child);
  std::sort(horizontal.begin(),horizontal.end(),[](const fake::Node*a,const fake::Node*b){return a->x<b->x;});
  assert(horizontal.size()==4);
  for(unsigned i=0;i<4;++i){
   assert(horizontal[i]->y==horizontal[0]->y);
   assert(horizontal[i]->background_color==(0xff000000|std::stoul(colors[i].substr(1),nullptr,16)));
  }
  mixed.clear();fake::del(page);
 }
 // Polling survives missing/malformed procedure prose and receipt messages;
 // physical fields and the current operation state remain untouched.
 for(const auto&description:{Json(),Json(3),Json::object()}){
  Http wire;wire.ace_present=false;Port clock;wmp_openace::UiChannel channel;
  wire.extra_status["wm_material"]={{"session_id","text-session"},{"filament_sequence_protocol",1},
   {"filament_procedures",Json::array({{{"head","h0"},{"action","load"},{"source","external:h0"},{"token",std::string(64,'a')},{"description",description},{"target",220}}})},
   {"toolhead_operation",{{"id","old"},{"head","h0"},{"action","take"},{"state","failed"},{"message",Json::object()}}}};
  wire.extra_status["wm_material"]["recovery_restore_error"]=Json::object();
  wire.extra_status["wmp_recovery"]["calibration_failed"]=Json::object();
  Runtime polling(wire,clock,channel);assert(polling.initialize());polling.worker_step(clock.now);
  auto view=RuntimeReceiptTest::status(polling);assert(view.value("fresh",false));
  assert(view["procedures"][0]["description"]==""&&view["procedures"][0]["target_temperature"]=="220");
  assert(view["toolhead_operation"]["id"]=="old"&&view["toolhead_operation"]["state"]=="failed");
  assert(view["toolhead_operation"]["message"]=="toolhead_operation message text unavailable.");
  assert(!view["calibration_failed"].get<std::string>().empty()); // never pretend successful calibration
  assert(!view["recovery_restore_error"].get<std::string>().empty());
  assert(!view.value("managed_operation_hold",true));
  StubBackend sink;App ui(sink);ui.update(view);assert(ui.data().value("fresh",false));
 }
 // Filament details are fetched only on foreground demand, and never merged
 // across a changed backend context. Older helpers retain their normal path.
 {
  Http wire;wire.ace_present=false;Port clock;wmp_openace::UiChannel channel;
  wire.extra_status["wm_material"]={{"session_id","detail-session"},{"command_generation",0},{"filament_details_protocol",1},{"filament_sequence_protocol",1},{"filament_procedures",Json::array()}};
  wire.filament_details=wire.extra_status["wm_material"];
  wire.filament_details["filament_details_ready"]=true;
  wire.filament_details["filament_procedures"]=Json::array({{{"head","h0"},{"action","load"},{"source","external:h0"},{"token",std::string(64,'a')}}});
  auto count=[&]{return std::count(wire.queries.begin(),wire.queries.end(),"/printer/wmp/filament/details");};
  Runtime r(wire,clock,channel);assert(r.initialize());r.worker_step(clock.now);
  assert(count()==0&&RuntimeReceiptTest::status(r)["procedures"].empty());
  RuntimeReceiptTest::details_demand(r,true);clock.now+=700;r.worker_step(clock.now);
  assert(count()==1&&RuntimeReceiptTest::status(r)["procedures"].size()==1);
  RuntimeReceiptTest::details_demand(r,false);clock.now+=700;r.worker_step(clock.now);
  assert(count()==1&&RuntimeReceiptTest::status(r)["procedures"].empty());
  RuntimeReceiptTest::details_demand(r,true);wire.filament_details["session_id"]="another-session";
  const auto failures=wmp_openace::screen_diagnostics().status_failures.load();
  const auto detail_failures=wmp_openace::screen_diagnostics().filament_detail_failures.load();
  clock.now+=700;r.worker_step(clock.now);
  assert(RuntimeReceiptTest::status(r).value("fresh",false));
  assert(RuntimeReceiptTest::status(r)["procedures"].empty());
  assert(!RuntimeReceiptTest::status(r).value("filament_details_ready",true));
  assert(wmp_openace::screen_diagnostics().status_failures.load()==failures);
  assert(wmp_openace::screen_diagnostics().filament_detail_failures.load()==detail_failures+1);
  wire.filament_details["session_id"]="detail-session";wire.filament_details["command_generation"]=1;
  clock.now+=700;r.worker_step(clock.now);assert(RuntimeReceiptTest::status(r).value("fresh",false)&&RuntimeReceiptTest::status(r)["procedures"].empty());
  wire.filament_details["command_generation"]=0;wire.filament_details["filament_details_ready"]=false;
  clock.now+=700;r.worker_step(clock.now);assert(RuntimeReceiptTest::status(r).value("fresh",false)&&RuntimeReceiptTest::status(r)["procedures"].empty());
  wire.on_get=[&](const std::string&path){if(path=="/printer/wmp/filament/details"){clock.now+=1501;throw std::runtime_error("details request failed");}};
  clock.now+=700;r.worker_step(clock.now);assert(RuntimeReceiptTest::status(r).value("fresh",false));
  assert(RuntimeReceiptTest::status(r)["procedures"].empty());
  clock.now+=500;assert(!RuntimeReceiptTest::status(r).value("fresh",false)); // Original base timestamp still expires.
  wire.on_get=nullptr;wire.filament_details["filament_details_ready"]=true;
  clock.now+=700;r.worker_step(clock.now);assert(RuntimeReceiptTest::status(r).value("fresh",false)&&RuntimeReceiptTest::status(r)["procedures"].size()==1);
 }
 // Exercise actual field-filtered HTTP replies: static configuration survives
 // sparse telemetry, while revision changes fetch and verify new configuration.
 {
  Http wire;wire.ace_present=false;wire.filter_fields=true;Port clock;wmp_openace::UiChannel channel;
  auto&helper=wire.extra_status["wm_material"];helper={{"session_id","poll-session"},{"identity_revision","one"},{"identity_writable",true},{"afc_metadata",{{"owner","standalone"}}},{"identities",{{"h0",{{"brand","Red brand"},{"material","PLA"},{"color","#ff0000"}}}}},{"filament_details_protocol",1},{"filament_screen_details_protocol",1}};
  helper["extruder_service_protocol"]=1;helper["extruder_service_ready"]=true;
  helper["extruder_service_reverse"]=true;helper["extruder_service_reverse_heads"]=Json::object();
  helper["extruder_service_reverse_reason"]="";helper["extruder_service"]=Json::object();
  helper["filament_service_hold"]=false;
  Runtime r(wire,clock,channel);r.worker_step(clock.now);assert(RuntimeReceiptTest::status(r).value("fresh",false));
  assert(RuntimeReceiptTest::status(r)["capabilities"]["step"]==true&&RuntimeReceiptTest::status(r)["step_reverse"]==true);
  assert(RuntimeReceiptTest::status(r).at("sources")[0].at("identity").value("brand","")=="Red brand");
  wire.queries.clear();clock.now+=700;r.worker_step(clock.now);assert(wire.queries.empty());
  clock.now+=300;r.worker_step(clock.now);assert(wire.queries.size()==1);
  assert(wire.queries[0].find(MaterialPoll::live_query())!=std::string::npos);
  assert(RuntimeReceiptTest::status(r).at("sources")[0].at("identity").value("brand","")=="Red brand");
  helper["screen_receipt_revision"]=1;
  for(const auto*key:{"filament_operation","toolhead_operation","print_cancel","recovery_retirement"})helper[key]=Json::object();
  clock.now+=1000;r.worker_step(clock.now);
  wire.queries.clear();clock.now+=1000;r.worker_step(clock.now);
  assert(wire.queries.size()==1&&wire.queries.front().find(MaterialPoll::compact_query())!=std::string::npos);
  helper["screen_receipt_revision"]=2;helper["toolhead_operation"]["state"]="complete";
  wire.queries.clear();clock.now+=1000;r.worker_step(clock.now);
  assert(wire.queries.size()==2&&wire.queries.back()=="/printer/objects/query?wm_material="+MaterialPoll::receipt_fields());
  assert(RuntimeReceiptTest::status(r).value("fresh",false));
  helper["identity_revision"]="two";helper["identities"]["h0"]["brand"]="Blue brand";
  wire.queries.clear();clock.now+=1000;r.worker_step(clock.now);assert(wire.queries.size()==2&&wire.queries.back()==MaterialPoll::configuration_query());
  assert(RuntimeReceiptTest::status(r).at("sources")[0].at("identity").value("brand","")=="Blue brand");
  wire.filament_details={{"session_id","poll-session"},{"command_generation",0},{"filament_details_ready",true},{"filament_procedures",Json::array()}};
  // The real helper always advertises its command generation.
  helper["command_generation"]=0;
  auto count=[&]{return std::count(wire.queries.begin(),wire.queries.end(),"/printer/wmp/filament/screen_details");};
  RuntimeReceiptTest::details_demand(r,true);clock.now+=700;r.worker_step(clock.now);assert(count()==1);
  clock.now+=700;r.worker_step(clock.now);assert(count()==1); // Separate detail lease, no redundant HTTP.
  clock.now+=700;r.worker_step(clock.now);assert(count()==1);
  clock.now+=700;r.worker_step(clock.now);assert(count()==2); // Expiration revalidates the plan.
  helper["identity_revision"]="three";
  wire.on_get=[&](const std::string&path){if(path==MaterialPoll::configuration_query())helper["session_id"]="different-session";};
  clock.now+=700;r.worker_step(clock.now);assert(!RuntimeReceiptTest::status(r).value("fresh",true));
 }
 // Integrated helper fields remain live through the compact receipt poll.
 {
  Http wire;wire.filter_fields=true;std::ifstream input(argv[2]);input>>wire.ace;
  Port clock;wmp_openace::UiChannel channel;
  auto&helper=wire.extra_status["wm_material"];
  helper={{"session_id","ace-poll"},{"command_generation",0},{"identity_revision","r1"},{"identity_writable",false},{"afc_metadata",{{"owner","openace"}}},
   {"screen_receipt_revision",1},{"nozzles",Json::object()},{"toolhead_action_protocol",1},{"nozzle_settings_protocol",1},
   {"extruder_service_protocol",1},{"extruder_service_ready",true},{"extruder_service_reverse",true},{"extruder_service_reverse_heads",{{"h0",true}}},{"extruder_service_reverse_reason",""},{"extruder_service",Json::object()},
   {"filament_service_protocol",1},{"filament_service",Json::object()},{"filament_service_hold",false},{"filament_service_error",""},
   {"toolhead_service_available",true},{"toolhead_paused_available",true},{"nozzle_edit_ready",true},
   {"tool_map_protocol",1},{"tool_map_available",true},{"tool_map_operation",Json::object()},
   {"dryer_protocol",1},{"dryers",{{"ace0",{{"temperature_c",28}}}}},{"dryer_operations",Json::object()}};
  for(const auto*key:{"filament_operation","toolhead_operation","print_cancel","recovery_retirement"})helper[key]=Json::object();
  Runtime r(wire,clock,channel);r.worker_step(clock.now);
  auto data=RuntimeReceiptTest::status(r);assert(data.value("fresh",false));
  assert(data["dryer_protocol"]==1&&data["dryers"]["ace0"]["temperature_c"]==28);
  assert(data["capabilities"]["remove_unit"]==false&&data["capabilities"]["save_assignments"]==true);
  assert(data["capabilities"]["toolhead_action"]==true&&data["filament_service_protocol"]==1&&data["step_reverse"]==true);
  helper["dryers"]["ace0"]["temperature_c"]=29;
  helper["tool_map_available"]=false;helper["filament_service_hold"]=true;
  helper["filament_service"]={{"state","running"}};
  wire.queries.clear();clock.now+=1000;r.worker_step(clock.now);data=RuntimeReceiptTest::status(r);
  assert(data.value("fresh",false)&&wire.queries.size()==1);
  assert(wire.queries.front().find(MaterialPoll::with_openace(MaterialPoll::compact_query()))!=std::string::npos);
  assert(data["dryers"]["ace0"]["temperature_c"]==29&&!data.contains("unit_removal_previews"));
  assert(data["capabilities"]["remove_unit"]==false&&data["capabilities"]["save_assignments"]==false&&data["filament_service_hold"]==true);
  wire.queries.clear();clock.now+=700;r.worker_step(clock.now);assert(!wire.queries.empty()); // Coordinated active work retains fast cadence.
 }
 // Actual worker compact routing, page-demand refresh, clears and reconnect.
 {
  Http wire;wire.filter_fields=true;std::ifstream input(argv[2]);input>>wire.ace;
  Port clock;wmp_openace::UiChannel channel;
  auto&live=wire.extra_status["openace_live"];
  auto&material=wire.extra_status["openace_material_state"];
  live={{"session_id","opaque-1"},{"config_revision",wire.ace.at("config_revision")},{"fault_sequence",0},{"recovery_pending",false},
   {"operation",nullptr},{"material_change_prompt",nullptr},{"connected",Json::object()},{"slot_presence",Json::object()}};
  material={{"session_id","opaque-1"},{"legacy_session_id",wire.ace.at("session_id")},{"loaded",wire.ace.value("loaded",Json::object())},
   {"active_tool_map",wire.ace.at("default_tool_map")},{"blocked_tools",Json::object()},{"filament_repair",Json::array()},{"manual_flow",nullptr},{"job",nullptr}};
  wire.extra_status["wm_material"]={{"session_id","compact-wm"},{"afc_metadata",{{"owner","openace"}}}};
  auto details=[&]{return std::count(wire.queries.begin(),wire.queries.end(),"/printer/objects/query?"+std::string(openace_status_query()));};
  Runtime r(wire,clock,channel);r.worker_step(clock.now);assert(RuntimeReceiptTest::status(r).value("fresh",false));assert(details()==1);
  wire.queries.clear();clock.now+=1000;r.worker_step(clock.now);
  assert(details()==0&&wire.queries.size()==1&&wire.queries.front().find("&openace_live&openace_material_state")!=std::string::npos);
  RuntimeReceiptTest::details_demand(r,true);clock.now+=1000;r.worker_step(clock.now);assert(details()==1);
  clock.now+=1000;r.worker_step(clock.now);assert(details()==2); // Refresh while visible, regardless of presence/revision.
  RuntimeReceiptTest::details_demand(r,false);wire.queries.clear();clock.now+=1000;r.worker_step(clock.now);assert(details()==0);
  assert(r.prepare_stock_preview("folder/compact.gcode",false,false,true));
  wire.queries.clear();clock.now+=1000;r.worker_step(clock.now);assert(details()==1);
  RuntimeReceiptTest::preview_back(r);assert(!RuntimeReceiptTest::preview_session(r));
  wire.queries.clear();clock.now+=1000;r.worker_step(clock.now);assert(details()==0);
  material["filament_repair"]=Json::array({{{"head","h0"},{"reason","Needs review"}}});
  clock.now+=1000;r.worker_step(clock.now);assert(RuntimeReceiptTest::status(r)["filament_repairs"].size()==1);
  material["filament_repair"]=Json::array();clock.now+=1000;r.worker_step(clock.now);assert(RuntimeReceiptTest::status(r)["filament_repairs"].empty());
  live["session_id"]="opaque-2";material["session_id"]="opaque-2"; // Legacy integer unchanged.
  clock.now+=1000;r.worker_step(clock.now);assert(!RuntimeReceiptTest::status(r).value("fresh",true));
  clock.now+=1000;r.worker_step(clock.now);assert(RuntimeReceiptTest::status(r).value("fresh",false));
  live["material_change_prompt"]=false;clock.now+=1000;r.worker_step(clock.now);assert(!RuntimeReceiptTest::status(r).value("fresh",true));
  live["material_change_prompt"]=nullptr;clock.now+=1000;r.worker_step(clock.now);assert(RuntimeReceiptTest::status(r).value("fresh",false));
 }
 // Unknown metadata must not reveal legacy stock colors. Presence transitions
 // repaint even when configured source metadata is unchanged, in head order.
 auto manual=fake::make(fake::screen);auto manual_button=fake::make(manual);auto legacy_icon=fake::make(manual_button);manual_button->w=126;manual_button->h=57;
 home_data["owner"]="standalone";home_data["sources"]=Json::array();home_data["heads"]=Json::array();
 for(int i=3;i>=0;--i){
  const auto id="h"+std::to_string(i);
  home_data["sources"].push_back({{"kind","external"},{"head",id},{"identity",{{"material","Unknown"},{"color","#ff0000"}}}});
  home_data["heads"].push_back({{"id",id},{"loaded",{{"state",i==2?"empty":i==3?"unknown":"loaded"},{"identity",Json::object()}}}});
 }
 mini.update(home_data,manual,legacy_icon);std::vector<fake::Node*> circles(manual_button->children.begin()+1,manual_button->children.end());
 assert(circles.size()==4&&(legacy_icon->flags&1));
 for(auto*circle:circles)assert(!(circle->flags&2));
 home_data["heads"][0]["actual"]=29;home_data["heads"][0]["target"]=220;
 mini.update(home_data,manual,legacy_icon);assert(circles.back()->live);
 assert(circles[0]->background_opacity==255&&circles[1]->background_opacity==255);
 assert(circles[0]->background_color==0xff888888); // Never cached red source/stock color.
 assert(circles[2]->background_opacity==0&&circles[2]->children.empty());
 assert(circles[3]->background_opacity==0&&circles[3]->children[0]->text=="?");
 auto home_children=manual_button->children;auto home_allocations=fake::nodes.size();
 home_data["heads"][1]["loaded"]["identity"]={{"color","#12ab34"}};
 home_data["heads"][1]["loaded"]["state"]="loaded"; // Head 3, reversed input order.
 mini.update(home_data,manual,legacy_icon);assert(circles.back()->live);
 assert(circles[2]->background_opacity==255);
 assert(circles[2]->background_color==0xff12ab34);
 assert(manual_button->children==home_children&&fake::nodes.size()==home_allocations);
 home_data["fresh"]=false;mini.update(home_data,manual,legacy_icon);auto stale_allocations=fake::nodes.size();
 home_data["fresh"]=true;mini.update(home_data,manual,legacy_icon);
 assert(fake::nodes.size()==stale_allocations);for(auto*child:circles)assert(child->live&&!(child->flags&1));
 home_data["fresh"]=false;mini.update(home_data,manual,legacy_icon);
 assert(fake::nodes.size()==stale_allocations);
 home_data["fresh"]=true;mini.update(home_data,manual,legacy_icon);

 home_data["heads"][1]["loaded"]["identity"]["appearance"]="translucent";
 mini.update(home_data,manual,legacy_icon);assert(!circles[2]->children.empty()&&circles[2]->clip_corner);
 const auto checker_allocations=fake::nodes.size();
 for(int i=0;i<100;++i)mini.update(home_data,manual,legacy_icon);
 assert(fake::nodes.size()==checker_allocations);
 home_data["heads"][1]["loaded"]["identity"]["appearance"]="standard";
 mini.update(home_data,manual,legacy_icon);
 for(auto*tile:circles[2]->children)assert(tile->flags&1);
 fake::del(manual);mini.clear();

 // Cached constructor refresh installs the native view before the page is shown.
 {
  auto*host=fake::make(fake::screen);host->flags|=1;auto*button=fake::make(host);button->w=126;button->h=57;auto*original=fake::make(button);
  HomeMini view;view.update(home_data,host,original);
  assert(button->children.size()==1);view.refresh(host,original);
  auto*owned=button->children.back();assert(owned!=original&&(original->flags&1)&&owned->parent==button);
  assert(!(owned->flags&2));fake::unflag(host,1);
  const auto allocations=fake::nodes.size();for(int i=0;i<100;++i)view.refresh(host,original);
  assert(fake::nodes.size()==allocations&&button->children.back()==owned);
  host->flags|=1;view.update(home_data,host,original,false);
  assert((original->flags&1)&&button->children.back()==owned);fake::del(host);view.clear();
 }
 // Restoring the stock button keeps its original objects and removes WM+ children.
 {
  auto*host=fake::make(fake::screen);auto*button=fake::make(host);button->w=126;button->h=57;
  auto*original=fake::make(button);auto*already_hidden=fake::make(button);already_hidden->flags|=1;
  HomeMini overlay;overlay.update(home_data,host,original);
  assert((original->flags&1)&&(already_hidden->flags&1));
  auto*owned=button->children.back();auto allocations=fake::nodes.size();
  for(int i=0;i<100;++i)overlay.update(home_data,host,original,false);
  assert(fake::nodes.size()==allocations&&button->children.back()==owned);
  fake::unflag(original,1);overlay.update(home_data,host,original,false);assert(original->flags&1);
  fake::del(already_hidden);overlay.clear();
  assert(original->live&&!(original->flags&1)&&original->callbacks.empty());
  overlay.update(home_data,host,original);assert(original->flags&1);
  overlay.clear();assert(button->children.size()==1&&!(original->flags&1)&&original->callbacks.empty());
  overlay.update(home_data,host,original);fake::del(host);overlay.clear();
 }
 // Runtime production navigation must retain the stock page hierarchy.
}

static void preview_runtime_tests(Json&data,Http&http,Port&port,Json&preview_fixture){
 // Reset refusal queues only presentation, retains its modal during sync, and
 // never unhides the stock top layer or reaches a backend command transport.
 {
  struct NoCommands: wmp_openace::HttpPort {
   std::string get(const std::string&)override{assert(false);return "";}
   std::string post(const std::string&,const std::string&)override{assert(false);return "";}
  }no_commands;
  wmp_openace::UiChannel channel;Runtime runtime(no_commands,port,channel);
  const auto original_flags=fake::top->flags;fake::top->flags|=1;
  const auto before=fake::sys->children.size();runtime.request_factory_reset_refusal();
  assert(fake::sys->children.size()==before);runtime.gui_step();
  assert(fake::sys->children.size()==before+1);auto*root=fake::sys->children.back();
  auto*panel=root->children[0];auto*close=panel->children[1];
  assert(panel->children[0]->text.find("first uninstall WM+ with the installer")!=std::string::npos);
  assert(close->children[0]->text=="CLOSE");
  assert(panel->background_opacity==255&&panel->background_color==0xff3c3f43U);
  assert(close->y==6&&close->background_opacity==0&&panel->children[0]->y>close->y+close->h);
  runtime.request_factory_reset_refusal();runtime.gui_step();
  assert(fake::sys->children.back()==root&&fake::sys->children.size()==before+1);
  assert(fake::top->flags&1);fake::send(close,7);assert(!root->live);
  runtime.gui_step();assert(fake::sys->children.size()==before);
  runtime.request_factory_command_refusal();assert(fake::sys->children.size()==before);
  runtime.gui_step();root=fake::sys->children.back();panel=root->children[0];close=panel->children[1];
  assert(panel->children[0]->text.find("No trigger command was sent")!=std::string::npos);
  assert(fake::top->flags&1);fake::send(close,7);assert(!root->live);
  fake::top->flags=original_flags;
 }
 // Runtime binds the real worker to retained USB widgets; review is explicit.
 {
  struct CopyPort: wmp_openace::HttpPort {
   unsigned requests=0;
   std::string get(const std::string&)override{assert(false);return "";}
   std::string post(const std::string&path,const std::string&body)override{
    const bool dir=path=="/server/files/directory";assert(dir||path=="/server/files/copy");++requests;
    auto args=Json::parse(body);
    return Json{{"result",{{"action",dir?"create_dir":"create_file"},{"item",{{"root","gcodes"},{"path",args.at(dir?"path":"dest").get<std::string>().substr(7)},{"size",12}}}}}}.dump();
   }
  }copy_http;
  char directory[]="/tmp/wmp-native-usb-XXXXXX";assert(::mkdtemp(directory));
  {std::ofstream file(std::string(directory)+"/part.gcode");file<<"G1 X1\nG1 X2\n";}
  wmp_openace::UiChannel channel;Runtime runtime(http,port,channel);runtime.enable_usb(copy_http,directory);
  auto ready=data;ready["fresh"]=true;ready["owner"]="standalone";ready["job"]={{"state","idle"}};
  ready["fresh"]=false;ready["job"]={{"state","printing"}};ready["revision"]="";
  RuntimeReceiptTest::usb_status(runtime,ready);
  unsigned reviews=0;runtime.set_local_preview([&](void*,const std::string&path){++reviews;assert(path.find("WM_USB_")==0);});
  assert(runtime.prepare_usb_preview("part.gcode"));
  auto usb=make_preview();fake::bind(usb.content,reinterpret_cast<void(*)(void*)>(preview_refresh_event),30,nullptr);
  assert(StockPreviewInventory::resolve(usb));auto*start=static_cast<fake::Node*>(usb.start);auto*cancel=static_cast<fake::Node*>(usb.cancel);
  fake::make(start)->text="Start";fake::make(cancel)->text="Cancel";assert(runtime.usb_preview_created(usb));
  auto wait_state=[&](const std::string&state){
   assert(test_wait([&]{return RuntimeReceiptTest::usb_result(runtime).value("state","")==state;}));};
  wait_state("ready");RuntimeReceiptTest::usb_tick(runtime);assert(!(start->state&128));
  fake::send(start,7);wait_state("copied");RuntimeReceiptTest::usb_tick(runtime);assert(copy_http.requests==2&&reviews==0);
  fake::send(start,7);assert(reviews==1);fake::send(cancel,7);assert(!runtime.active());
  RuntimeReceiptTest::usb_tick(runtime);assert(reviews==1);fake::del(usb.page);
  ::unlink((std::string(directory)+"/part.gcode").c_str());::rmdir(directory);
 }
 // Exercise the production stock-preview handoff through Runtime. Metadata
 // arrives after attachment; it must populate the retained content without
 // allocating a replacement shell or navigating back after the user leaves.
 {
  wmp_openace::UiChannel native_channel;Runtime native_runtime(http,port,native_channel);
  assert(native_runtime.initialize());
  const std::string native_path="folder/native.gcode";
  assert(native_runtime.prepare_stock_preview(native_path,false,true,true));
  auto*stock_page=fake::make(fake::screen);auto*sidebar=fake::make(stock_page);
  StockPreviewWidgets native_widgets;native_widgets.page=stock_page;native_widgets.content=fake::make(stock_page);
  auto*content=static_cast<fake::Node*>(native_widgets.content);content->w=670;content->h=400;
  native_widgets.title=fake::make(content);static_cast<fake::Node*>(native_widgets.title)->text=native_path;
  auto*panel=fake::make(content);panel->w=389;
  for(auto&source:native_widgets.sources)source=fake::make(panel);
  for(auto&destination:native_widgets.destinations)destination=fake::make(panel);
  for(unsigned i=0;i<3;++i){native_widgets.options[i]=fake::make(content);fake::bind(native_widgets.options[i],reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(i));}
  auto*start=fake::make(content);auto*cancel=fake::make(content);fake::make(cancel)->text="Cancel";
  fake::bind(start,reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(4));
  fake::bind(cancel,reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(3));
  fake::bind(content,reinterpret_cast<void(*)(void*)>(preview_refresh_event),30,nullptr);
  assert(native_runtime.stock_preview_created(native_widgets,"stock-white.bin"));
  assert(native_runtime.active());
  bool inline_loading=false;for(const auto&node:fake::nodes)if(node->live&&node->parent==content&&node->text=="Loading file information...")inline_loading=true;
  assert(inline_loading);
  auto native_data=preview_fixture;native_data["files"][0]["id"]=native_path;
  auto loading=native_data;loading["revision"]="initial-metadata-loading";
  loading["files"][0]["metadata_loading"]=true;loading["files"][0]["sliced"]=Json::array();
  RuntimeReceiptTest::adoption_status(native_runtime,loading,http.ace,port.now);
  native_runtime.gui_step();
  bool still_loading=false;for(const auto&node:fake::nodes)if(node->live&&node->parent==content&&node->text=="Loading file information...")still_loading=true;
  assert(still_loading);
  RuntimeReceiptTest::adoption_status(native_runtime,native_data,http.ace,port.now);
  native_runtime.gui_step();
  assert(stock_page->children.size()==2&&sidebar->live&&content->live);
  auto preview_state=RuntimeReceiptTest::preview(native_runtime);
  assert(preview_state["rows"].size()==6);
  assert(preview_state.value("reason","").find("Configuration changed")==std::string::npos);
  assert(preview_state["options"]["leveling"]==false&&preview_state["options"]["timelapse"]==true);
  assert(preview_state.at("editable")==true);
  port.now+=2001;
  RuntimeReceiptTest::preview_tick(native_runtime);
  assert(RuntimeReceiptTest::preview(native_runtime).at("editable")==false);
  RuntimeReceiptTest::heartbeat(native_runtime,port.now);
  RuntimeReceiptTest::preview_tick(native_runtime);
  assert(RuntimeReceiptTest::preview(native_runtime).at("editable")==true);
  assert(fake::screen->children.size()==1); // only the original stock page
  fake::send(cancel,7);assert(!native_runtime.active()&&sidebar->live&&!content->live);
  native_runtime.gui_step();assert(!native_runtime.active()&&stock_page->children.size()==1);
  assert(!RuntimeReceiptTest::preview_session(native_runtime));
  // An accepted local start leaves preview on the next GUI update, before
  // backend admission completes. Navigation never creates another request.
  assert(native_runtime.prepare_stock_preview(native_path,false,true,true));
  native_widgets.content=fake::make(stock_page);content=static_cast<fake::Node*>(native_widgets.content);content->w=670;content->h=400;
  native_widgets.title=fake::make(content);static_cast<fake::Node*>(native_widgets.title)->text=native_path;
  panel=fake::make(content);panel->w=389;
  for(auto&source:native_widgets.sources)source=fake::make(panel);
  for(auto&destination:native_widgets.destinations)destination=fake::make(panel);
  for(unsigned i=0;i<3;++i){native_widgets.options[i]=fake::make(content);fake::bind(native_widgets.options[i],reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(i));}
  start=fake::make(content);cancel=fake::make(content);fake::make(cancel)->text="Cancel";
  fake::bind(start,reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(4));
  fake::bind(cancel,reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(3));
  fake::bind(content,reinterpret_cast<void(*)(void*)>(preview_refresh_event),30,nullptr);
  assert(native_runtime.stock_preview_created(native_widgets,"stock-white.bin"));
  unsigned home_handoffs=0;native_runtime.set_stock_navigation([&](const char*name){assert(std::string(name)=="main_page");++home_handoffs;});
  native_data["owner"]="standalone";
  RuntimeReceiptTest::adoption_status(native_runtime,native_data,http.ace,port.now);
  RuntimeReceiptTest::pending_app(native_runtime,native_data);
  RuntimeReceiptTest::preview_tick(native_runtime);
  assert(home_handoffs==1&&!content->live&&sidebar->live);
  assert(RuntimeReceiptTest::app_operation(native_runtime).value("state","")=="pending");
  RuntimeReceiptTest::preview_tick(native_runtime);assert(home_handoffs==1);
  fake::del(stock_page);
 }
}
