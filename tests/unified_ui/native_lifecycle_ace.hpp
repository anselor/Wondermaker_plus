// Part of native_lifecycle.cpp (included there, one translation unit).
// ACE filament editor, units, dryer, print preparation and Raise bed.

static void ace_unit_tests(char**argv,Json&data,StubBackend&backend,Http&http,Port&port){
 {
  auto imported=data;imported["owner"]="standalone";imported["units"]=Json::array();
  imported["sources"]=Json::array({{{"id","external:h0"},{"kind","external"},{"head","h0"},{"name","Head 1"},{"available",true},{"identity",{{"brand","Generic"},{"material","PLA"},{"color","#888888"}}}}});
  imported["filament_catalogue"]=Json::array({{{"name","Example PETG"},{"identity",{{"brand","Example"},{"material","PETG"},{"nozzle_temp",245},{"nozzle_temp_min",230},{"nozzle_temp_max",260}}}}});
  auto*parent=fake::make(fake::screen);StockAceFilaments view;view.mount(parent);view.update(imported,"",670,340);
  auto find=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text)for(auto*p=n->parent;p;p=p->parent)if(p==parent)return n->parent;return static_cast<fake::Node*>(nullptr);};
  fake::send(fake::head_icon(parent,0)->parent,7);view.update(imported,"",670,340);fake::send(find("Edit"),7);view.update(imported,"",670,340);
  fake::Node*profiles=nullptr;for(const auto&n:fake::nodes)if(n->live&&n->options=="Custom\nExample PETG")profiles=n.get();
  assert(profiles);fake::send(profiles,31);profiles->selected=1;fake::send(profiles,28);view.update(imported,"",670,340);
  assert(view.identity_ready());const auto draft=view.draft_identity();assert(draft["material"]=="PETG"&&draft["brand"]=="Example"&&draft["nozzle_temp"]==245&&draft["color"]=="#888888");
  view.discard_drafts();assert(!view.modal_active());fake::del(parent);
 }
 // ACE units occupy a scroll pane within stock content, not a replacement root.
 auto*ace_page=fake::make(fake::screen);auto*ace_content=fake::make(ace_page);
 StockAceFilaments ace_view;std::string ace_action;ace_view.action=[&](const std::string&id){ace_action=id;};
 ace_view.mount(ace_content);auto*pane=ace_content->children.back();
 ace_view.update(data,"h0",670,340);assert(pane->parent==ace_content&&pane->dir==12&&pane->y==52);
 {
  const std::string explanation="Shared-head switching: unload has no qualified withdrawal procedure";
  auto held=data;held["owner"]="openace";held["fresh"]=true;
  held["routes"]=Json::array({{{"id","T0"},{"eligible",false},{"reason",explanation}},
                            {{"id","T2"},{"eligible",false},{"reason",explanation}},
                            {{"id","T1"},{"eligible",true},{"reason",""}}});
  auto visible=[&](const std::string&text){
   for(const auto&n:fake::nodes){if(n->live&&n->text==text){
    for(auto*p=n->parent;p;p=p->parent){if(p==pane&&!(n->flags&1))return true;}
   }}
   return false;
  };
  const std::string repair="Head 1 needs attention\nCheck the interrupted source path";
  held["filament_repairs"]=Json::array({{{"head","h0"},{"label","Head 1 needs attention"},{"reason","Check the interrupted source path"}}});
  ace_view.update(held,"h0",670,340);
  assert(!visible("T0, T2: "+explanation));
  assert(visible(repair));
  assert(!visible("T0: "+explanation)); // Shared reason appears once.
  held["fresh"]=false;ace_view.update(held,"h0",670,340);
  assert(!visible("T0, T2: "+explanation));assert(!visible(repair));
  held["fresh"]=true;held["owner"]="standalone";ace_view.update(held,"h0",670,340);
  assert(!visible("T0, T2: "+explanation));
  assert(!visible(repair));
  held["owner"]="openace";held["routes"]=Json::array();ace_view.update(held,"h0",670,340);
  assert(visible(repair));
  held["filament_repairs"]=Json::array();ace_view.update(held,"h0",670,340);assert(!visible(repair));
  assert(!visible("T0, T2: "+explanation));
  ace_view.update(data,"h0",670,340);
 }
 const auto ace_allocations=fake::nodes.size();pane->scroll=90;
 ace_view.update(data,"h0",670,340);assert(fake::nodes.size()==ace_allocations&&pane->scroll==90);
 fake::Node*slot_card=nullptr;
 for(const auto&node:fake::nodes)if(node->live&&node->text=="Slot 1"&&node->parent->parent->parent==pane){slot_card=node->parent;break;}
 assert(slot_card&&slot_card->opacity==255);
 // A slot tile in its unit tray, filled with the filament colour.
 assert(slot_card->w==FilamentTrays::tile_w(670)&&slot_card->h==FilamentTrays::tile_h&&(slot_card->flags&2));
 assert(slot_card->background_opacity==255&&slot_card->background_color!=TileArt::empty_fill&&slot_card->parent->radius==12);
 // A status refresh during a press retains the card and every stable child.
 const auto stable_count=fake::nodes.size();auto*pressed_card=slot_card;
 fake::send(pressed_card,0);
 auto fluctuating=data;fluctuating["fresh"]=false;
 ace_view.update(fluctuating,"h0",670,340);
 assert(pressed_card->live&&(pressed_card->state&128)&&fake::nodes.size()==stable_count);
 fake::send(pressed_card,7);assert(ace_action.empty()); // Stale actions still fail closed.
 fake::send(pressed_card,0);
 fluctuating=data;fluctuating["units"][0]["connected"]=false;
 ace_view.update(fluctuating,"h0",670,340);
 assert(pressed_card->live&&(pressed_card->parent->flags&1)&&fake::nodes.size()==stable_count);
 fake::send(pressed_card,7);assert(ace_action.empty());
 ace_view.update(data,"h0",670,340);
 assert(pressed_card->live&&!(pressed_card->parent->flags&1)&&!(pressed_card->state&128)&&fake::nodes.size()==stable_count);
 assert(pressed_card->callbacks.size()==1);
 fake::send(pressed_card,0);auto rerouted=data;rerouted["revision"]="changed-during-press";
 ace_view.update(rerouted,"h0",670,340);fake::send(pressed_card,7);
 ace_view.update(data,"h0",670,340);
 assert(fake::nodes.size()==stable_count); // No source menu opened for a changed context.
 for(auto*a:slot_card->children)for(auto*b:slot_card->children){
  if(a==b||a->text.empty()||b->text.empty())continue;
  assert(a->y+a->h<=b->y||b->y+b->h<=a->y);
 }

fake::send(slot_card,7);assert(ace_action.empty());
 ace_view.update(data,"h0",670,340);
 fake::Node*slot_edit_menu=nullptr;
 for(const auto&node:fake::nodes)if(node->live&&node->text=="Edit")for(auto*p=node->parent;p;p=p->parent)if(p==pane)slot_edit_menu=node->parent;
 assert(slot_edit_menu&&ace_view.selected_source().is_null());
 auto*retired_menu_address=slot_edit_menu->parent;
 fake::send(slot_edit_menu,7);
 ace_view.update(data,"h0",670,340);bool source_profile=false;fake::Node*source_back=nullptr;
 for(const auto&node:fake::nodes)if(node->live&&node->parent&&node->parent->parent==pane){

  if(node->text=="BACK")source_back=node->parent;
 }
 for(const auto&node:fake::nodes)if(node->live&&node->parent&&node->parent->parent==pane&&node->text=="Generic")source_profile=true;
 assert(source_profile&&source_back);
 // Model LVGL reusing a deleted menu's address for an unrelated live object.
 // Opening a later menu must not hide that replacement object.
 assert(!retired_menu_address->live);
 *retired_menu_address=fake::Node();
 retired_menu_address->parent=fake::screen;
 fake::screen->children.push_back(retired_menu_address);

 auto reopen_slot_editor=[&]{
  ace_view.update(data,"h0",670,340);
  fake::Node*card=nullptr;
  for(const auto&node:fake::nodes)if(node->live&&node->text=="Slot 1"&&node->parent->parent->parent==pane)card=node->parent;
  assert(card);fake::send(card,7);ace_view.update(data,"h0",670,340);
  fake::Node*edit=nullptr;
  for(const auto&node:fake::nodes)if(node->live&&node->text=="Edit")for(auto*p=node->parent;p;p=p->parent)if(p==pane)edit=node->parent;
  assert(edit);fake::send(edit,7);ace_view.update(data,"h0",670,340);
 };
 const auto editing_id=ace_view.selected_source().at("id").get<std::string>();
 ace_view.colour_draft(editing_id,"#ffffff");ace_view.update(data,"h0",670,340);
 {
  auto unavailable=data;unavailable["capabilities"]["save_identity"]=false;
  ace_view.update(unavailable,"h0",670,340);assert(!ace_view.identity_ready());
  bool explained=false;for(const auto&node:fake::nodes)if(node->live&&node->text.find("Filament settings cannot be saved on this printer.")!=std::string::npos)explained=true;
  assert(explained);ace_view.update(data,"h0",670,340);
 }

 // Loading temperature uses the numeric editor as a draft; no heater command.
 std::function<bool(int)> save_filament_temperature;
 ace_view.filament_temperature_input=[&](int initial,const std::string&caption,std::function<bool(int)>commit){assert(initial==220&&caption=="Filament load temp (1-350 C)");save_filament_temperature=commit;};
 ace_view.update(data,"h0",670,340);
 fake::Node*temperature_button=nullptr;
 for(const auto&node:fake::nodes)if(node->live&&node->parent&&node->parent->parent==pane&&(node->text=="220 C (default)"||node->text=="210 C"))temperature_button=node->parent;
 assert(temperature_button);fake::send(temperature_button,7);assert(save_filament_temperature);
 assert(!save_filament_temperature(0)&&!save_filament_temperature(351));
 assert(save_filament_temperature(215));assert(ace_view.draft_identity()["nozzle_temp"]==215&&ace_view.identity_ready());
 assert(!save_filament_temperature(216)); // Draft changed since keypad opened.
 fake::Node*same_material=nullptr;
 for(auto*node:pane->children)if(node->options.find("PLA\nPETG")==0)same_material=node;
 assert(same_material);fake::send(same_material,31);same_material->selected=0;fake::send(same_material,28);
 assert(ace_view.draft_identity()["nozzle_temp"]==215); // Reselecting PLA preserves the draft.

 ace_view.colour_saved(data,ace_view.selected_source());
 assert(!save_filament_temperature(215)); // Old callback cannot overwrite a completed edit.
 ace_view.filament_temperature_input={};
 assert(!ace_view.modal_active());reopen_slot_editor();
 const auto before_material_preview=ace_view.draft_identity();
 assert(ace_view.modal_active()&&pane->y==8&&pane->h==324&&!(pane->flags&16));
 for(auto*node:pane->children){
  assert(node->y>=0&&node->y+node->h<=pane->h);
  for(auto*caption:node->children)if(caption->text=="BACK"||caption->text=="SAVE")assert(node->y==0);
 }
 fake::Node*material_entry=nullptr;
 for(auto*node:pane->children)if(node->options.find("PLA\nPETG")==0)material_entry=node;
 assert(material_entry);
 // Telemetry/revision redraws retain widgets; their attached styles must not
 // accumulate. Stock LVGL stores the style count in a six-bit field.
 std::map<fake::Node*,std::size_t>editor_styles;
 for(const auto&node:fake::nodes)if(node->live)editor_styles[node.get()]=node->styles.size();
 for(int refresh=0;refresh<128;++refresh){
  auto changing=data;changing["fresh"]=(refresh%2)==0;
  ace_view.update(changing,"h0",670,340);
 }
 ace_view.update(data,"h0",670,340);
 for(const auto&entry:editor_styles)if(entry.first->live)assert(entry.first->styles.size()==entry.second);
 // Real LVGL reparents an open list to the screen. A long material list must
 // stay below the modal actions and within its content even on cached ticks.
 fake::popup_owner=material_entry;fake::popup_list=fake::make(fake::screen);
 auto*popup=fake::popup_list;popup->x=255;popup->y=-80;popup->w=800;popup->h=600;
 material_entry->open=true;fake::send(material_entry,31);
 // Keep the open selector and its callback armed while unrelated status and
 // freshness change. No set_options/recreation may reset an active list.
 auto*open_material=material_entry;const auto open_allocations=fake::nodes.size();
 auto changed_status=data;changed_status["units"][0]["connected"]=false;
 ace_view.update(changed_status,"h0",670,340);
 assert(open_material->live&&open_material->open&&fake::nodes.size()==open_allocations);
 changed_status["fresh"]=false;ace_view.update(changed_status,"h0",670,340);
 assert(open_material->live&&open_material->open&&(open_material->state&128));
 ace_view.update(data,"h0",670,340);
 assert(open_material->live&&open_material->open&&!(open_material->state&128)&&fake::nodes.size()==open_allocations);
 ace_view.update(data,"h0",670,340);
 assert(popup->y>=pane->y+38&&popup->y+popup->h<=pane->y+pane->h);
 assert(popup->x>=pane->x&&popup->x+popup->w<=pane->x+pane->w);
 auto popup_y=popup->y,popup_height=popup->h;ace_view.update(data,"h0",670,340);
 assert(popup->y==popup_y&&popup->h==popup_height);
 material_entry->open=false;fake::del(popup);fake::popup_owner=fake::popup_list=nullptr;
 material_entry->selected=1;fake::send(material_entry,28);
 ace_view.update(data,"h0",670,340);assert(ace_view.draft_identity()["material"]=="PETG"&&ace_view.identity_ready());
 for(auto*node:pane->children)if(node->options.find("PLA\nPETG")==0)material_entry=node;
 fake::send(material_entry,31);material_entry->selected=0;fake::send(material_entry,28);ace_view.update(data,"h0",670,340);
 assert(ace_view.draft_identity()==before_material_preview);
 // A material edit after a successful save must retire the success notice.
 auto saved_source=ace_view.selected_source();
 {
  StockAceFilaments standalone_editor;auto*parent=fake::make(fake::screen);
  auto standalone_data=data;standalone_data["owner"]="standalone";
  const auto head=saved_source.value("head","h0");
  auto external_source=saved_source;external_source["kind"]="external";external_source["id"]="external:"+head;
  standalone_data["sources"]=Json::array({external_source});
  for(auto&entry:standalone_data["heads"])if(entry.value("id","")==head)entry["loaded"]={{"state","empty"}};
  std::string destination;standalone_editor.action=[&](const std::string&value){destination=value;};
  standalone_editor.mount(parent);standalone_editor.update(standalone_data,head,670,340);
  assert(standalone_editor.open_head_identity(head));standalone_editor.source_origin(2);
  standalone_editor.update(standalone_data,head,670,340);assert(standalone_editor.modal_active());
  auto appearance_choice=[&](){for(const auto&node:fake::nodes)if(node->live&&node->options=="Standard\nGradient\nCo-extrusion")for(auto*p=node->parent;p;p=p->parent)if(p==parent)return node.get();return static_cast<fake::Node*>(nullptr);};
  auto*appearance=appearance_choice();assert(appearance&&appearance->selected==0);
  const auto original_identity=standalone_editor.draft_identity();
  // Opacity comes from the colour (#RRGGBBAA); Translucent is no appearance.
  assert(appearance->options=="Standard\nGradient\nCo-extrusion");
  standalone_editor.colour_draft(external_source.value("id",""),"#12345680");
  standalone_editor.update(standalone_data,head,670,340);
  assert(standalone_editor.draft_identity()["color"]=="#12345680"&&standalone_editor.identity_ready());
  {bool caption=false;for(const auto&n:fake::nodes)if(n->live&&n->text=="#123456 · Translucent 50%")caption=true;assert(caption);}
  assert(filament_cosmetic_edit(original_identity,standalone_editor.draft_identity()));
  assert(standalone_editor.draft_identity()["material"]==original_identity["material"]);
  const auto translucent_allocations=fake::nodes.size();
  for(int i=0;i<100;++i)standalone_editor.update(standalone_data,head,670,340);
  assert(fake::nodes.size()==translucent_allocations);
  appearance=appearance_choice();fake::send(appearance,31);appearance->selected=2;fake::send(appearance,28);
  standalone_editor.update(standalone_data,head,670,340);
  assert(standalone_editor.draft_identity()["appearance"]=="co-extrusion");
  assert(standalone_editor.draft_identity()["color"]=="#12345680");
  standalone_editor.colour_saved(standalone_data,external_source);
  assert(!standalone_editor.modal_active()&&destination=="toolhead:2");
  // HEAD-LOADED: the head sensor sees filament nobody recorded (unknown
  // material). The external card offers Unload; a hand-fed head unloads with
  // WM+, an ACE-fed or mapped head through openACE (OPENACE_UNLOAD).
  {
   auto head_loaded=standalone_data;
   for(auto&entry:head_loaded["heads"])if(entry.value("id","")==head)
    entry["loaded"]={{"state","loaded"},{"source","external:"+head},{"identity",Json::object()},{"identity_known",false}};
   standalone_editor.update(head_loaded,head,670,340);
   fake::Node*unload=nullptr;
   for(const auto&n:fake::nodes)if(n->live&&n->text=="Unload")for(auto*p=n->parent;p;p=p->parent)if(p==parent)unload=n.get();
   assert(unload&&unload->parent->h>=34);
   destination.clear();fake::send(unload->parent,7);assert(destination=="unload-source:external:"+head);
   assert(filament_unload_source(head_loaded,head)=="external:"+head); // Hand-fed: WM+ unload.
   struct Capture:Backend{Request request;unsigned calls=0;std::string unavailable(const std::string&)const override{return "";}
    Receipt submit(const Request&r)override{request=r;++calls;return {"u1","pending",""};}} wm;
   FilamentProcedureReview review;assert(review.open(head_loaded,head,"unload")&&review.source().value("id","")=="external:"+head);
   // openACE with an ACE slot mapped to this head: the unload goes through openACE.
   auto ace_fed=head_loaded;ace_fed["owner"]="openace";
   ace_fed["sources"].push_back({{"id","ace0:1"},{"kind","ace"},{"head",head},{"label","A2"},{"available",true}});
   assert(filament_unload_source(ace_fed,head)=="ace0:1");
   FilamentProcedureReview ace_review;assert(ace_review.open(ace_fed,head,"unload")&&ace_review.source().value("id","")=="ace0:1");
   // Fed from a unit (feed=unit) counts too; a head with neither stays hand-fed.
   auto unit_fed=head_loaded;for(auto&entry:unit_fed["heads"])if(entry.value("id","")==head)entry["feed"]="unit";
   unit_fed["sources"].push_back({{"id","ace0:1"},{"kind","ace"},{"head",head}});
   assert(filament_unload_source(unit_fed,head)=="ace0:1");
   auto other=ace_fed;other["sources"].back()["head"]=head=="h0"?"h1":"h0";
   assert(filament_unload_source(other,head)=="external:"+head);
   // A recorded ACE source wins; a known identity keeps the material label.
   auto recorded=ace_fed;for(auto&entry:recorded["heads"])if(entry.value("id","")==head)entry["loaded"]["source"]="ace0:2";
   assert(filament_unload_source(recorded,head)=="ace0:2");
   (void)wm;
  }
  fake::del(parent);
 }
 {
  // Appearance and extra colours are edited on WM+ only: openACE gets no
  // appearance editor (not before its R2), even if it advertises one.
  StockAceFilaments editor;auto*parent=fake::make(fake::screen);
  auto current=data;
  const auto head=saved_source.at("head").get<std::string>();
  auto ace_current=data;ace_current["capabilities"]["filament_appearance"]=true;
  for(auto&entry:ace_current["heads"])if(entry.value("id","")==head)
   entry["loaded"]={{"state","loaded"},{"source",saved_source.at("id")}};
  current["owner"]="standalone";
  auto external=saved_source;external["kind"]="external";external["id"]="external:"+head;
  current["sources"]=Json::array({external});
  for(auto&entry:current["heads"])if(entry.value("id","")==head)entry["loaded"]={{"state","empty"}};
  const auto source=external.at("id").get<std::string>();
  auto dropdown=[&](){
   for(const auto&node:fake::nodes)if(node->live&&node->options=="Standard\nGradient\nCo-extrusion")
    for(auto*p=node->parent;p;p=p->parent)if(p==parent)return node.get();
   return static_cast<fake::Node*>(nullptr);
  };
  auto select=[&](unsigned index){
   auto*choice=dropdown();assert(choice);
   fake::send(choice,31);choice->selected=index;fake::send(choice,28);
   editor.update(current,head,670,340);
  };
  editor.mount(parent);editor.update(ace_current,head,670,340);
  assert(editor.open_head_identity(head));editor.update(ace_current,head,670,340);
  assert(!dropdown()&&!editor.draft_identity().contains("additional_colors"));
  editor.discard_drafts();
  editor.update(current,head,670,340);
  assert(editor.open_head_identity(head));editor.update(current,head,670,340);
  auto*choice=dropdown();assert(choice&&(choice->parent->flags&16));
  select(1);
  assert(editor.draft_identity()["appearance"]=="gradient"&&!editor.identity_ready());
  editor.additional_colour_draft(source,0,"#FF5B4C");
  editor.additional_colour_draft(source,1,"#403AAE");
  editor.update(current,head,670,340);
  assert(editor.identity_ready());
  assert(editor.draft_identity()["additional_colors"]==Json::array({"#FF5B4C","#403AAE"}));
  // Swatches with "+" and "Remove": Gradient takes 4 extra colours (5 in
  // total), Co-extrusion 2 (3 in total); fewer allowed keeps the first ones.
  {
   const auto live_under=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text)for(auto*p=n->parent;p;p=p->parent)if(p==parent)return n.get();return static_cast<fake::Node*>(nullptr);};
   const auto extra_swatches=[&](){unsigned count=0;for(const auto&n:fake::nodes)if(n->live&&n->w==56&&n->h==48&&n->y==268&&n->children.empty())for(auto*p=n->parent;p;p=p->parent)if(p==parent){++count;break;}return count;};
   std::vector<std::string> sent;editor.action=[&](const std::string&id){sent.push_back(id);};
   assert(extra_swatches()==2&&live_under("+")&&live_under("Remove"));
   assert(live_under("+")->parent->h>=48&&live_under("Remove")->parent->h>=48);
   fake::send(live_under("+")->parent,7);assert(sent.back()=="extra-colour:2"); // Opens the picker for a third.
   editor.additional_colour_draft(source,2,"#111111");editor.additional_colour_draft(source,3,"#222222");
   editor.update(current,head,670,340);
   assert(editor.draft_identity()["additional_colors"].size()==4&&extra_swatches()==4&&!live_under("+"));
   editor.additional_colour_draft(source,4,"#333333");assert(editor.draft_identity()["additional_colors"].size()==4); // 5 in total at most.
   fake::send(live_under("Remove")->parent,7);editor.update(current,head,670,340);
   assert(editor.draft_identity()["additional_colors"]==Json::array({"#FF5B4C","#403AAE","#111111"}));
   select(2);
   assert(editor.draft_identity()["additional_colors"]==Json::array({"#FF5B4C","#403AAE"})&&extra_swatches()==2&&!live_under("+"));
   const auto bands=filament_appearance_tiles(editor.draft_identity(),83,83);assert(bands.size()==3);
   select(1);assert(editor.draft_identity()["additional_colors"].size()==2); // Trimmed, not restored.
   select(0);
   assert(editor.draft_identity()["additional_colors"].empty()&&extra_swatches()==0&&!live_under("+"));
   select(0);
  }
  assert(editor.identity_ready()&&editor.draft_identity()["additional_colors"].empty());
  // A saved gradient spool: changing only its extra colours (adding one, or
  // Remove) is an unsaved change, so SAVE is offered and the notice shows.
  for(const bool removing:{false,true}){
   StockAceFilaments saved_editor;auto*host=fake::make(fake::screen);
   auto spool=current;auto saved=external;
   saved["identity"]={{"brand","Generic"},{"material","PLA"},{"color","#ff0000"},{"appearance","gradient"},
    {"additional_colors",removing?Json::array({"#00ff00","#0000ff"}):Json::array({"#00ff00"})}};
   spool["sources"]=Json::array({saved});
   saved_editor.mount(host);saved_editor.update(spool,head,670,340);
   assert(saved_editor.open_head_identity(head));saved_editor.update(spool,head,670,340);
   assert(!saved_editor.identity_ready());
   const auto shown=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text.find(text)!=std::string::npos)for(auto*p=n->parent;p;p=p->parent)if(p==host)return true;return false;};
   assert(!shown("Unsaved changes"));
   if(removing){
    fake::Node*remove=nullptr;for(const auto&n:fake::nodes)if(n->live&&n->text=="Remove")for(auto*p=n->parent;p;p=p->parent)if(p==host)remove=n.get();
    assert(remove);fake::send(remove->parent,7);
   }else saved_editor.additional_colour_draft(source,1,"#0000ff");
   saved_editor.update(spool,head,670,340);
   assert(saved_editor.identity_ready()&&shown("Unsaved changes"));
   assert(saved_editor.draft_identity()["additional_colors"]==(removing?Json::array({"#00ff00"}):Json::array({"#00ff00","#0000ff"})));
   fake::del(host);
  }
  fake::del(parent);
 }
 ace_view.colour_saved(data,saved_source);ace_view.update(data,"h0",670,340);
 auto notice_visible=[&](const std::string&text){for(auto*node:pane->children)if(node->live&&node->text==text)return true;return false;};
 assert(!ace_view.modal_active()&&!notice_visible("Filament settings saved."));
 reopen_slot_editor();
 auto remote_changed=data;remote_changed["identity_revision"]="new-remote-identity";
 ace_view.update(remote_changed,"h0",670,340);
 assert(!notice_visible("Filament settings saved."));
 for(auto&source:remote_changed["sources"])if(source.value("id","")==saved_source.value("id","")){
  source["identity"]["material"]="ABS";
  if(source.contains("last_used_identity"))source["last_used_identity"]["material"]="ABS";
 }
 // A change made elsewhere does not lock the editor or ask to reopen it.
 ace_view.update(remote_changed,"h0",670,340);
 assert(!ace_view.identity_ready());
 assert(!notice_visible("Filament settings changed. Go back and reopen."));
 assert(!notice_visible("Filament settings saved."));
 ace_view.update(data,"h0",670,340);

 for(auto*node:pane->children)if(node->options.find("PLA\nPETG")==0)material_entry=node;
 fake::send(material_entry,31);material_entry->selected=1;fake::send(material_entry,28);ace_view.update(data,"h0",670,340);
 assert(ace_view.identity_ready()&&notice_visible("Unsaved changes\nBack discards unsaved changes.")&&!notice_visible("Filament settings saved."));
 for(auto*node:pane->children)if(node->options.find("PLA\nPETG")==0)material_entry=node;
 fake::send(material_entry,31);material_entry->selected=0;fake::send(material_entry,28);ace_view.update(data,"h0",670,340);
 assert(!ace_view.identity_ready()&&!notice_visible("Unsaved changes\nBack discards unsaved changes.")&&!notice_visible("Filament settings saved."));
 ace_view.colour_result(editing_id,"Refused. Reopen Colour to review and try again.");ace_view.update(data,"h0",670,340);
 bool save_disabled=false;
 for(const auto&node:fake::nodes)if(node->live&&node->text=="SAVE"&&node->parent->parent==pane)save_disabled=(node->parent->state&128)!=0;
 assert(save_disabled);
 // The Back action remains available after a refused save.
 for(const auto&node:fake::nodes)if(node->live&&node->text=="BACK"&&node->parent->parent==pane)source_back=node->parent;
 fake::send(source_back,7);
 // If rebuilding the overview fails, the same status snapshot must retry.
 // Otherwise the cached layout freezes the half-built pane indefinitely.
 fake::fail_binding=true;bool overview_failed=false;
 try{ace_view.update(data,"h0",670,340);}catch(const std::runtime_error&){overview_failed=true;}
 fake::fail_binding=false;assert(overview_failed);
 ace_view.update(data,"h0",670,340);
 for(const auto&node:fake::nodes)if(node->live&&node->text=="Slot 1"&&node->parent->parent->parent==pane){slot_card=node->parent;break;}
 unsigned visible_slots=0,dimmed_slots=0;
 for(const auto&node:fake::nodes)if(node->live&&node->text.compare(0,5,"Slot ")==0&&node->parent->parent->parent==pane){++visible_slots;if(node->parent->opacity==100)++dimmed_slots;}
 assert(visible_slots==8&&dimmed_slots==3);
 // A slot openACE holds at the hub shows only its head; an unassigned slot
 // has no head path: the struck ring instead of a circled number. No tile
 // says "at hub", "Head N" or "Detached".
 {
  auto hubbed=data;for(auto&source:hubbed["sources"])if(source.value("kind","")=="ace")source["at_hub"]=true;
  ace_view.update(hubbed,"h0",670,340);
  auto card_text=[&](const std::string&text){for(const auto&node:fake::nodes)if(node->live&&node->text==text)return true;return false;};
  unsigned assigned=0,unassigned=0;
  for(const auto&source:hubbed["sources"])if(source.value("kind","")=="ace"){
   const auto h=source.value("head","");
   if(h.size()==2&&h[0]=='h'){++assigned;assert(fake::head_icon(pane,h[1]-'0'));}else ++unassigned;
  }
  assert(assigned>0);if(unassigned)assert(fake::head_icon(pane,-1));
  assert(fake::head_words(pane)==0);
  for(const auto&node:fake::nodes)assert(!node->live||node->text.find("at hub")==std::string::npos);
  assert(ace_slot_target("Head 4",true)=="Head 4"&&ace_slot_target("",false)=="Detached");
  ace_view.update(data,"h0",670,340);
  for(const auto&node:fake::nodes)assert(!node->live||node->text.find("at hub")==std::string::npos);
  for(const auto&source:data["sources"])if(source.value("kind","")=="ace"){const auto h=source.value("head","");if(h.size()==2&&h[0]=='h')assert(fake::head_icon(pane,h[1]-'0')&&!card_text(head_label(h)));}
  for(const auto&node:fake::nodes)if(node->live&&node->text=="Slot 1"&&node->parent->parent->parent==pane){slot_card=node->parent;break;}
 }
 fake::send(slot_card,7);
 assert(!(retired_menu_address->flags&1));
 ace_view.discard_drafts();ace_view.update(data,"h0",670,340);
 fake::del(retired_menu_address);


 ace_action.clear();ace_page->flags|=1;fake::send(slot_card,7);assert(ace_action.empty());ace_page->flags&=~1U;
 // A stale status update keeps the overview where the person left it.
 const int scroll_before_stale=pane->scroll;
 auto stale_ace=data;stale_ace["fresh"]=false;ace_view.update(stale_ace,"h1",670,340);assert(pane->scroll==scroll_before_stale);
 for(const auto&node:fake::nodes)if(node->live&&node->text=="Slot 1"&&node->parent->parent->parent==pane){slot_card=node->parent;break;}
 fake::send(slot_card,7);assert(ace_action.empty());
 auto discovered=data;discovered["capabilities"]["adopt"]=true;discovered["candidates"]=Json::array({{{"id","candidate-a"},{"name","New ACE"},{"device_label","USB A"}},{{"id","candidate-b"},{"name","New ACE"},{"device_label","USB B"},{"logical_name","ace-new"},{"context","observed-b"}}});
 ace_view.update(discovered,"h0",670,340);bool candidate_a=false,candidate_b=false;
 for(const auto&node:fake::nodes)if(node->live&&node->parent&&node->parent->parent==pane){
  if(node->text=="Adopt New ACE - USB A")candidate_a=true;
  if(node->text=="Adopt New ACE - USB B"){candidate_b=true;fake::send(node->parent,7);}
 }
 assert(candidate_a&&candidate_b&&ace_action.empty());
 // Unit details reuse this stock pane; quick/custom changes are local previews.
 auto ace_tap=[&](const std::string&text){
  auto*popup=ace_content->children.back();
  auto*scope=popup!=pane&&(text=="Confirm"||text=="Cancel")?popup:pane;
  for(const auto&node:fake::nodes)if(node->live&&node->text==text&&node->parent)
   for(auto*p=node->parent;p;p=p->parent)if(p==scope){fake::send(node->parent,7);return;}
  throw std::runtime_error("Missing ACE control: "+text);
 };
 unsigned adoption_submits=0;
 ace_view.adopt=[&](const Json&candidate,const Json&context){++adoption_submits;assert(candidate["logical_name"]=="ace-new"&&context["session"]==data["session"]);return Receipt{"adopt-ticket","pending","Waiting for readback"};};
 ace_view.update(discovered,"h0",670,340);ace_tap("ADOPT");ace_tap("ADOPT");assert(adoption_submits==1);
 auto ack=discovered;ack["receipts"]={{"adopt-ticket",{{"owner","openace"},{"session",data["session"]},{"action","adopt"},{"state","complete"},{"message","Registered"}}}};
 ace_view.update(ack,"h0",670,340);assert(ace_view.adoption_operation()["state"]=="pending");
 auto uncertain=ack;uncertain["receipts"]["adopt-ticket"]["state"]="unknown";
 ace_view.update(uncertain,"h0",670,340);ace_tap("BACK");ace_view.update(uncertain,"h0",670,340);
 assert(ace_view.adoption_operation()["state"]=="unknown"&&ace_view.adoption_unresolved());
 ace_tap("Adopt New ACE - USB B");assert(adoption_submits==1);
 // Removing openACE hides all ACE-only controls even if the last unit and
 // discovery rows are cached. Keep the unresolved receipt; never resend it.
 ace_tap("ACE registration: unknown - View");ace_view.update(uncertain,"h0",670,340);
 auto standalone_after_ace=uncertain;standalone_after_ace["owner"]="standalone";
 ace_view.update(standalone_after_ace,"h0",670,340);
 assert(!ace_view.modal_active()&&!ace_view.adoption_unresolved());
 assert(ace_view.adoption_operation()["state"]=="unknown");
 for(const auto&node:fake::nodes)if(node->live&&node->parent){
  bool in_pane=false;for(auto*p=node->parent;p;p=p->parent)if(p==pane)in_pane=true;
  if(in_pane)assert(node->text!="Edit unit"&&node->text!="Dryer ?"&&node->text.compare(0,6,"Adopt ")!=0&&node->text.compare(0,17,"ACE registration:")!=0);
 }
 ace_view.update(uncertain,"h0",670,340);assert(adoption_submits==1&&ace_view.adoption_unresolved());
 // Runtime also observes hidden ACE views; blockers must follow that fresh
 // ownership evidence even when no ACE rendering occurs in standalone mode.
 ace_view.observe_adoption(standalone_after_ace);assert(!ace_view.adoption_unresolved());
 ace_view.observe_adoption(uncertain);assert(ace_view.adoption_unresolved());
 auto unconfirmed_removal=standalone_after_ace;unconfirmed_removal["fresh"]=false;
 ace_view.observe_adoption(unconfirmed_removal);assert(ace_view.adoption_unresolved());
 // Closing an overlay returns to where the overview was scrolled.
 int overview_scroll=pane->scroll;
 ace_tap("ACE registration: unknown - View");ace_view.update(uncertain,"h0",670,340);
 ack["units"].push_back({{"id","ace-new"},{"name","New ACE"},{"connected",true},{"assignments",Json::object()}});
 {
  const Json candidate={{"device","device-a"},{"claimed_by",nullptr},{"usb_serial","serial-a"},{"slots",4}};
  Json context={{"fresh",true},{"owner","openace"},{"session","ace"},{"revision","review"},
   {"ace_session",42},{"ace_config_revision",7},{"job",{{"state","idle"}}},
   {"capabilities",{{"adopt_atomic",true}}},{"openace_editor_revision",3},
   {"openace_editor",{{"candidates",Json::array({candidate})},{"heads",{{"h2",Json::object()}}}}},
   {"candidates",Json::array({{{"id","device-a"},{"usb_serial","serial-a"},{"slots",4}}})}};
  AceAdoption draft;
  assert(draft.begin(context,"device-a")&&draft.atomic()&&draft.can_confirm(context));
  assert(draft.settings()["slots"][0]["head"].is_null());
  assert(!draft.assign_head(context,0,"h1")&&draft.assign_head(context,0,"h2"));
  assert(draft.set_name(context,"Dry box"));
  const Json edit={{"backend_session",42},{"config_revision",7},{"adopt",draft.settings()}};
  const Json request={{"id","adopt-1"},{"session","helper"},{"edit",edit}};
  context["tool_map_operation"]={{"id","adopt-1"},{"session","helper"},{"request",edit},{"state","complete"},
   {"unit","ace3"},{"config_revision",8}};
  context["units"]=Json::array({{{"id","ace3"}}});
  assert(AceAdoption::atomic_readback(context,request).is_null());
  context["ace_config_revision"]=8;
  assert(AceAdoption::atomic_readback(context,request)["unit"]=="ace3");
  context["ace_session"]=43;
  assert(AceAdoption::atomic_readback(context,request).is_null());
  auto*host=fake::make(fake::screen);host->w=670;host->h=340;
  StockAceFilaments editor;editor.mount(host);
  context.erase("tool_map_operation");context["ace_session"]=42;
  context["candidates"][0]["name"]="ACE C";context["candidates"][0]["unit_letter"]="C";
  for(const auto*head:{"h0","h1","h3"})context["openace_editor"]["heads"][head]=Json::object();
  context["units"]=Json::array({{{"id","ace0"},{"name","ACE A"},{"connected",true}}});
  unsigned sends=0;
  editor.adopt_configured=[&](const AceAdoption&pending){
   ++sends;assert(pending.settings()["name"]=="Second unit");
   for(const auto&slot:pending.settings()["slots"])assert(slot["head"]=="h2");
   return std::make_pair(Receipt{"atomic-ticket","pending","Waiting for unit"},request);
  };
  auto find=[&](const std::string&text){
   for(const auto&node:fake::nodes)if(node->live&&node->text==text)
    for(auto*p=node->parent;p;p=p->parent)if(p==host)return node->parent;
   return static_cast<fake::Node*>(nullptr);
  };
  const auto tap=[&](const std::string&text){auto*node=find(text);assert(node);fake::send(node,7);};
  editor.update(context,"h2",670,340);
  tap("Adopt ACE C");editor.update(context,"h2",670,340);
  assert(find("C1")&&find("C4")&&editor.adoption_name("Second unit"));
  editor.update(context,"h2",670,340);tap("CANCEL");
  editor.update(context,"h2",670,340);assert(sends==0&&find("Adopt ACE C"));
  tap("Adopt ACE C");editor.update(context,"h2",670,340);
  tap("Auto-distribute");editor.update(context,"h2",670,340);
  assert(editor.adoption_draft().settings()["slots"][3]["head"]=="h3");
  fake::Node*bulk=nullptr;
  for(const auto&node:fake::nodes)if(node->live&&node->options.find("All slots to one head")==0)
   for(auto*p=node->parent;p;p=p->parent)if(p==host)bulk=node.get();
  assert(bulk);
  fake::send(bulk,31);bulk->selected=3;fake::send(bulk,28);
  editor.update(context,"h2",670,340);
  assert(editor.adoption_name("Second unit"));editor.update(context,"h2",670,340);tap("ADOPT");
  assert(sends==1);
  context["units"].push_back({{"id","ace3"},{"label","C"},{"connected",false}});
  // openACE int-11 wording when the port is still being identified.
  const std::string detail="ACE C adopted (ace3): C1 -> Head 3, C2 -> Head 3, C3 -> Head 3, C4 -> Head 3; "
   "ACE C unavailable: waiting: another ACE is being identified on its USB connection";
  context["receipts"]["atomic-ticket"]={{"owner","openace"},{"session","ace"},{"action","adopt_atomic"},
   {"state","complete"},{"unit","ace3"},{"message",detail}};
  editor.update(context,"h2",670,340);
  assert(find("ACE C")&&find(detail)&&!find("ADOPT")&&!editor.unit_draft().is_object());
  context["units"].back()["connected"]=true;
  editor.update(context,"h2",670,340);
  assert(find("ACE C")&&!find(detail));
  fake::del(host);

 }
 auto removed_adopted=ack;removed_adopted["units"]=data["units"];
 ace_view.update(removed_adopted,"h0",670,340);assert(!ace_view.unit_draft().is_object());
 auto changed_adopted=ack;changed_adopted["session"]="another-session";
 ace_view.update(changed_adopted,"h0",670,340);assert(!ace_view.unit_draft().is_object());
 ace_view.update(ack,"h0",670,340);assert(ace_view.adoption_operation()["state"]=="complete");
 assert(ace_view.unit_draft().value("id","")=="ace-new"&&adoption_submits==1&&ace_action.empty());
 ace_tap("CANCEL");ace_view.update(data,"h0",670,340);assert(pane->scroll==overview_scroll);
 overview_scroll=pane->scroll;
 ace_action.clear();ace_tap("Dryer ?");ace_view.update(data,"h0",670,340);
 assert(ace_view.modal_active()&&pane->y==8);
 bool missing_humidity=false;
 for(auto*node:pane->children){if(node->text=="Humidity: -- %")missing_humidity=true;
  for(auto*caption:node->children)if(caption->text=="START"||caption->text=="STOP")assert(node->state&128);
 }
 assert(!missing_humidity&&ace_action.empty());
 {
  auto drying=data;const auto unit=data["units"][0]["id"].get<std::string>();
  drying["dryer_protocol"]=1;drying["dryer_session"]="dryer-helper";
  drying["dryers"]={{unit,{{"session",1},{"supported",true},{"connected",true},{"state","stop"},
   {"humidity_percent",41},{"temperature_c",28},{"remaining_minutes",0},
   {"limits",{{"minimum_c",15},{"maximum_c",65},{"maximum_minutes",1440}}}}}};
  Json dryer_receipt=Json::object();unsigned starts=0,stops=0;std::function<bool(int)>stale_input;
  ace_view.dryer_result=[&](const std::string&key){assert(key.empty()||key==unit);return key.empty()?Json::object():dryer_receipt;};
  ace_view.dryer_input=[&](bool temperature,int,std::function<bool(int)>commit){
   assert(!commit(temperature?66:25));assert(commit(temperature?45:24));stale_input=commit;};
  ace_view.dryer_submit=[&](const std::string&key,bool start,int temperature,int minutes){
   assert(key==unit);if(start){assert(temperature==45&&minutes==1440);++starts;}else ++stops;
   dryer_receipt={{"session","dryer-helper"},{"unit_session",1},{"action",start?"start":"stop"},{"result",{{"state","pending"},{"reason","Sending"}}}};return true;};
  ace_view.update(drying,"h0",670,340);ace_tap("START");assert(starts==0);
  ace_tap("Set target");ace_view.update(drying,"h0",670,340);
  ace_tap("Set hours");ace_view.update(drying,"h0",670,340);
  ace_tap("START");ace_view.update(drying,"h0",670,340);assert(starts==1);
  ace_tap("STOP");assert(starts==1&&stops==1);
  drying["dryers"][unit]["session"]=2;ace_view.update(drying,"h0",670,340);assert(!stale_input(60));
  assert(ace_view.dryer_temperature_==0&&ace_view.dryer_minutes_==0);
  dryer_receipt=Json::object();
  auto&dryer=drying["dryers"][unit];
  dryer["native_openace"]=true;
  dryer["policy"]={{"recommended","PLA"},{"choices",Json::array({
    {{"material","PLA"},{"effective",45},{"minutes",480}},
    {{"material","PVA"},{"effective",40},{"minutes",360}}
  })}};
  bool policy_started=false;
  ace_view.dryer_policy_submit=[&](const std::string&key,const std::string&material,int minutes){
   assert(key==unit&&material=="PVA"&&minutes==360);policy_started=true;return true;};
  ace_view.update(drying,"h0",670,340);
  ace_tap("PLA 45 C");ace_view.update(drying,"h0",670,340);
  ace_tap("PVA 40 C");ace_view.update(drying,"h0",670,340);
  fake::Node*start_button=nullptr;
  for(auto*node:pane->children)for(auto*caption:node->children)
   if(caption->text=="START")start_button=node;
  assert(start_button);
  fake::send(start_button,0);
  dryer["policy"]["choices"][1]["effective"]=39;
  ace_view.update(drying,"h0",670,340);
  assert(start_button->live);
  fake::send(start_button,7);
  assert(!policy_started);
  ace_tap("START");assert(policy_started&&starts==1);
  dryer["state"]="keeping";dryer["remaining_seconds"]=125;dryer["target_c"]=40;
  ace_view.update(drying,"h0",670,340);
  assert(std::any_of(pane->children.begin(),pane->children.end(),[](const fake::Node*node){
   return node->text=="02:05 left";}));
  assert(std::any_of(pane->children.begin(),pane->children.end(),[](const fake::Node*node){
   return node->text=="Temperature: 28 C / 40 C";}));
  ace_tap("CLOSE");ace_view.update(drying,"h0",670,340);
  ace_tap("41%  02:05");ace_view.update(drying,"h0",670,340);
  assert(ace_view.modal_active());
  // From one hour the countdown is h:mm; below it, mm:ss.
  assert(StockAceFilaments::dryer_countdown({{"remaining_seconds",3600}})=="1:00");
  assert(StockAceFilaments::dryer_countdown({{"remaining_seconds",7140}})=="1:59");
  assert(StockAceFilaments::dryer_countdown({{"remaining_seconds",3599}})=="59:59");
  dryer["remaining_seconds"]=7140;ace_view.update(drying,"h0",670,340);
  assert(std::any_of(pane->children.begin(),pane->children.end(),[](const fake::Node*node){
   return node->text=="1:59 left";}));
  ace_tap("CLOSE");ace_view.update(drying,"h0",670,340);
  ace_tap("41%  1:59");ace_view.update(drying,"h0",670,340);
  assert(ace_view.modal_active());
  dryer["remaining_seconds"]=3599;ace_view.update(drying,"h0",670,340);
  assert(std::any_of(pane->children.begin(),pane->children.end(),[](const fake::Node*node){
   return node->text=="59:59 left";}));
  ace_tap("CLOSE");ace_view.update(drying,"h0",670,340);
  ace_tap("41%  59:59");ace_view.update(drying,"h0",670,340);
  assert(ace_view.modal_active());
  ace_view.dryer_policy_submit={};
  ace_view.dryer_submit={};ace_view.dryer_input={};ace_view.dryer_result={};
 }
 auto dryer_stale=data;dryer_stale["fresh"]=false;ace_view.update(dryer_stale,"h0",670,340);
 ace_tap("CLOSE");ace_view.update(data,"h0",670,340);assert(!ace_view.modal_active()&&pane->scroll==overview_scroll);
 overview_scroll=pane->scroll;
 ace_action.clear();ace_tap("Edit unit");ace_view.update(data,"h0",670,340);
 const auto original_unit=ace_view.unit_draft();assert(original_unit.is_object());
 assert(ace_view.rename_draft("Left ACE"));assert(ace_view.unit_draft()["name"]=="Left ACE");
 assert(ace_view.rename_draft("")&&ace_view.unit_draft()["name"]=="");
 assert(ace_view.rename_draft("Left ACE"));
 assert(ace_view.unit_draft()["assignments"]==original_unit["assignments"]&&ace_action.empty());
 assert(!ace_view.rename_draft("   ")&&!ace_view.rename_draft("ACE\nRESET")&&!ace_view.rename_draft(std::string(65,'x')));
 auto renamed_elsewhere=data;for(auto&unit:renamed_elsewhere["units"])if(unit["id"]==original_unit["id"])unit["name"]="Elsewhere";
 ace_view.update(renamed_elsewhere,"h0",670,340);assert(!ace_view.rename_draft("Overwrite"));
 ace_view.update(data,"h0",670,340);
 assert(ace_view.rename_draft(original_unit.at("name").get<std::string>())); // Routing uses its own save.
 assert(pane->scroll==0);ace_tap("All slots to one head");ace_view.update(data,"h0",670,340);
 ace_tap("Head 2");ace_view.update(data,"h0",670,340);assert(ace_action.empty());
 // Each slot keeps the unit dialog and offers four physical heads and an explicit Unassigned option.
 auto slot_dropdown=[&](unsigned index){unsigned n=0;for(auto*node:pane->children)if(node->options=="Head 1\nHead 2\nHead 3\nHead 4\nUnassigned"){if(n++==index)return node;}return static_cast<fake::Node*>(nullptr);};
 auto*third_slot=slot_dropdown(2);assert(third_slot&&third_slot->selected==1&&third_slot->border_width==3);
 // The unit view is built from KeyedControls: head selectors and header actions.
 assert(third_slot->kind=="dropdown"&&third_slot->h==KeyedControls::head_dropdown_height&&third_slot->background_color==0xff693c2cU);
 for(const auto&node:fake::nodes)if(node->live&&node->text=="SAVE"&&node->parent->parent==pane)
  assert(node->parent->h==KeyedControls::header_action_height&&node->text_alignment==2&&node->font_address==lv::theme::font_action);
 fake::send(third_slot,31);third_slot->selected=2;fake::send(third_slot,28);ace_view.update(data,"h0",670,340);
 assert(slot_dropdown(2)->selected==2&&ace_view.modal_active()&&pane->y==8);
 assert(slot_dropdown(0)->selected==1); // other slots retain quick assignment
 fake::send(slot_dropdown(2),31);slot_dropdown(2)->selected=4;fake::send(slot_dropdown(2),28);ace_view.update(data,"h0",670,340);
 assert(slot_dropdown(2)->selected==4&&ace_action.empty()); // Unassigned stays a draft, never Head 1.
 ace_tap("SAVE");assert(ace_action.empty()); // route edits remain unavailable
 for(const auto&node:fake::nodes)
  assert(!(node->live&&node->text=="Remove"&&node->parent&&node->parent->parent==pane));
 {
  auto removal_data=data;
  removal_data["capabilities"]["remove_unit"]=true;
  ace_view.update(removal_data,"h0",670,340);
  ace_tap("Remove");ace_view.update(removal_data,"h0",670,340);
  assert(slot_dropdown(0)&&(pane->flags&16));
  assert(ace_content->children.back()!=pane); // Shared popup overlays the intact editor.
  auto changed_map=removal_data;changed_map["revision"]="new-map";
  ace_view.update(changed_map,"h0",670,340);
  ace_action.clear();ace_tap("Confirm");assert(ace_action=="remove-confirm");ace_action.clear();
  ace_tap("Remove");ace_tap("Cancel");assert(ace_action.empty());ace_view.update(data,"h0",670,340);
 }
 auto printing=data;printing["capabilities"]["remove_unit"]=true;
 printing["job"]["state"]="printing";ace_view.update(printing,"h0",670,340);
 ace_tap("Remove");assert(ace_action.empty());
 auto changed=data;changed["revision"]="changed";ace_view.update(changed,"h0",670,340);
 ace_tap("SAVE");assert(ace_action.empty());
 auto reassigned=data;
 for(const auto&source:data["sources"])if(source.value("slot",-1)==0&&source.value("unit","")==reassigned["units"][0]["id"])
  reassigned["units"][0]["assignments"][source.at("id").get<std::string>()]="h3";
 ace_view.update(reassigned,"h0",670,340);
 ace_tap("REFRESH");ace_view.update(reassigned,"h0",670,340);
 assert(ace_view.modal_active()&&slot_dropdown(0)->selected==3&&ace_action.empty());
 changed["fresh"]=false;ace_view.update(changed,"h0",670,340);ace_tap("CANCEL");ace_view.update(data,"h0",670,340);assert(pane->scroll==overview_scroll);
 ace_tap("Edit unit");ace_view.update(data,"h0",670,340);ace_tap("Auto-distribute");ace_view.update(data,"h0",670,340);
 assert(slot_dropdown(2)&&slot_dropdown(2)->selected==2);

 // Capability arrival enables the existing Save control without changing the
 // draft. Saving assignments and renaming are deliberately separate actions.
 fake::send(slot_dropdown(2),31);slot_dropdown(2)->selected=0;fake::send(slot_dropdown(2),28);
 ace_view.update(data,"h0",670,340);
 auto map_ready=data;map_ready["capabilities"]["save_assignments"]=true;
 map_ready["ace_session"]=100;map_ready["ace_config_revision"]=1;map_ready["tool_map_capacity"]=32;map_ready["tool_map_table"]=Json::object();
 int review_tool=0;for(const auto&unit:map_ready["units"])for(const auto&source:map_ready["sources"])if(source.value("kind","")=="ace"&&source.value("unit","")==unit.value("id","")){
  const auto head=unit.at("assignments").value(source.at("id").get<std::string>(),"");
  if(!head.empty())map_ready["tool_map_table"][std::to_string(review_tool++)]={{"head",head},{"unit",source.at("unit")},{"slot",source.at("slot")}};
 }
 ace_view.update(map_ready,"h0",670,340);
 assert(ace_view.reviewed_mapping().at("after").at("2").at("head")=="h0");
 bool tool_change_visible=false;for(auto*node:pane->children)if(node->text=="T2: Slot 3 / Head 3 to Slot 3 / Head 1")tool_change_visible=true;
 assert(!tool_change_visible&&slot_dropdown(2)->border_width==3);
 ace_tap("SAVE");assert(ace_action=="unit-save");ace_action.clear();
 assert(!ace_view.rename_draft("Another name"));
 auto map_stale=map_ready;map_stale["fresh"]=false;ace_view.update(map_stale,"h0",670,340);
 ace_tap("SAVE");assert(ace_action.empty());
 ace_view.update(map_ready,"h0",670,340);ace_tap("CANCEL");ace_view.update(map_ready,"h0",670,340);
 map_ready["tool_map_operation"]={{"state","unknown"},{"readback_allowed",true}};
 ace_view.update(map_ready,"h0",670,340);ace_tap("Refresh save result");assert(ace_action=="mapping-refresh");ace_action.clear();
 map_ready["tool_map_operation"]["readback_allowed"]=false;
 ace_view.update(map_ready,"h0",670,340);
 for(auto*node:pane->children)if(!(node->flags&1))for(auto*caption:node->children)assert(caption->text!="Refresh save result");
 assert(ace_action.empty());

 // The print preview's source chooser (SlotTrays): one tray per unit, and
 // one tap on a slot tile chooses its route and closes the chooser.
 Json picker_fixture;std::ifstream picker_input(argv[1]);picker_input>>picker_fixture;
 App picker_app(backend);picker_app.update(picker_fixture);picker_app.event("file:demo-file");picker_app.event("map:0");
 auto*chooser_content=fake::make(fake::screen);chooser_content->w=695;chooser_content->h=407;
 SlotTrays chooser;assert(chooser.mount(chooser_content));
 chooser.action=[&](const std::string&id){picker_app.event(id=="picker-close"?"close":id=="picker-back"?"source-picker-back":id);};
 const auto chooser_row=[&]{return picker_app.preview_state()["rows"][0];};
 const auto chooser_find=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->is_label&&n->text==text){for(auto*p=n->parent;p;p=p->parent)if(p==chooser_content)return n.get();}return static_cast<fake::Node*>(nullptr);};
 const auto chooser_render=[&](bool editable){chooser.update(picker_app.source_picker_state(),chooser_row(),695,407,editable);};
 chooser_render(true);assert(chooser_find("Choose filament")&&chooser_find("ACE 1")&&chooser_find("ACE 2"));
 fake::send(static_cast<fake::Node*>(chooser.tile_of("ace-1:0")),7);assert(!picker_app.source_picker_state()["picker_open"].get<bool>());
 assert(picker_app.preview_state()["rows"][0]["route"]["id"]=="route-0-0");
 auto alias=picker_fixture["routes"][0];alias["id"]="alias-route";alias["label"]="T9 - same slot";picker_fixture["routes"].push_back(alias);
 picker_app.update(picker_fixture);picker_app.event("map:0");chooser_render(true);
 // The row's current source has the accent ring.
 bool ringed=false;for(const auto&n:fake::nodes)if(n->live&&n->background_color==lv::theme::accent&&n->w==chooser.tile_width(695)+12)ringed=true;assert(ringed);
 fake::send(static_cast<fake::Node*>(chooser.tile_of("ace-1:0")),7);chooser_render(true);
 assert(picker_app.source_picker_state()["picker_route_source"]=="ace-1:0"&&chooser_find("Choose tool route"));
 fake::send(chooser_find("Back to slots")->parent,7);chooser_render(true);
 assert(picker_app.source_picker_state()["picker_route_source"]==""&&chooser_find("Choose filament"));
 fake::send(static_cast<fake::Node*>(chooser.tile_of("ace-1:0")),7);chooser_render(true);
 auto*alias_button=chooser_find("T9 - same slot");assert(alias_button&&alias_button->parent->h>=48);
 fake::send(alias_button->parent,7);assert(picker_app.preview_state()["rows"][0]["route"]["id"]=="alias-route");
 // Stale choices cannot change the mapping; CANCEL still closes.
 picker_app.event("map:0");picker_fixture["fresh"]=false;picker_app.update(picker_fixture);
 chooser_render(false);fake::send(static_cast<fake::Node*>(chooser.tile_of("ace-1:0")),7);
 assert(picker_app.preview_state()["rows"][0]["route"]["id"]=="alias-route");
 auto*chooser_cancel=chooser_find("CANCEL");assert(chooser_cancel&&chooser_cancel->parent->h>=48);
 fake::send(chooser_cancel->parent,7);assert(!picker_app.source_picker_state()["picker_open"].get<bool>());
 fake::del(chooser_content);chooser.clear();
 // Chooser tiles: the head the slot feeds (also at the hub); a detached slot
 // leaves the head line empty; a tap on an unusable tile shows one reason
 // line and chooses nothing.
 {
  Json pick={{"fresh",true},{"owner","openace"},{"picker_open",true},{"picker_row","0"},{"picker_editable",true},
   {"units",Json::array({{{"id","u"},{"label","A"},{"name",""},{"connected",true}}})},
   {"heads",Json::array({{{"id","h1"},{"loaded",{{"state","empty"}}}}})},
   {"sources",Json::array({
    {{"id","u:0"},{"kind","ace"},{"unit","u"},{"slot",0},{"label","A1"},{"head","h1"},{"at_hub",true},{"present",true},{"available",true},{"identity",{{"material","PLA"},{"color","#3060d0"}}}},
    {{"id","u:1"},{"kind","ace"},{"unit","u"},{"slot",1},{"label","A2"},{"head",""},{"present",true},{"available",true},{"identity",{{"material","PETG"},{"color","#202020"}}}},
    {{"id","u:2"},{"kind","ace"},{"unit","u"},{"slot",2},{"label","A3"},{"head",""},{"present",false},{"available",false},{"identity",{{"material","Unknown"}}}}})},
   {"picker_choices",{{"u:0",Json::array({{{"id","r0"},{"source","u:0"}}})},{"u:1",Json::array()},{"u:2",Json::array()}}}};
  const Json row={{"id","0"},{"sliced",{{"material","PLA"},{"color","#3060d0"}}},{"source",nullptr}};
  auto*content=fake::make(fake::screen);content->w=670;content->h=400;
  SlotTrays trays;assert(trays.mount(content));std::vector<std::string>chosen;trays.action=[&](const std::string&id){chosen.push_back(id);};
  const auto render=[&]{trays.update(pick,row,670,400,true);};trays.redraw=render;render();
  const auto texts=[&](const std::string&source){std::vector<std::string>out;for(auto*n:static_cast<fake::Node*>(trays.tile_of(source))->children)if(n->is_label)out.push_back(n->text);return out;};
  // Slot id and head icon on one line, material below; no head words.
  assert((texts("u:0")==std::vector<std::string>{"A1","PLA"}));
  assert((texts("u:1")==std::vector<std::string>{"A2","PETG"}));
  assert((texts("u:2")==std::vector<std::string>{"A3","/"}));
  {auto*t0=static_cast<fake::Node*>(trays.tile_of("u:0"));auto*icon=fake::head_icon(t0,1);auto*id=t0->children[0];
   assert(icon&&icon->w==35&&icon->y<id->y+id->h&&id->y<icon->y+icon->h&&icon->x>=id->x+id->w&&icon->x+icon->w<=t0->w);}
  assert(fake::head_icon(static_cast<fake::Node*>(trays.tile_of("u:1")),-1)&&fake::head_icon(static_cast<fake::Node*>(trays.tile_of("u:2")),-1));
  assert(fake::head_words(content)==0);
  for(auto*tile:{trays.tile_of("u:0"),trays.tile_of("u:1")})assert(static_cast<fake::Node*>(tile)->h>=48&&static_cast<fake::Node*>(tile)->w>=48);
  const auto reason=[&]{for(const auto&n:fake::nodes)if(n->live&&n->is_label&&n->y==SlotTrays::reason_y&&n->parent->parent==content)return n->text;return std::string("?");};
  assert(reason().empty());
  fake::send(static_cast<fake::Node*>(trays.tile_of("u:2")),7);assert(reason()=="A3 is empty."&&chosen.empty());
  fake::send(static_cast<fake::Node*>(trays.tile_of("u:1")),7);assert(reason()=="A2 is not available for this filament."&&chosen.empty());
  fake::send(static_cast<fake::Node*>(trays.tile_of("u:0")),7);assert((chosen==std::vector<std::string>{"choose:r0"}));
  fake::del(content);trays.clear();
 }
 // Filament tab trays: tiles, footer row (dryer countdown, Edit unit), the
 // slot menu as one row over the tiles, Remove under an unidentified unit.
 {
  Json trays={{"fresh",true},{"owner","openace"},{"session","s"},{"capabilities",{{"remove_unit",true}}},
   {"units",Json::array({{{"id","u"},{"label","A"},{"name",""},{"connected",true}},{{"id","v"},{"label","B"},{"name",""},{"connected",true},{"unidentified",true}}})},
   {"heads",Json::array({{{"id","h0"},{"loaded",{{"state","empty"}}}},{{"id","h1"},{"loaded",{{"state","empty"}}}}})},
   {"sources",Json::array()},{"dryers",{{"u",{{"state","keeping"},{"humidity_percent",45},{"remaining_seconds",4800}}}}}};
  for(int i=0;i<4;++i)trays["sources"].push_back({{"id","u:"+std::to_string(i)},{"kind","ace"},{"unit","u"},{"slot",i},{"label","A"+std::to_string(i+1)},
   {"head",i==0?"h0":i==1?"h1":""},{"at_hub",i==1},{"present",i!=3},{"available",true},{"identity",{{"brand","Generic"},{"material","PLA"},{"color","#3060d0"}}}});
  auto*parent=fake::make(fake::screen);StockAceFilaments tray_view;
  tray_view.mount(parent);tray_view.update(trays,"",670,340);
  const auto label=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->is_label&&n->text==text&&!(n->parent->flags&1)){for(auto*p=n->parent;p;p=p->parent)if(p==parent)return n.get();}return static_cast<fake::Node*>(nullptr);};
  assert(label("Generic PLA")&&!label("at hub")&&label("Empty")&&label("ACE A")&&fake::head_words(parent)==0);
  // Top line: slot id left, head icon right on the same row (the struck
  // ring without a head); brand and material below; nothing about the hub.
  const auto tile_of=[&](const std::string&slot){return label(slot)->parent;};
  const auto in_tile=[&](fake::Node*tile,const std::string&text){for(auto*n:tile->children)if(n->is_label&&n->text==text)return n;return static_cast<fake::Node*>(nullptr);};
  {auto*t=tile_of("A2");auto*id=in_tile(t,"A2");auto*head=fake::head_icon(t,1);auto*detail=in_tile(t,"Generic PLA");
   assert(id&&head&&detail&&head->parent==t&&head->w==35&&head->h==35);
   assert(head->y<id->y+id->h&&id->y<head->y+head->h&&head->x+head->w==t->w-8);
   assert(detail->y>=head->y+head->h&&detail->y+detail->h<=t->h);}
  {auto*t=tile_of("A3");auto*head=fake::head_icon(t,-1);assert(head&&head->parent==t&&head->x+head->w==t->w-8&&!fake::head_icon(t,0));}
  {auto*t=tile_of("A1");assert(fake::head_icon(t,0)&&!fake::head_icon(t,1)&&!fake::head_icon(t,-1));}
  auto*dryer=label("45%  1:20");assert(dryer&&dryer->parent->h==48);
  bool orange=false;for(auto*n:dryer->parent->children)if(n->background_color==0xffffa52bU)orange=true;assert(orange);
  auto*edit_unit=label("Edit unit");assert(edit_unit&&edit_unit->parent->h==48&&edit_unit->parent->y==dryer->parent->y);
  auto*tile=label("A1")->parent;assert(tile->h==FilamentTrays::tile_h&&tile->parent->h==FilamentTrays::unit_h);
  auto*remove=label("Remove");assert(remove&&remove->parent->h==48&&remove->parent->y>=tile->parent->y+FilamentTrays::unit_h);
  fake::send(tile,7);tray_view.update(trays,"",670,340);
  auto*edit=label("Edit");auto*cancel=label("Cancel");
  assert(edit&&cancel&&edit->parent->h==48&&edit->parent->y==cancel->parent->y&&edit->parent->parent==cancel->parent->parent);
  assert(edit->parent->parent->parent==tile->parent&&edit->parent->parent->w==FilamentTrays::tray_w(670)-2*FilamentTrays::pad);
  // Units with no letter and no name (or the id as name): trays and the
  // chooser name them by position, never by id.
  {
   auto plain=trays;plain["units"]=Json::array({{{"id","ace0"},{"name",""},{"connected",true}},{{"id","ace1"},{"name","ace1"},{"connected",true}}});
   for(auto&src:plain["sources"]){src["unit"]="ace0";src["id"]="ace0:"+std::to_string(src.value("slot",0));src.erase("label");}
   tray_view.update(plain,"",670,340);
   assert(label("ACE 1"));
   auto*chooser_parent=fake::make(fake::screen);SlotTrays chooser_trays;chooser_trays.mount(chooser_parent);
   chooser_trays.update(plain,Json{{"id","0"},{"sliced",{{"material","PLA"},{"color","#ffffff"}}}},670,400,true);
   bool named=false;
   for(const auto&n:fake::nodes){if(!n->live||!n->is_label)continue;
    bool under=false;for(auto*p=n.get();p;p=p->parent)if(p==parent||p==chooser_parent)under=true;
    if(!under)continue;
    for(char d='0';d<='9';++d)assert(n->text.find(std::string("ace")+d)==std::string::npos);
    if(n->text=="ACE 2")named=true;}
   assert(named);
   fake::del(chooser_parent);chooser_trays.clear();
  }
  fake::del(parent);
 }
 fake::del(ace_page);ace_view.update(data,"h0",670,340);


 {
  StockPrintPreparation preparation;
  unsigned preparation_stops=0;preparation.stop=[&]{++preparation_stops;};
  Json data={{"owner","standalone"},{"fresh",true},{"print_preparation",{{"active",true},{"id","job1"},{"phase","homing"},
   {"steps",Json::array({{{"phase","preheat"},{"label","Preheat probe nozzle"}},{{"phase","homing"},{"label","Home printer"}}})}}}};
  auto find_preparation=[&](const std::string&text){for(auto it=fake::nodes.rbegin();it!=fake::nodes.rend();++it){const auto&n=*it;if(n->live&&n->text==text&&!(n->flags&1))return n.get();}return static_cast<fake::Node*>(nullptr);};
  preparation.navigation("main_page");preparation.update(data);
  auto*step=find_preparation("1. Prepare printer");assert(step&&step->text_color==0xffff6600U);
  auto*close=find_preparation("CLOSE");assert(close);
  auto*stop=find_preparation("STOP");assert(stop);
  auto*title=find_preparation("Preparing print");assert(title);
  auto*panel=title->parent;auto*overlay=close->parent->parent;
  assert(panel->parent==overlay&&panel->y==0&&title->y==0&&close->parent->y==0);
  // The overlay is a bare PageShell on the tab pane: card background, the
  // progress panel and the two actions only.
  assert(overlay->background_color==lv::theme::card&&overlay->background_opacity==255&&overlay->children.size()==3);
  assert(panel->x+title->x+title->w<=stop->parent->x);
  assert(stop->parent->x+stop->parent->w<=close->parent->x);
  // STOP and CLOSE come from the shared ActionBar: 128x48, CLOSE rightmost.
  assert(stop->parent->w==ActionBar::default_width&&stop->parent->h==ActionBar::default_height&&close->parent->w==ActionBar::default_width&&close->parent->h==ActionBar::default_height);
  assert(stop->parent->x+ActionBar::default_width+ActionBar::gap==close->parent->x);
  unsigned titles=0;for(const auto&n:fake::nodes)if(n->live&&n->text=="Preparing print"&&!(n->flags&1))++titles;
  assert(titles==1);
  preparation.update(data);assert(find_preparation("Preparing print")==title);
  fake::send(close->parent,7);
  assert(!step->live);preparation.update(data);assert(!find_preparation("1. Prepare printer"));
  data["print_preparation"]["id"]="job2";preparation.update(data);assert(find_preparation("1. Prepare printer"));
  fake::send(find_preparation("STOP")->parent,7);assert(preparation_stops==1);
  preparation.update(data);assert(!find_preparation("1. Prepare printer"));
  data["print_preparation"]["id"]="job3";preparation.update(data);
  preparation.navigation("setting_page");assert(!find_preparation("1. Prepare printer"));
  preparation.navigation("main_page");preparation.update(data);assert(find_preparation("1. Prepare printer"));
  data["print_preparation"]["active"]=false;preparation.update(data);assert(!find_preparation("1. Prepare printer"));
  auto*card=fake::make(fake::screen);card->w=696;card->h=360;
  auto*stock_content=fake::make(card);auto*stock_hidden=fake::make(card);fake::flag(stock_hidden,1);
  data["print_preparation"]["id"]="job4";data["print_preparation"]["active"]=true;
  preparation.update(data,card);
  close=find_preparation("CLOSE");assert(close&&close->parent->parent->parent==card);
  assert(close->parent->parent->background_opacity==0&&(stock_content->flags&1));
  preparation.before_stock_visibility_update();
  assert(!(stock_content->flags&1)&&(stock_hidden->flags&1));
  fake::flag(stock_content,1);fake::unflag(stock_hidden,1);
  preparation.after_stock_visibility_update();
  assert((stock_content->flags&1)&&(stock_hidden->flags&1));
  fake::send(close->parent,7);
  assert(card->live&&(stock_content->flags&1)&&!(stock_hidden->flags&1));
  fake::del(card);
 }


 // openACE activity the screen did not start (console OPENACE_SELECT/UNLOAD,
 // a print's tool change), from the openace-status-v1 contract fixtures.
 {
  std::string root=argv[1];root=root.substr(0,root.find("client-preload/"));
  const auto fixture=[&](const char*name){std::ifstream in(root+"tests/fixtures/openace/"+name);Json value;in>>value;return value;};
  const auto running=fixture("openace_progress.running.json"),complete=fixture("openace_progress.complete.json"),retry=fixture("openace_progress.retry.json");
  auto status=[&](const Json&progress,const std::string&job){
   return Json{{"fresh",true},{"owner","openace"},{"session",progress.at("session")},{"job",{{"state",job}}},
    {"heads",Json::array({{{"id","h0"}},{{"id","h1"},{"loaded",{{"state","loaded"},{"source","ace0:3"}}},{"actual",180},{"target",220}}})},
    {"sources",Json::array({{{"id","ace0:1"},{"unit","ace0"},{"slot",1},{"label","A2"},{"kind","ace"}},{{"id","ace0:3"},{"unit","ace0"},{"slot",3},{"label","A4"},{"kind","ace"}}})},
    {"openace_progress",progress}};
  };
  const auto find=[](const std::string&text)->fake::Node*{for(const auto&n:fake::nodes)if(n->live&&n->text==text)return n.get();return nullptr;};
  const auto button=[&](const std::string&text){auto*n=find(text);return n?n->parent:nullptr;};
  // Model: kind and head give the title; a loaded head from another slot is a swap.
  auto data=status(running,"standby");
  const auto activity=openace_activity(data);
  assert(activity.value("id","")=="fil-1795-7"&&activity.at("result").is_null()&&activity.value("phase","")=="Feed filament");
  assert(openace_activity_title(data,activity)=="Swapping Head 2 to A2…");
  data["heads"][1].erase("loaded");assert(openace_activity_title(data,activity)=="Loading A2 into Head 2…");
  {auto unload=running;unload["operation"]["kind"]="unload";assert(openace_activity_title(data,openace_activity(status(unload,"standby")))=="Unloading Head 2…");}
  assert(openace_activity(status(retry,"standby")).value("phase","").find("attempt 2 of 5")!=std::string::npos);
  {auto step=retry;step["operation"]["message"]="Feeding B1 to Head 2";step["operation"]["step"]="feed";
   // Without the step_message feature the attempt count stays on the phase.
   assert(openace_activity(status(step,"standby")).value("phase","").find("attempt 2 of 5")!=std::string::npos);
   auto featured=status(step,"standby");featured["openace_step_message"]=true;
   const auto shown=openace_activity(featured);
   assert(shown.value("phase","")=="Feeding B1 to Head 2"&&shown.value("message","")=="Feeding B1 to Head 2");}
  {auto other=data;other["openace_progress"]["session"]="other";assert(openace_activity(other).is_null());}
  {auto own=running;own["operation"]["origin"]="runout_auto_load";assert(openace_activity(status(own,"printing")).is_null());}
  {auto resume=running;resume["operation"]["kind"]="resume";assert(openace_activity(status(resume,"paused")).is_null());}

  // Idle printer, no screen request: the full progress view opens and STOP
  // sends the openACE stop for that operation id.
  std::vector<std::pair<std::string,bool>>stops;
  OpenAceActivity view;view.stop=[&](const std::string&id,bool now){stops.push_back({id,now});return true;};
  view.update(data,true,"");
  assert(view.active()&&!view.banner()&&find("Loading A2 into Head 2…")&&button("STOP"));
  assert(find("4. Feed filament"));
  // A swap advances through its phases: each step is shown as it runs.
  {
   OpenAceActivity swap;auto progress=running;progress["operation"]["id"]="swap-1";
   const char*keys[]={"position","heat","unload","feed","capture","purge"};
   for(int active=0;active<6;++active){
    for(int i=0;i<6;++i)progress["operation"]["phases"][i]["state"]=i<active?"done":i==active?"active":"pending";
    auto live=status(progress,"standby");
    swap.update(live,true,"");
    const std::string label=std::to_string(active+1)+". ";
    fake::Node*row=nullptr;for(const auto&n:fake::nodes)if(n->live&&n->text.compare(0,label.size(),label)==0&&n->text_color==0xffff6600U)row=n.get();
    if(!row){std::cerr<<"swap step "<<keys[active]<<" not shown running\n";for(const auto&n:fake::nodes)if(n->live&&n->text.size()>2&&n->text[1]=='.')std::cerr<<n->text<<" "<<std::hex<<n->text_color<<std::dec<<"\n";}
    assert(row);
   }
   progress["operation"]["result"]="complete";swap.update(status(progress,"standby"),true,"");assert(!swap.active());
  }
  fake::send(button("STOP"),7);
  assert(stops.size()==1&&stops[0].first=="fil-1795-7"&&!stops[0].second);
  assert(find("STOPPING")&&(button("STOPPING")->state&128));
  fake::send(button("STOPPING"),7);assert(stops.size()==1); // Not offered again.
  // A held stop (pull-back first) offers STOP NOW, which stops at once.
  auto held=running;held["operation"]["stopping"]=true;data=status(held,"standby");data["heads"][1].erase("loaded");
  view.update(data,true,"");assert(find("STOP NOW")&&find("Stopping after the pull-back")&&!find("Stopping after the tip"));
  // During tip shaping openACE finishes the tip first (status contract, Stop row).
  {auto tip=held;tip["operation"]["step"]="tip_shape";auto d=status(tip,"standby");d["heads"][1].erase("loaded");
   view.update(d,true,"");assert(find("STOP NOW")&&find("Stopping after the tip")&&!find("Stopping after the pull-back"));
   assert(openace_held_stop_text("tip_shape")=="Stopping after the tip"&&openace_held_stop_text("pull_back")=="Stopping after the pull-back"&&openace_held_stop_text("")=="Stopping after the pull-back");
   view.update(data,true,"");}
  fake::send(button("STOP NOW"),7);assert(stops.size()==2&&stops[1].first=="fil-1795-7"&&stops[1].second);
  // Ended by the stop: the result message stays until DONE.
  auto stopped=running;stopped["operation"]["result"]="stopped";stopped["operation"]["message"]="Stopped from the printer screen.";
  data=status(stopped,"standby");data["heads"][1].erase("loaded");
  view.update(data,true,"");assert(view.active()&&find("Stopped from the printer screen.")&&button("DONE"));
  assert(find("Loading A2 into Head 2")&&!find("Loading A2 into Head 2…")); // Finished: no ellipsis.
  fake::send(button("DONE"),7);assert(!view.active());
  view.update(data,true,"");assert(!view.active()); // The finished row does not reopen it.

  // A successful end closes silently; a finished row never opens a view.
  view.update(status(complete,"standby"),true,"");assert(!view.active());
  auto next=complete;next["operation"]["id"]="oa-268000-3";next["operation"]["result"]=nullptr;
  view.update(status(next,"standby"),true,"");assert(view.active());
  view.update(status(complete,"standby"),true,"");assert(!view.active()); // New id finished: closed.
  view.update(status(next,"standby"),true,"");assert(view.active());
  next["operation"]["result"]="complete";view.update(status(next,"standby"),true,"");
  assert(!view.active()&&!find("DONE"));
  // A failure shows openACE's message.
  auto failed=running;failed["operation"]["id"]="fil-9";
  view.update(status(failed,"standby"),true,"");assert(view.active());
  failed["operation"]["result"]="failed";failed["operation"]["message"]="Filament did not reach Head 2.";
  view.update(status(failed,"standby"),true,"");assert(find("Filament did not reach Head 2.")&&button("DONE"));
  fake::send(button("DONE"),7);assert(!view.active());

  // A screen dialog already tracking the same operation: no second view.
  view.update(status(running,"standby"),true,"fil-1795-7");assert(!view.active());

  // During a print: a compact card on the print page, not covering it.
  auto change=running;change["operation"]["id"]="oa-268000-4";
  view.update(status(change,"printing"),true,"");assert(!view.active()); // Not on the print page.
  view.navigation("main_page");view.update(status(change,"printing"),true,"");
  assert(view.banner()&&find("Swapping Head 2 to A2…")&&find("Feed filament")&&button("STOP"));
  auto*card=button("STOP")->parent;assert(card->parent==fake::screen&&card->x==116&&card->y==172&&card->w==248&&card->h==198);
  assert(button("STOP")->h>=48);
  // The card is a FormPage: the title and phase are wrapping notes, STOP its one action.
  {auto*stop=button("STOP"),*title=find("Swapping Head 2 to A2…"),*phase=find("Feed filament");
   assert(stop->x==10&&stop->y==142&&stop->w==228&&stop->h==48&&find("STOP")->font_address==MyriadPro_Bold_20);
   assert(title->parent==card&&title->x==10&&title->y==8&&title->w==228&&title->label_long_mode==0&&title->text_color==0xfff4ba67U&&title->font_address==MyriadPro_Regular_16);
   assert(phase->parent==card&&phase->x==10&&phase->y==58&&phase->w==228&&phase->text_color==lv::theme::text);
   assert(card->children.size()==3&&card->children[0]==title&&card->children[1]==phase&&card->children[2]==stop&&card->background_color==lv::theme::card);}
  fake::send(button("STOP"),7);assert(stops.size()==3&&stops[2].first=="oa-268000-4"&&!stops[2].second);
  view.navigation("files_page");view.update(status(change,"printing"),true,"");assert(!view.active());
  view.navigation("main_page");view.update(status(change,"printing"),true,"");assert(view.banner()&&find("STOPPING"));
  change["operation"]["result"]="complete";view.update(status(change,"printing"),true,"");assert(!view.active());
  // An openACE resume redo: the print header's STOP ends the print, so the
  // card keeps its status lines and offers no STOP of its own.
  {
   auto shown_stops=[&]{int n=0;for(const auto&node:fake::nodes)if(node->live&&node->text=="STOP"&&!(node->parent->flags&1))++n;return n;};
   auto redo=running;redo["operation"]["id"]="oa-redo-1";
   auto paused=status(redo,"paused");paused["openace_resuming"]="filament";
   OpenAceActivity card;card.navigation("main_page");std::size_t stopped=0;
   card.stop=[&](const std::string&,bool){++stopped;return true;};
   card.update(paused,true,"");
   assert(card.banner()&&find("Swapping Head 2 to A2…")&&find("Feed filament")&&shown_stops()==0);
   {auto*hidden=card.active()?button("STOP"):nullptr;if(hidden){fake::send(hidden,7);assert(stopped==0);}}
   // A failure still offers DONE.
   redo["operation"]["result"]="failed";redo["operation"]["message"]="Filament did not reach Head 2.";
   paused=status(redo,"paused");paused["openace_resuming"]="filament";card.update(paused,true,"");
   assert(button("DONE")&&!(button("DONE")->flags&1));fake::send(button("DONE"),7);assert(!card.active());
   // Outside a resume the card's STOP stays.
   auto other=running;other["operation"]["id"]="oa-redo-2";
   card.update(status(other,"paused"),true,"");assert(card.banner()&&shown_stops()==1);
   other["operation"]["result"]="complete";card.update(status(other,"paused"),true,"");assert(!card.active());
   // Started from Tools or Filament (a screen dialog followed it): its STOP stays.
   auto own=running;own["operation"]["id"]="oa-redo-3";
   paused=status(own,"paused");paused["openace_resuming"]="filament";
   card.update(paused,true,"oa-redo-3");assert(!card.active());
   card.update(paused,true,"");assert(card.banner()&&shown_stops()==1);
   fake::send(button("STOP"),7);assert(stopped==1);
   own["operation"]["result"]="complete";card.update(status(own,"paused"),true,"");assert(!card.active());
  }
  // The runtime opens it from live status, with nothing started on the screen.
  {
   wmp_openace::UiChannel channel;Runtime runtime(http,port,channel);
   auto live=status(running,"standby");live["heads"][1].erase("loaded");
   RuntimeReceiptTest::publish(runtime,live);runtime.gui_step();
   assert(RuntimeReceiptTest::activity_shown(runtime)&&find("Loading A2 into Head 2…"));
   live["openace_progress"]=complete;live["openace_progress"]["operation"]["id"]="fil-1795-7";
   RuntimeReceiptTest::publish(runtime,live);runtime.gui_step();
   assert(!RuntimeReceiptTest::activity_shown(runtime)&&!find("Loading A2 into Head 2…"));
  }
  // A refused openACE command: its message and DONE in the tab pane, not
  // the stock WARNING popup; the same text is not shown twice.
  {
   const std::string refused="Head 2 could not be unloaded: clear the path, then try again.";
   auto count=[&]{int n=0;for(const auto&node:fake::nodes)if(node->live&&node->text==refused)++n;return n;};
   OpenAceActivity refusal;const auto pane=surface::tab_pane(fake::sys);
   assert(refusal.refusal(pane,refused)&&refusal.refusal_active()&&count()==1&&button("DONE")&&!button("RESTART"));
   {auto*root=button("DONE");while(root->parent&&root->parent!=fake::sys)root=root->parent;
    assert(root->parent==fake::sys&&root->x==pane.x&&root->y==pane.y&&root->w==pane.w&&root->h==pane.h);}
   assert(refusal.refusal(pane,refused)&&count()==1);
   fake::send(button("DONE"),7);assert(!refusal.refusal_active()&&count()==0);
   assert(!refusal.refusal(pane,""));
   // Already shown as the activity's own result: not repeated.
   auto ended=running;ended["operation"]["id"]="fil-77";
   refusal.update(status(ended,"standby"),true,"");
   ended["operation"]["result"]="failed";ended["operation"]["message"]=refused;
   refusal.update(status(ended,"standby"),true,"");assert(refusal.active()&&count()==1);
   assert(refusal.refusal(pane,refused)&&!refusal.refusal_active()&&count()==1);
   fake::send(button("DONE"),7);assert(!refusal.active());
   // Through the runtime: Klipper ready, the next GUI step shows it.
   wmp_openace::UiChannel channel;Runtime runtime(http,port,channel);
   auto live=status(complete,"standby");live["printer_state"]="ready";RuntimeReceiptTest::publish(runtime,live);
   assert(runtime.openace_command_error(("!! openace: "+refused).c_str()));
   assert(!runtime.openace_command_error("!! Move out of range: 0.000 400.000 0.000 [0.000]"));
   runtime.gui_step();assert(count()==1&&button("DONE"));
   fake::send(button("DONE"),7);assert(count()==0);
   // Klipper shut down: the stock popup (with RESTART) keeps it.
   live["printer_state"]="shutdown";live["fresh"]=false;RuntimeReceiptTest::publish(runtime,live);
   assert(!runtime.openace_command_error(("!! openace: "+refused).c_str()));
   runtime.gui_step();assert(count()==0);
  }
 }

 // Leaving a calibration run does not lose it: Calibration (its normal
 // entry) and the setup calibration pages return to the run's own page
 // while its worker is out (running or waiting at its result) or the vendor
 // result page still holds the finished result (status 14) until DONE.
 {
  wmp_openace::UiChannel channel;Runtime runtime(http,port,channel);
  std::vector<std::string>stock;runtime.set_stock_navigation([&](const char*name){stock.push_back(name);});
  wmp_openace::runtime.store(&runtime);wmp_openace::original_page.store(&record_page);
  fake::vendor_calibration_status=0;
  wmp_openace::unified_page_to("auto_check_prepare_page");assert(routed_page=="auto_check_prepare_page");
  // Running: the person went Home mid-run, then opens Calibration again.
  RuntimeReceiptTest::reserve_calibration(runtime,true);fake::vendor_calibration_status=2;
  wmp_openace::unified_page_to("main_page");assert(routed_page=="main_page");
  wmp_openace::unified_page_to("auto_check_prepare_page");assert(routed_page=="auto_checking_page");
  assert(runtime.calibration_navigation("guide_calibrating_page")&&stock.size()==1&&stock.back()=="auto_checking_page");
  // Finished: the worker returned and the result waits on the vendor page.
  RuntimeReceiptTest::reserve_calibration(runtime,false);fake::vendor_calibration_status=14;
  wmp_openace::unified_page_to("main_page");
  wmp_openace::unified_page_to("auto_check_prepare_page");assert(routed_page=="auto_checking_page");
  // DONE (status cleared) ends it: Calibration opens its selection again.
  fake::vendor_calibration_status=0;
  wmp_openace::unified_page_to("auto_check_prepare_page");assert(routed_page=="auto_check_prepare_page");
  wmp_openace::original_page.store(nullptr);wmp_openace::runtime.store(nullptr);
 }

 // The status-bar icon reopens what is running: a calibration run returns
 // to its own page (as Calibration does), a procedure opens its head's tool
 // page, an openACE operation the print page during a print. Save sends
 // SAVE_CONFIG; Discard reloads the mesh and never restarts.
 {
  wmp_openace::UiChannel channel;Runtime runtime(http,port,channel);
  std::vector<std::string>stock,commands;runtime.set_stock_navigation([&](const char*name){stock.push_back(name);});
  runtime.set_calibration_sender([&](const std::string&command){commands.push_back(command);return true;});
  Json data={{"fresh",true},{"owner","standalone"},{"session","s"},{"job",{{"state","idle"}}}};
  RuntimeReceiptTest::publish(runtime,data);
  fake::vendor_calibration_status=2;RuntimeReceiptTest::reserve_calibration(runtime,true);
  RuntimeReceiptTest::update_running(runtime,data);
  assert(RuntimeReceiptTest::running(runtime).find("calibration"));
  RuntimeReceiptTest::open_running(runtime,"calibration");assert(stock.size()==1&&stock.back()=="auto_checking_page");
  // A good result clears; the page keeps it until DONE as before.
  RuntimeReceiptTest::reserve_calibration(runtime,false);fake::vendor_calibration_status=14;
  RuntimeReceiptTest::update_running(runtime,data);assert(RuntimeReceiptTest::running(runtime).empty());
  fake::vendor_calibration_status=0;
  // A mount running on Head 3 opens Head 3's tool page.
  data["toolhead_operation"]={{"id","t1"},{"head","h2"},{"action","take"},{"state","running"}};
  RuntimeReceiptTest::publish(runtime,data);RuntimeReceiptTest::update_running(runtime,data);
  assert(RuntimeReceiptTest::running(runtime).find("toolhead:t1"));
  RuntimeReceiptTest::open_running(runtime,"toolhead:t1");assert(RuntimeReceiptTest::requested(runtime)==3);
  RuntimeReceiptTest::clear_requested(runtime);
  // openACE during a print: the print page.
  Json ace={{"fresh",true},{"owner","openace"},{"session","s"},{"job",{{"state","printing"}}}};
  RuntimeReceiptTest::publish(runtime,ace);RuntimeReceiptTest::open_running(runtime,"openace:x");
  assert(stock.back()=="main_page");
  ace["job"]["state"]="idle";RuntimeReceiptTest::publish(runtime,ace);RuntimeReceiptTest::open_running(runtime,"openace:x");
  assert(RuntimeReceiptTest::requested(runtime)==7);RuntimeReceiptTest::clear_requested(runtime);
  // Save calibration. Discard never restarts: a new "default" mesh is
  // discarded by the backend (WMP_DISCARD_BED_MESH), and the badge stays
  // away for everything that was pending.
  struct ScriptWire:Http{std::atomic<unsigned>calls{0},reads{0};std::string script,error,said;
   std::string post(const std::string&path,const std::string&body)override{
    assert(path=="/printer/gcode/script");script=Json::parse(body).at("script");++calls;
    return error.empty()?"{\"result\":\"ok\"}":Json{{"error",{{"message",error}}}}.dump();}
   // The command's respond_info, as Moonraker's G-code store returns it.
   std::string get(const std::string&path)override{
    assert(path=="/server/gcode_store?count=20");++reads;
    return Json{{"result",{{"gcode_store",Json::array({{{"message","WMP_DISCARD_BED_MESH"},{"type","command"}},
     {{"message","// "+said},{"type","response"}}})}}}}.dump();}
  } gcode;
  struct Idle:Http{std::string post(const std::string&,const std::string&)override{return "{}";}} preview,off;
  runtime.enable_background(gcode,preview,off);
  const auto wait_gcode=[&](unsigned count){test_wait([&]{return gcode.calls>=count;});
   assert(gcode.calls==count);};
  data.erase("toolhead_operation");data["calibration_pending"]=Json::array({"bed_mesh default","input_shaper"});
  data["bed_mesh_discard_available"]=true;
  RuntimeReceiptTest::publish(runtime,data);RuntimeReceiptTest::update_running(runtime,data);
  assert(RuntimeReceiptTest::running(runtime).badge()=="save");
  // Discard is offered while the printer can discard the mesh.
  RuntimeReceiptTest::open_running(runtime,"save-calibration");
  {bool discard=false;for(const auto&n:fake::nodes)if(n->live&&n->text=="Discard")discard=true;assert(discard);}
  RuntimeReceiptTest::close_running_dialog(runtime);
  RuntimeReceiptTest::clear_refusal(runtime);gcode.said="Discarded the new bed mesh; the saved mesh is active again.";
  RuntimeReceiptTest::discard_calibration(runtime);wait_gcode(1);
  assert(gcode.script=="WMP_DISCARD_BED_MESH"&&commands.empty());
  test_wait([&]{return !RuntimeReceiptTest::maintenance_refusal(runtime).empty();});
  assert(RuntimeReceiptTest::maintenance_refusal(runtime)=="Discarded the new bed mesh; the saved mesh is active again."); // Its reply.
  RuntimeReceiptTest::update_running(runtime,data);assert(RuntimeReceiptTest::running(runtime).empty());
  data["calibration_pending"]=Json::array({"input_shaper"});data["bed_mesh_discard_available"]=false;RuntimeReceiptTest::publish(runtime,data);
  RuntimeReceiptTest::update_running(runtime,data);assert(RuntimeReceiptTest::running(runtime).empty()); // Discarded already.
  data["calibration_pending"]=Json::array({"bed_mesh default","heater_bed","input_shaper"});RuntimeReceiptTest::publish(runtime,data);
  RuntimeReceiptTest::update_running(runtime,data);assert(RuntimeReceiptTest::running(runtime).badge()=="save");
  // Not offered by the backend (busy, or older firmware): the dialog has no
  // Discard for the mesh, and nothing is sent.
  RuntimeReceiptTest::open_running(runtime,"save-calibration");
  {bool discard=false,save=false;for(const auto&n:fake::nodes)if(n->live){discard|=n->text=="Discard";save|=n->text=="Save";}assert(save&&!discard);}
  RuntimeReceiptTest::close_running_dialog(runtime);
  RuntimeReceiptTest::discard_calibration(runtime);
  {const auto until=std::chrono::steady_clock::now()+std::chrono::milliseconds(200);while(std::chrono::steady_clock::now()<until)std::this_thread::yield();}
  assert(gcode.calls==1);
  // A refusal reaches the person in the printer's words.
  data["calibration_pending"]=Json::array({"bed_mesh default"});data["bed_mesh_discard_available"]=true;RuntimeReceiptTest::publish(runtime,data);
  RuntimeReceiptTest::clear_refusal(runtime);
  gcode.error="Error: Wait for homing or calibration to finish.";
  RuntimeReceiptTest::discard_calibration(runtime);wait_gcode(2);
  test_wait([&]{return !RuntimeReceiptTest::maintenance_refusal(runtime).empty();});
  assert(RuntimeReceiptTest::maintenance_refusal(runtime)=="Wait for homing or calibration to finish.");
  gcode.error.clear();
  RuntimeReceiptTest::discard_calibration(runtime);wait_gcode(3); // The badge stays away; Discard may still be pressed again.
  data["calibration_pending"]=Json::array({"input_shaper"});RuntimeReceiptTest::publish(runtime,data);
  RuntimeReceiptTest::save_calibration(runtime);assert(commands.size()==1&&commands.back()=="SAVE_CONFIG");
  data["job"]["state"]="printing";RuntimeReceiptTest::publish(runtime,data);
  RuntimeReceiptTest::save_calibration(runtime);assert(commands.size()==1); // Never during a print.
 }

 // A status-bar icon is never a dead tap: every entry the screen shows opens
 // its page or dialog, or says why it cannot.
 {
  wmp_openace::UiChannel channel;Runtime runtime(http,port,channel);
  std::vector<std::string>stock;runtime.set_stock_navigation([&](const char*name){stock.push_back(name);});
  const Json idle={{"fresh",true},{"owner","standalone"},{"session","s"},{"job",{{"state","idle"}}}};
  Json ace=idle;ace["owner"]="openace";
  ace["openace_progress"]={{"session","s"},{"operation",{{"id","op-1"},{"kind","select"},{"head","h3"},{"source","ace1:0"},{"result",nullptr},
   {"phases",Json::array({{{"key","feed"},{"state","active"}}})}}}};
  // A failure shows only for an operation seen running: each failed case
  // first publishes its running state (prime) without a tap.
  struct Case{Json data;unsigned vendor;Json prime;bool reserve;};std::vector<Case> cases;
  auto add=[&](const char*field,const Json&record,const Json&running=Json()){
   auto d=idle;d[field]=record;Json p;if(!running.is_null()){p=idle;p[field]=running;}cases.push_back({d,0,p,false});};
  add("filament_service",{{"id","svc"},{"head","h1"},{"action","load"},{"state","waiting"}});
  add("filament_service",{{"id","svc2"},{"head","h1"},{"action","load"},{"state","interrupted"}},
   {{"id","svc2"},{"head","h1"},{"action","load"},{"state","waiting"}});
  add("filament_operation",{{"id","f1"},{"head","h0"},{"action","unload"},{"state","running"}});
  add("filament_operation",{{"id","f2"},{"head","h0"},{"action","load"},{"state","failed"}},
   {{"id","f2"},{"head","h0"},{"action","load"},{"state","running"}});
  add("toolhead_operation",{{"id","t1"},{"head","h2"},{"action","dock"},{"state","unknown"}},
   {{"id","t1"},{"head","h2"},{"action","dock"},{"state","running"}});
  add("calibration_pending",Json::array({"bed_mesh default"}));
  cases.push_back({ace,0,Json(),false});
  // The calibration run that is still out, then its failed result.
  cases.push_back({idle,2,Json(),true});
  {auto d=idle;d["calibration_failed"]="Probe failed";cases.push_back({d,14,idle,true});}
  std::set<std::string> kinds;
  for(const auto&c:cases){
   if(!c.prime.is_null()){
    fake::vendor_calibration_status=c.reserve?2:0;RuntimeReceiptTest::reserve_calibration(runtime,c.reserve);
    RuntimeReceiptTest::publish(runtime,c.prime);RuntimeReceiptTest::update_running(runtime,c.prime);
   }
   RuntimeReceiptTest::reserve_calibration(runtime,c.reserve&&c.prime.is_null());
   fake::vendor_calibration_status=c.vendor;
   RuntimeReceiptTest::publish(runtime,c.data);RuntimeReceiptTest::update_running(runtime,c.data);
   const auto entries=RuntimeReceiptTest::running(runtime).entries();assert(!entries.empty());
   for(const auto&e:entries){
    stock.clear();RuntimeReceiptTest::clear_requested(runtime);RuntimeReceiptTest::clear_refusal(runtime);
    RuntimeReceiptTest::close_running_dialog(runtime);
    RuntimeReceiptTest::open_running(runtime,e.key);
    assert(!stock.empty()||RuntimeReceiptTest::requested(runtime)>=0||RuntimeReceiptTest::running_dialog_shown(runtime)
           ||!RuntimeReceiptTest::maintenance_refusal(runtime).empty());
    kinds.insert(e.key.substr(0,e.key.find(':')));
   }
   RuntimeReceiptTest::close_running_dialog(runtime);
  }
  RuntimeReceiptTest::reserve_calibration(runtime,false);fake::vendor_calibration_status=0;
  RuntimeReceiptTest::clear_requested(runtime);RuntimeReceiptTest::clear_refusal(runtime);
  assert((kinds==std::set<std::string>{"service","filament","toolhead","save-calibration","openace","calibration"}));
  // A service without a valid head has no tool page: no entry.
  {auto d=idle;d["filament_service"]={{"id","svc"},{"head",""},{"action","load"},{"state","waiting"}};
   RuntimeReceiptTest::publish(runtime,d);RuntimeReceiptTest::update_running(runtime,d);assert(RuntimeReceiptTest::running(runtime).empty());}
  // The save dialog shows on Home, where the stock top layer is hidden.
  {auto d=idle;d["calibration_pending"]=Json::array({"bed_mesh default"});fake::top->flags|=1;
   RuntimeReceiptTest::publish(runtime,d);RuntimeReceiptTest::open_running(runtime,"save-calibration");
   bool shown=false;for(const auto&n:fake::nodes)if(n->live&&n->text=="Save"&&lv::on_screen(n.get()))shown=true;
   assert(shown);RuntimeReceiptTest::close_running_dialog(runtime);fake::top->flags&=~1u;}
 }

 // Raise bed with openACE installed: the XYZ page offers "Raise bed 25 mm"
 // while the printer allows a guarded raise; the lift then follows the usual
 // clearance flow (STOP, RAISE MORE, HOME Z). A platform stall shows with
 // openACE too and offers the raise once Klipper is back.
 {
  struct ScriptWire:Http{std::atomic<unsigned>calls{0};std::string script;std::string error;
   std::string post(const std::string&path,const std::string&body)override{
    assert(path=="/printer/gcode/script");script=Json::parse(body).at("script");++calls;
    return error.empty()?"{\"result\":\"ok\"}":Json{{"error",{{"message",error}}}}.dump();}
  } command;
  struct StopWire:Http{std::atomic<unsigned>calls{0};Json sent;
   std::string post(const std::string&path,const std::string&body)override{assert(path=="/printer/wmp/bed_clearance/stop");sent=Json::parse(body);++calls;return "{}";}
  } off;
  struct CancelWire:Http{std::string post(const std::string&,const std::string&)override{return "{}";}} cancel;
  const auto wait_calls=[](const std::atomic<unsigned>&calls,unsigned count){
   test_wait([&]{return calls>=count;});
   assert(calls==count);
  };
  std::ifstream fixture(argv[1]);Json ready;fixture>>ready;
  ready["fresh"]=true;ready["owner"]="openace";ready["job"]={{"state","idle"}};ready["printer_state"]="ready";
  ready["calibration_session"]=std::string(32,'a');ready["bed_clearance_protocol"]=1;ready["bed_clearance"]=Json::object();
  ready["bed_raise_available"]=true;
  for(auto key:{"filament_operation","toolhead_operation","operation"})ready.erase(key);
  Http wire,preview;Port clock;wmp_openace::UiChannel ch;Runtime home(wire,clock,ch);
  home.enable_background(command,preview,off);home.enable_calibration_cancel(cancel);
  RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);
  // The XYZ page: its Home Z control carries the stock handler with id 13.
  // Stock 1.1.13 geometry: Home Z at x 542..620, y 252..330.
  auto*xyz=fake::make(fake::screen);auto*home_z=fake::make(xyz);home_z->x=542;home_z->y=252;home_z->w=79;home_z->h=79;
  fake::bind(home_z,reinterpret_cast<void(*)(void*)>(home_event),7,reinterpret_cast<void*>(13));
  wmp_openace::runtime.store(&home);wmp_openace::original_page.store(&record_page);
  wmp_openace::unified_page_to("move_page");assert(routed_page=="move_page");
  wmp_openace::original_page.store(nullptr);wmp_openace::runtime.store(nullptr);
  const auto find_text=[](const std::string&text)->fake::Node*{for(const auto&n:fake::nodes)if(n->live&&n->text==text)return n.get();return nullptr;};
  auto*raise=find_text("Raise bed\n25 mm");assert(raise&&raise->parent->parent==xyz); // The XYZ page's own content.
  // Left of the XY down arrow (x 322..402, y 348..428), right of the step
  // column (x 123..183), in the down arrow's row: it covers no control.
  {const auto*b=raise->parent;assert(b->h>=48&&b->x==200&&b->y==348&&b->x+b->w<=314&&b->x>183&&b->y+b->h<=428);}
  home.gui_step();assert(!(raise->parent->flags&1));                       // offered
  ready["bed_raise_available"]=false;RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);
  home.gui_step();assert(raise->parent->flags&1);                          // Z homed: hidden
  ready["bed_raise_available"]=true;RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);
  home.gui_step();assert(!(raise->parent->flags&1));
  // Another Settings tab replaces the XYZ content: the button goes with it
  // and never shows over Tools or General, even while a raise is offered.
  fake::del(xyz);assert(!find_text("Raise bed\n25 mm"));
  auto*tools=fake::make(fake::screen);(void)tools;
  home.gui_step();assert(!find_text("Raise bed\n25 mm"));
  // A tab that only hides the XYZ content hides the button too.
  xyz=fake::make(fake::screen);home_z=fake::make(xyz);home_z->x=542;home_z->y=252;home_z->w=79;home_z->h=79;
  fake::bind(home_z,reinterpret_cast<void(*)(void*)>(home_event),7,reinterpret_cast<void*>(13));
  wmp_openace::runtime.store(&home);wmp_openace::original_page.store(&record_page);
  wmp_openace::unified_page_to("move_page");
  wmp_openace::original_page.store(nullptr);wmp_openace::runtime.store(nullptr);
  raise=find_text("Raise bed\n25 mm");assert(raise&&raise->parent->parent==xyz&&raise->parent->x==200&&raise->parent->y==348);
  home.gui_step();assert(lv::on_active_screen(raise->parent));
  xyz->flags|=1;home.gui_step();assert(!lv::on_active_screen(raise->parent));xyz->flags&=~1u;
  // Back on XYZ with the same content: the same button, not a second one.
  wmp_openace::runtime.store(&home);wmp_openace::original_page.store(&record_page);
  wmp_openace::unified_page_to("move_page");
  wmp_openace::original_page.store(nullptr);wmp_openace::runtime.store(nullptr);
  {unsigned count=0;for(const auto&n:fake::nodes)if(n->live&&n->text=="Raise bed\n25 mm")++count;assert(count==1);}
  // A tab that keeps the shared panel but deletes the XYZ controls.
  {auto*z=home_z;fake::del(z);home.gui_step();assert(raise->live&&(raise->parent->flags&1));
   home_z=fake::make(xyz);home_z->x=542;home_z->y=252;home_z->w=79;home_z->h=79;
   fake::bind(home_z,reinterpret_cast<void(*)(void*)>(home_event),7,reinterpret_cast<void*>(13));
   wmp_openace::runtime.store(&home);wmp_openace::original_page.store(&record_page);
   wmp_openace::unified_page_to("move_page");
   wmp_openace::original_page.store(nullptr);wmp_openace::runtime.store(nullptr);
   home.gui_step();assert(!(raise->parent->flags&1));}
  // One tap raises 25 mm.
  fake::send(raise->parent,7);wait_calls(command.calls,1);
  assert(command.script=="_WMP_RAISE_BED_CLEARANCE CLEAR_MM=25"&&home.home_active());
  auto*panel=fake::sys->children.back();
  auto find_action=[&](const char*label)->fake::Node*{
   for(auto*n:panel->children)if(!(n->flags&1)&&!n->children.empty()&&n->children[0]->text==label)return n;
   return nullptr;
  };
  home.gui_step();assert(find_text("Starting the lift.")&&raise->parent->flags&1);
  const std::string ticket(32,'c');
  const auto publish=[&](const char*state,int sequence,double raised,double target){
   ready["bed_raise_available"]=false;
   ready["bed_clearance"]={{"origin","platform_stall"},{"ticket",ticket},{"state",state},{"sequence",sequence},{"raised_mm",raised},{"target_mm",target}};
   RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);home.update_home();
  };
  publish("raising",0,10.,25.);
  assert(find_text("Raising bed for clearance\n10 of 25 mm")&&find_action("STOP"));
  fake::send(find_action("STOP"),7);wait_calls(off.calls,1);
  assert(off.sent==Json::object());
  // A STOP part-way says so; a lift that reached its target says how far.
  publish("clear",1,10.,25.);assert(find_text("Bed stopped. Clear the debris below the bed."));
  publish("clear",1,25.,25.);
  assert(find_action("RAISE MORE")&&find_action("HOME Z"));
  assert(find_text("Bed raised 25 mm. Clear the debris below the bed.")&&!find_text("Bed stopped. Clear the debris below the bed."));
  // Both header actions hold their caption on one line ("RAISE MORE" is 123 px).
  for(const char*caption:{"RAISE MORE","HOME Z"}){auto*b=find_action(caption);assert(b->w>=123+12&&b->h>=40);}
  assert(find_action("RAISE MORE")->x+find_action("RAISE MORE")->w<=find_action("HOME Z")->x);
  fake::send(find_action("RAISE MORE"),7);fake::send(find_action("START LIFT"),7);wait_calls(command.calls,2);
  assert(command.script=="_WMP_RAISE_BED_CLEARANCE TICKET="+ticket+" CONFIRM=1 CLEAR_MM=125.000000 SEQUENCE=1");
  publish("contact",2,40.,150.);
  fake::send(find_action("HOME Z"),7);fake::send(find_action("HOME Z"),7);wait_calls(command.calls,3);
  assert(command.script=="_WMP_HOME_Z_BOTTOM RECOVERY_TICKET="+ticket+" CONFIRM=1 SEQUENCE=2");
  ready["z_reference_valid"]=true;publish("homed",3,40.,150.);
  fake::send(find_action("DONE"),7);assert(!home.home_active());
  // A refused raise says why, in the printer's words.
  ready["bed_clearance"]=Json::object();ready["bed_raise_available"]=true;ready["z_reference_valid"]=false;
  RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);
  command.error="Error: No head is mounted. Mount a head before raising the bed.";
  home.begin_manual_raise();wait_calls(command.calls,4);
  test_wait([&]{return find_text("No head is mounted. Mount a head before raising the bed.")!=nullptr;},[&]{home.update_home();std::this_thread::yield();});
  panel=fake::sys->children.back();
  assert(find_text("No head is mounted. Mount a head before raising the bed.")&&find_action("CLOSE"));
  fake::send(find_action("CLOSE"),7);assert(!home.home_active());command.error.clear();
  // Raise on an open fault offer keeps its ticket; the lift bumps its sequence.
  {const std::string offer(32,'d');
   ready["bed_clearance"]={{"origin","platform_stall"},{"ticket",offer},{"state","clear"},{"sequence",0},{"raised_mm",0.},{"target_mm",0.}};
   ready["bed_raise_available"]=true;RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);
   const auto before=command.calls.load();
   home.begin_manual_raise();wait_calls(command.calls,before+1);
   assert(command.script=="_WMP_RAISE_BED_CLEARANCE CLEAR_MM=25");
   home.update_home();assert(find_text("Starting the lift."));
   ready["bed_raise_available"]=false;
   ready["bed_clearance"]={{"origin","platform_stall"},{"ticket",offer},{"state","raising"},{"sequence",1},{"raised_mm",4.},{"target_mm",25.}};
   RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);home.update_home();
   panel=fake::sys->children.back();
   assert(find_text("Raising bed for clearance\n4 of 25 mm")&&find_action("STOP"));
   ready["bed_clearance"]={{"origin","platform_stall"},{"ticket",offer},{"state","clear"},{"sequence",1},{"raised_mm",25.},{"target_mm",25.}};
   RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);home.update_home();
   assert(find_action("RAISE MORE")&&find_action("HOME Z"));
   fake::send(find_action("HOME Z"),7);fake::send(find_action("HOME Z"),7);wait_calls(command.calls,before+2);
   assert(command.script=="_WMP_HOME_Z_BOTTOM RECOVERY_TICKET="+offer+" CONFIRM=1 SEQUENCE=1");
   ready["z_reference_valid"]=true;
   ready["bed_clearance"]={{"origin","platform_stall"},{"ticket",offer},{"state","homed"},{"sequence",2},{"raised_mm",25.},{"target_mm",25.}};
   RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);home.update_home();
   fake::send(find_action("DONE"),7);assert(!home.home_active());
   ready["z_reference_valid"]=false;ready["bed_clearance"]=Json::object();
  }
  // Platform stall with openACE: the restart panel, then the raise.
  ready["fresh"]=false;ready["printer_state"]="shutdown";ready["platform_stall_recovery_pending"]=true;ready["bed_raise_available"]=false;
  RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);home.update_home();
  panel=fake::sys->children.back();
  assert(find_text("Platform lowering error")&&find_action("RESTART"));
  fake::send(find_action("RESTART"),7);wait_calls(command.calls,7);assert(command.script=="FIRMWARE_RESTART");
  ready["fresh"]=true;ready["printer_state"]="ready";ready["calibration_session"]=std::string(32,'e');
  ready["platform_stall_recovery_pending"]=false;ready["bed_raise_available"]=true;
  RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);home.update_home();
  panel=fake::sys->children.back();
  assert(find_action("Raise bed 25 mm"));
  fake::send(find_action("Raise bed 25 mm"),7);wait_calls(command.calls,8);
  assert(command.script=="_WMP_RAISE_BED_CLEARANCE CLEAR_MM=25");
  // Klipper shuts down while a WM+ panel shows: the panel gives way so the
  // stock Ignore/Restart screen is reachable; nothing is left on the
  // system layer.
  const auto live_text=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text)return true;return false;};
  {
   assert(home.home_active());
   ready["printer_state"]="shutdown";ready["fresh"]=false;ready.erase("platform_stall_recovery_pending");
   RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);home.gui_step();
   assert(!home.home_active()&&!live_text("Raise bed for clearance"));
   home.gui_step();assert(!home.home_active());
   // Cancel on a request Klipper can no longer answer closes its panel.
   ready["printer_state"]="ready";ready["fresh"]=true;ready["bed_raise_available"]=true;
   ready["bed_clearance"]={{"origin","bottom_switch"},{"ticket",std::string(32,'9')},{"state","blocked"},{"sequence",0},{"raised_mm",0.},{"target_mm",0.}};
   RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);
   home.begin_manual_raise();wait_calls(command.calls,9);assert(home.home_active());
   ready["printer_state"]="error";ready["fresh"]=false;
   RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);
   assert(!RuntimeReceiptTest::calibration_cancel(home)&&!home.home_active()&&!live_text("Raise bed for clearance"));
   // A platform stall keeps its own panel: it offers RESTART.
   ready["printer_state"]="shutdown";ready["platform_stall_recovery_pending"]=true;ready["calibration_session"]=std::string(32,'f');
   RuntimeReceiptTest::adoption_status(home,ready,Json::object(),clock.now);home.update_home();home.gui_step();home.gui_step();
   assert(home.home_active()&&live_text("Platform lowering error")&&live_text("RESTART"));
  }
  fake::del(xyz);
 }
}
