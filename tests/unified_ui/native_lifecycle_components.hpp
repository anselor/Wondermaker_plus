// Part of native_lifecycle.cpp (included there, one translation unit).
// Shared components and small widgets.

// RunningNow status-bar icon, list and Save/Discard (running_now_view.hpp).
void running_now_view_test(){
 auto*bar=fake::make(fake::screen);bar->w=800;bar->h=55;
 std::vector<std::string> opened;unsigned saved=0,discarded=0;
 RunningNowView view;view.open=[&](const std::string&key){opened.push_back(key);};
 view.save=[&]{++saved;};view.discard=[&]{++discarded;};
 const auto icon=[&](fake::Node*parent){
  for(auto*n:parent->children)if(n->live&&n->x==RunningNowView::icon_x&&n->w==RunningNowView::icon_w)return n;
  return static_cast<fake::Node*>(nullptr);
 };
 const auto text_under=[&](fake::Node*root,const std::string&text){
  for(const auto&n:fake::nodes)if(n->live&&n->text==text)
   for(auto*a=n->parent;a;a=a->parent)if(a==root)return n.get();
  return static_cast<fake::Node*>(nullptr);
 };
 const auto texts_under=[&](fake::Node*root){
  unsigned count=0;
  for(const auto&n:fake::nodes)if(n->live&&!n->text.empty())for(auto*a=n->parent;a;a=a->parent)if(a==root){++count;break;}
  return count;
 };
 RunningNow r;
 view.update(r,bar);assert(!view.icon_shown()&&!icon(bar));
 r.begin();r.running("openace:a","Loading B1 into Head 4","filament");r.end();
 view.update(r,bar);auto*button=icon(bar);
 // One icon, finger-sized, inside the status bar and clear of the warning
 // text (x 14..475) and the Wi-Fi icon (x 600); never any text.
 assert(button&&view.icon_shown()&&button->h>=lv::theme::min_touch&&button->w>=lv::theme::min_touch);
 assert(button->x>475&&button->x+button->w<=600&&texts_under(button)==0);
 assert(button->children.size()==2); // Spool: rim and hub.
 for(auto*c:button->children)assert(!(c->flags&2)); // Taps reach the icon.
 fake::send(button,7);assert(opened==std::vector<std::string>{"openace:a"}&&!view.list_shown());
 // The same state redraws nothing.
 view.update(r,bar);assert(icon(bar)==button);
 // Several: the generic icon, and a tap opens a short list on the system layer.
 r.begin();r.running("openace:a","Loading B1 into Head 4","filament");r.running("toolhead:t","Mount Head 3","head");r.end();
 view.update(r,bar);button=icon(bar);assert(button&&button->children.size()==3); // Three dots.
 fake::send(button,7);assert(view.list_shown()&&opened.size()==1);
 auto*row_text=text_under(fake::sys,"Mount Head 3");assert(row_text&&text_under(fake::sys,"Loading B1 into Head 4"));
 auto*row=row_text->parent;assert(row->h>=lv::theme::min_touch);
 fake::send(row,7);assert(opened.back()=="toolhead:t"&&!view.list_shown());
 // A tap outside the list closes it without opening anything.
 fake::send(button,7);assert(view.list_shown());
 fake::Node*backdrop=nullptr;for(auto*n:fake::sys->children)if(n->live)backdrop=n;
 fake::send(backdrop,7);assert(!view.list_shown()&&opened.size()==2);
 // A failure carries a badge until it is viewed.
 r.begin();r.failed("openace:a","Loading B1 into Head 4","filament");r.end();
 view.update(r,bar);button=icon(bar);
 bool badge=false;for(auto*c:button->children)if(c->background_color==RunningNowView::failed_colour)badge=true;
 assert(badge&&button->children.size()==3);
 r.viewed("openace:a");view.update(r,bar);assert(!view.icon_shown());
 // A new page has its own status bar: the icon moves there.
 r.begin();r.save("save-calibration","Save calibration","calibration");r.end();
 auto*page=fake::make(fake::screen);auto*bar2=fake::make(page);bar2->w=800;bar2->h=55;
 view.update(r,bar);assert(icon(bar));
 view.update(r,bar2);assert(icon(bar2)&&!icon(bar));
 button=icon(bar2);badge=false;for(auto*c:button->children)if(c->background_color==RunningNowView::save_colour)badge=true;
 assert(badge&&button->children.size()==10); // Nine mesh points and the badge.
 fake::del(page);assert(!view.icon_shown());
 view.update(r,bar);assert(icon(bar));
 // Save calibration: Save and Discard, each a large target. The stock
 // firmware hides the top layer on Home; the choice still shows.
 fake::top->flags|=1;
 fake::send(icon(bar),7);assert(opened.back()=="save-calibration");
 assert(view.show_save_dialog()&&view.dialog_shown());
 auto*save=text_under(fake::sys,"Save");auto*discard=text_under(fake::sys,"Discard");
 assert(save&&discard&&save->parent->h>=lv::theme::min_touch&&discard->parent->h>=lv::theme::min_touch);
 fake::send(discard->parent,7);assert(discarded==1&&saved==0&&!view.dialog_shown());
 assert(view.show_save_dialog());fake::send(text_under(fake::sys,"Save")->parent,7);assert(saved==1&&!view.dialog_shown());
 for(auto*n=text_under(fake::sys,"Save");n;n=n->parent)assert(!(n->flags&1));
 view.close_dialog();fake::top->flags&=~1u;
 r.begin();r.end();view.update(r,bar);assert(!view.icon_shown());
 fake::del(bar);
}
// KeyedTree: one object per key, writes only on change, unused keys retired.
void keyed_tree_test(){
 auto*page=fake::make(fake::screen);KeyedTree tree;
 const auto frame=[&](bool second,const std::string&title){
  tree.begin_frame();
  auto*a=tree.widget(page,lv_label_create,"title");tree.text(a,title);tree.style(a,0x463c908);tree.style(a,0x463c908,0x20);
  if(second)tree.widget(page,lv_label_create,KeyedTree::position_key(4,8));
  tree.retire();return static_cast<fake::Node*>(a);
 };
 auto*title=frame(true,"Head 1");assert(title->text=="Head 1"&&title->styles.size()==2&&tree.size()==2);
 const auto allocations=fake::nodes.size();const auto writes=fake::text_writes;
 assert(frame(true,"Head 1")==title&&fake::nodes.size()==allocations&&fake::text_writes==writes&&title->styles.size()==2);
 assert(frame(true,"Head 2")==title&&fake::text_writes==writes+1&&title->text=="Head 2");
 std::vector<void*>retired;tree.begin_frame();tree.widget(page,lv_label_create,"title");
 tree.retire([&](void*object){retired.push_back(object);});
 assert(retired.size()==1&&!static_cast<fake::Node*>(retired[0])->live&&title->live&&tree.size()==1&&page->children.size()==1);
 fake::del(page);
}
// KeyedControls: stock-styled keyed controls, reused across frames.
void keyed_controls_test(){
 auto*page=fake::make(fake::screen);KeyedTree tree;
 const auto frame=[&](bool enabled,const std::string&options){
  tree.begin_frame();
  auto*panel=static_cast<fake::Node*>(KeyedControls::panel(tree,page,12,40,200,150,"unit"));
  auto*button=static_cast<fake::Node*>(KeyedControls::button(tree,panel,"edit","Edit",8,4,112,32));
  auto*action=static_cast<fake::Node*>(KeyedControls::header_action(tree,page,"save","SAVE",500,100,enabled));
  auto*rule=static_cast<fake::Node*>(KeyedControls::rule(tree,page,12,34,600,lv::theme::rule));
  auto*choice=static_cast<fake::Node*>(KeyedControls::head_dropdown(tree,page,"slot:a",12,134,150,!enabled));
  KeyedControls::options(tree,choice,options,1);
  tree.retire();
  return std::vector<fake::Node*>{panel,button,action,rule,choice};
 };
 const auto first=frame(true,"Head 1\nHead 2");
 auto*panel=first[0];auto*button=first[1];auto*action=first[2];auto*rule=first[3];auto*choice=first[4];
 assert(panel->x==12&&panel->y==40&&panel->w==200&&panel->h==150&&panel->styles.size()==1&&!(panel->flags&16));
 assert(button->kind=="button"&&button->w==112&&button->h==32&&button->styles.size()==2&&button->children[0]->text=="Edit"&&button->children[0]->text_alignment==2);
 auto*caption=action->children[0];
 assert(action->y==0&&action->h==34&&caption->text=="SAVE"&&caption->text_alignment==2&&caption->font_address==lv::theme::font_action&&!(action->state&128));
 assert(rule->h==1&&rule->w==600&&rule->background_color==lv::theme::rule);
 assert(choice->kind=="dropdown"&&choice->h==42&&choice->border_width==0&&choice->options=="Head 1\nHead 2"&&choice->selected==1);
 const auto allocations=fake::nodes.size();const auto writes=fake::text_writes;
 choice->open=true;
 assert(frame(true,"Head 1\nHead 2")==first&&fake::nodes.size()==allocations&&fake::text_writes==writes&&button->styles.size()==2&&choice->open);
 const auto second=frame(false,"Head 1\nHead 2\nHead 3");
 assert(second==first&&(action->state&128)&&caption->text_color==lv::theme::muted&&choice->border_width==3&&!choice->open&&choice->options=="Head 1\nHead 2\nHead 3");
 auto*pane=static_cast<fake::Node*>(KeyedControls::scroll_pane(page));assert(pane&&pane->dir==12&&pane->parent==page);
 // text_label: width set, height never set, so layout gives it every line;
 // the same key moves the same label.
 const auto note=[&](const std::string&text,int y){
  tree.begin_frame();auto*p=static_cast<fake::Node*>(KeyedControls::text_label(tree,pane,"notice",text,12,y,200,lv_font_montserrat_14));
  tree.retire();fake::update(pane);return p;
 };
 auto*notice=note("One\nTwo\nThree",300);
 assert(notice->is_label&&notice->x==12&&notice->y==300&&notice->w==200&&notice->width_fixed&&!notice->height_fixed);
 assert(notice->label_long_mode==0&&notice->font_address==lv_font_montserrat_14&&notice->h==3*MyriadPro_Regular_16_line_height);
 assert(note("One",350)==notice&&notice->y==350&&notice->h==MyriadPro_Regular_16_line_height);
 fake::del(page);
}
// KeyedWidgets: plain objects of each kind, one per (parent, key), retired by
// the tree when a frame no longer requests them.
void keyed_widgets_test(){
 auto*page=fake::make(fake::screen);KeyedTree tree;
 const auto frame=[&](bool image){
  tree.begin_frame();
  auto*button=static_cast<fake::Node*>(KeyedWidgets::button(tree,page,"row"));
  auto*caption=static_cast<fake::Node*>(KeyedWidgets::label(tree,button,"caption"));
  auto*box=static_cast<fake::Node*>(KeyedWidgets::box(tree,page,"box"));
  fake::Node*picture=image?static_cast<fake::Node*>(KeyedWidgets::image(tree,page,"image")):nullptr;
  tree.retire();return std::vector<fake::Node*>{button,caption,box,picture};
 };
 const auto first=frame(true);
 assert(first[0]->kind=="button"&&first[1]->is_label&&first[1]->parent==first[0]&&first[2]->parent==page&&first[3]->kind=="image");
 const auto allocations=fake::nodes.size();
 const auto second=frame(false);
 assert(second[0]==first[0]&&second[1]==first[1]&&second[2]==first[2]&&fake::nodes.size()==allocations);
 assert(!first[3]->live&&tree.size()==3&&page->children.size()==2);
 fake::del(page);
}
// TempField: one temperature text format and the Tools nozzle control.
void temp_field_test(){
 assert(TempField::value(187,250)=="187 / 250 C"&&TempField::value(28,0,TempField::Unit::degrees_c)=="28 / 0 \xc2\xb0""C");
 std::string lines;TempField::append(lines,"Bed",43,60);TempField::append(lines,head_label("h1"),114,220);
 assert(lines=="Bed: 43 / 60 C\nHead 2: 114 / 220 C");
 assert(TempField::target_caption(Json{{"actual",28.7},{"target",40}})=="28 / 40 C"&&TempField::target_caption(Json())=="? / 0 C");
 struct Host{std::vector<std::string> calls;std::map<std::string,bool> on;
  void label(const std::string&id,const std::string&t,int x,int y,int w,int h){calls.push_back("label "+id+" "+t+" "+std::to_string(x)+","+std::to_string(y)+" "+std::to_string(w)+"x"+std::to_string(h));}
  void button(const std::string&id,const std::string&t,int x,int y,int w,int h){calls.push_back("button "+id+" "+t+" "+std::to_string(x)+","+std::to_string(y)+" "+std::to_string(w)+"x"+std::to_string(h));}
  void enabled(const std::string&id,bool value){on[id]=value;}} host;
 TempField::control(host,Json(),208,302,300);
 assert((host.calls==std::vector<std::string>{"label actual Nozzle temperature 208,302 300x22","button target ? / 0 C 208,326 256x40","button off X 470,326 38x40"}));
 assert(!host.on.at("target")&&host.on.at("off"));
 // Stepper: caption, 48x48 "-" and "+", value between; ends at `right`.
 assert(TempField::degrees(55)=="55 \xc2\xb0""C"&&TempField::stepped(55,5,40,115)==60&&TempField::stepped(42,-5,40,115)==40&&TempField::stepped(113,5,40,115)==115);
 host.calls.clear();TempField::stepper(host,"bed","Bed temperature",40,40,115,677,13,128,12);
 assert((host.calls==std::vector<std::string>{"label bed:caption Bed temperature 365,12 128x20","button bed:down - 501,13 48x48",
  "label bed:value 40 \xc2\xb0""C 553,23 72x28","button bed:up + 629,13 48x48"}));
 assert(!host.on.at("bed:down")&&host.on.at("bed:up"));
 TempField::stepper(host,"bed","Bed temperature",115,40,115,677,13,128,12);assert(host.on.at("bed:down")&&!host.on.at("bed:up"));
}
// NoticeBar: a message replaces the fallback until cleared or live state moves on.
void notice_bar_test(){
 auto*line=fake::make_label(fake::screen);NoticeBar bar;
 bar.render(line,"Filament settings");assert(static_cast<fake::Node*>(line)->text=="Filament settings"&&bar.empty());
 bar.show("Wait for the current operation to finish.","s1");bar.render(line,"Filament settings");
 assert(static_cast<fake::Node*>(line)->text=="Wait for the current operation to finish.");
 bar.observe("s1");assert(!bar.empty());
 bar.observe("s2");assert(bar.empty()&&bar.caption("Tools")=="Tools");
 bar.show("Refused.","s2");bar.clear();assert(bar.empty());
 fake::del(line);
}
// HeadTabs and JogPad: Tools page head selector and step selector layout.
void head_tabs_jog_pad_test(){
 struct Host{std::vector<std::string> calls;std::map<std::string,bool> selected,shown;std::map<std::string,std::uint32_t> colours;
  void label(const std::string&id,const std::string&t,int x,int y,int w,int h){calls.push_back(id+" "+t+" "+std::to_string(x)+","+std::to_string(y)+" "+std::to_string(w)+"x"+std::to_string(h));}
  void button(const std::string&id,const std::string&t,int x,int y,int w,int h){label(id,t,x,y,w,h);}
  void selection(const std::string&id,bool value){selected[id]=value;}
  void visible(const std::string&id,bool value){shown[id]=value;}
  void text_colour(const std::string&id,std::uint32_t rgb){colours[id]=rgb;}
  std::map<std::string,std::string> icons;
  void icon(const std::string&id,const std::string&path,int size,std::uint32_t rgb){icons[id]=path+" "+std::to_string(size);colours[id]=rgb;}} tabs;
 // 48 px chips with the stock circled head numbers; a mounted head's number is accent coloured.
 HeadTabs::build(tabs,4,2,800,[](unsigned i){return i==1;});
 assert((tabs.calls==std::vector<std::string>{"head:0  12,30 186x48","head:1  206,30 186x48","head:2  400,30 186x48","head:3  594,30 186x48"}));
 assert(tabs.icons.at("head:2")=="/home/t13dp/TM_T1/access/screen_filament_number_icon_3_re.bin 35");
 assert(tabs.selected.at("head:2")&&!tabs.selected.at("head:0")&&tabs.colours.at("head:1")==lv::theme::accent&&tabs.colours.at("head:3")==0);
 Host pad;JogPad::step_row(pad,25,208,80,320,false,"");
 assert((pad.calls==std::vector<std::string>{"distance Distance (mm) 208,80 320x24","filament-service  208,80 320x64",
  "step:1 1 208,104 74x52","step:10 10 288,104 74x52","step:25 25 368,104 74x52","step:50 50 448,104 74x52"}));
 assert(pad.selected.at("step:25")&&!pad.selected.at("step:10")&&pad.shown.at("step:50")&&pad.shown.at("distance")&&!pad.shown.at("filament-service"));
 Host held;JogPad::step_row(held,1,208,80,320,true,"Filament service holds Head 2");
 assert(!held.shown.at("step:1")&&!held.shown.at("distance")&&held.shown.at("filament-service"));
 assert(JogPad::feed_caption("Retract",10)=="Retract\n10 mm");
}
// SlotCard/SlotList: swatch with appearance tiles, caption lines, faded
// disabled state with reason; cards are retained by key.
void slot_card_test(){
 auto*page=fake::make(fake::screen);SlotList list;std::vector<std::string>created;
 list.created=[&](const std::string&key,void*){created.push_back(key);};
 SlotCard::Model a;a.key="ace0:1";a.title="ACE 1 - Slot 2";a.detail="Generic PLA";a.head="h3";
 a.identity={{"color","#123456"},{"appearance","translucent"}};
 SlotCard::Model b;b.key="external:h0";b.title="Head 1";b.enabled=false;b.reason="Head 1 is busy";
 assert(list.render(page,{a,b},8,8,600)==8+2*72&&created.size()==2);
 auto*card=static_cast<fake::Node*>(list.card("ace0:1"));
 assert(card&&card->h==66&&card->w==600&&!(card->state&128)&&card->children.size()==2);
 auto*text=card->children[0];auto*swatch=card->children[1];
 assert(text->text=="ACE 1 - Slot 2\nGeneric PLA\nHead 4"&&text->text_color==lv::theme::text);
 assert(swatch->w==40&&swatch->h==40&&swatch->radius==20&&swatch->background_color==0xff123456&&!(swatch->flags&2));
 assert(swatch->children.size()==1&&swatch->children[0]->clip_corner);
 int covered=0;for(auto*tile:swatch->children[0]->children)covered+=tile->w*tile->h;assert(covered==1600);
 auto*off=static_cast<fake::Node*>(list.card("external:h0"));
 assert(off->y==80&&(off->state&128)&&off->children[0]->text=="Head 1\nHead 1 is busy");
 assert(off->children[0]->text_color==lv::theme::muted&&off->children[1]->opacity==128&&off->children[1]->border_width==2);
 const auto allocations=fake::nodes.size();const auto writes=fake::text_writes;
 list.render(page,{a,b},8,8,600);assert(fake::nodes.size()==allocations&&fake::text_writes==writes&&created.size()==2);
 a.identity["appearance"]="standard";list.render(page,{b,a},8,8,600);
 assert(list.card("ace0:1")==card&&card->y==80&&swatch->children.empty()&&created.size()==2);
 list.render(page,{a},8,8,600);assert(!off->live&&!list.card("external:h0")&&card->live);
 fake::del(page);list.clear();
}
// PageShell: title, rule, header actions and a scrollable body with one
// lifetime (ui/page_shell.hpp).
void page_shell_test(){
 auto*page=fake::make(fake::screen);page->w=670;page->h=340;
 PageShell shell;std::vector<std::string> pressed;shell.pressed=[&](const std::string&id){pressed.push_back(id);};
 assert(shell.open(page,0,0,670,340)&&shell.active());
 auto*root=static_cast<fake::Node*>(shell.root());auto*body=static_cast<fake::Node*>(shell.body());
 auto*title=static_cast<fake::Node*>(shell.title_label());
 assert(root->parent==page&&root->children.size()==3&&root->children[1]->h==1&&root->children[1]->y==48);
 assert(title->x==12&&title->w==670-24-128-8&&title->font_address==lv::theme::font_title);
 assert(body->parent==root&&body->x==8&&body->y==56&&body->w==670-16&&body->h==340-64&&(body->flags&16)&&body->dir==12);
 const auto writes=fake::text_writes;shell.title("About");shell.title("About");assert(title->text=="About"&&fake::text_writes==writes+1);
 shell.actions({{"close","CLOSE"},{"more","MORE",false}});
 auto*close=static_cast<fake::Node*>(shell.action("close"));
 assert(close&&close->x==670-8-128&&close->y==0&&close->w==128&&close->h==48&&close->children[0]->text=="CLOSE");
 fake::send(static_cast<fake::Node*>(shell.action("more")),7);fake::send(close,7);assert(pressed==std::vector<std::string>{"close"});
 page->flags|=1;fake::send(close,7);page->flags&=~1U;assert(pressed.size()==1); // Not on screen.
 fake::del(page);assert(!shell.active()&&!shell.root()&&!shell.body()&&!shell.action("close"));shell.close();
 // The active screen by default; the layout sets the insets and bar size.
 PageShell::Layout layout;layout.inset=16;layout.title_y=12;layout.title_height=40;layout.rule_y=60;
 layout.bar_right=16;layout.bar_y=8;layout.bar_width=132;layout.bar_caption_height=40;layout.opaque=false;
 assert(shell.open(nullptr,0,0,800,480,layout)&&static_cast<fake::Node*>(shell.root())->parent==fake::screen);
 body=static_cast<fake::Node*>(shell.body());assert(body->x==12&&body->y==68&&body->w==800-24&&body->h==480-80);
 shell.actions({{"close","CLOSE"}});close=static_cast<fake::Node*>(shell.action("close"));
 assert(close->x==800-148&&close->y==8&&close->w==132&&close->h==48);
 auto*old=static_cast<fake::Node*>(shell.root());shell.close();assert(!old->live&&!shell.active());
 // Without title, rule or body only the root and the bar remain.
 layout.title=layout.rule=layout.body=false;assert(shell.open(nullptr,0,0,800,480,layout));
 assert(!shell.title_label()&&!shell.body()&&static_cast<fake::Node*>(shell.root())->children.empty());shell.close();
 // A failed delete binding leaves nothing behind.
 page=fake::make(fake::screen);fake::fail_binding=true;assert(!shell.open(page,0,0,670,340));fake::fail_binding=false;
 assert(page->children.empty()&&!shell.active());fake::del(page);
}
// ProcedureView: one state map for every procedure (ui/procedure_view.hpp).
void procedure_view_test(){
 auto*page=fake::make(fake::screen);page->w=800;page->h=480;
 ProcedureView view;std::vector<std::string> events;
 view.stop=[&](bool now){events.push_back(now?"stop-now":"stop");};
 view.recover=[&]{events.push_back("recover");};view.acknowledged=[&]{events.push_back("ack");};
 const auto caption=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text)for(auto*p=n->parent;p;p=p->parent)if(p==page)return n.get();return static_cast<fake::Node*>(nullptr);};
 assert(view.open(page,0,0,800,480)&&view.active());
 Procedure p;p.title="Load filament - Head 2";p.view={{"steps",Json::array({{{"label","Heat nozzle"},{"state","running"}}})}};
 view.update(p);assert(caption("Load filament - Head 2")&&caption("STOP"));
 auto*stop=caption("STOP")->parent;assert(stop->w==128&&stop->h==48&&stop->x==800-8-128);
 fake::send(stop,7);assert(events==std::vector<std::string>{"stop"}&&caption("STOPPING")); // The press shows at once.
 p.state=ProcedureState::stopping;view.update(p);assert(caption("STOPPING")&&(caption("STOPPING")->parent->state&128));
 fake::send(caption("STOPPING")->parent,7);assert(events.size()==1); // Disabled.
 p.state=ProcedureState::held;view.update(p);fake::send(caption("STOP NOW")->parent,7);assert(events.back()=="stop-now");
 p.state=ProcedureState::running;p.stoppable=false;view.update(p);assert(!caption("STOP")); // Not stoppable: no STOP.
 p.state=ProcedureState::failed;p.recoverable=true;p.message="The load did not finish.";view.update(p);
 assert(caption("RECOVER")&&caption("CLOSE")&&caption("The load did not finish."));
 assert(caption("RECOVER")->parent->x<caption("CLOSE")->parent->x); // CLOSE rightmost.
 fake::send(caption("RECOVER")->parent,7);assert(events.back()=="recover"&&view.active());
 fake::send(caption("CLOSE")->parent,7);assert(events.back()=="ack"&&!view.active());
 assert(view.open(page,0,0,800,480));p.state=ProcedureState::done;assert(!view.update(p)&&!view.active()); // Done closes silently.
 fake::del(page);
 // A 64 px touch target with its caption centred in a 40 px visible bar.
 // forget() drops buttons deleted with their parent; the next set rebuilds.
 auto*parent=fake::make(fake::screen);ActionBar bar;bar.attach(parent,800,0,116,64,40);
 bar.set({ActionBar::Action("confirm","CONFIRM")});
 auto*confirm=static_cast<fake::Node*>(bar.button("confirm"));
 assert(confirm&&confirm->w==116&&confirm->h==64&&confirm->x==800-116&&confirm->children[0]->y==(40-confirm->children[0]->h)/2);
 fake::clean(parent);bar.forget();assert(!bar.button("confirm"));
 bar.set({ActionBar::Action("confirm","CONFIRM")});assert(bar.button("confirm")&&bar.button("confirm")!=confirm);
 fake::del(parent);
 // Per-action widths lay out right to left with the bar's spacing; a caption
 // box sets the caption font and a fixed inset box.
 parent=fake::make(fake::screen);ActionBar sized;sized.attach(parent,788,0,128,34,8,0);
 sized.caption_box(MyriadPro_Bold_20,4,2,4,26);
 sized.set({ActionBar::Action("begin","LOAD"),ActionBar::Action("stop","STOP",true,true,112),ActionBar::Action("close","CLOSE",true,false,104)});
 auto*begin=static_cast<fake::Node*>(sized.button("begin")),*halt=static_cast<fake::Node*>(sized.button("stop"));
 assert(begin->x==660&&begin->w==128&&halt->x==540&&halt->w==112&&!sized.button("close"));
 auto*label=halt->children[0];assert(label->x==4&&label->y==2&&label->w==104&&label->h==26&&label->font_address==MyriadPro_Bold_20);
 sized.set({ActionBar::Action("begin","LOAD"),ActionBar::Action("stop","STOP",true,true,112),ActionBar::Action("close","CLOSE",true,true,104)});
 assert(sized.button("close")&&static_cast<fake::Node*>(sized.button("close"))->x==428);
 fake::del(parent);
}
// FormPage: header actions, rows, dirty tracking and the notice line
// (ui/form_page.hpp).
void form_page_test(){
 auto*page=fake::make(fake::screen);page->w=670;page->h=340;
 FormPage form;std::vector<std::string> events;
 form.action=[&](const std::string&id){events.push_back("action:"+id);};
 form.field=[&](const std::string&id){events.push_back("field:"+id);};
 form.changed=[&](const std::string&id){events.push_back("changed:"+id);};
 unsigned deletions=0;form.deleted=[&]{++deletions;};
 const auto caption=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text)for(auto*p=n->parent;p;p=p->parent)if(p==page)return n.get();return static_cast<fake::Node*>(nullptr);};
 FormLayout layout;layout.notice_y=214;layout.notice_h=80;
 assert(form.open(page,0,0,670,340,layout)&&form.active());
 form.title("Head 4 - Nozzle");assert(caption("Head 4 - Nozzle")->w==670-20-256);
 form.actions({ActionBar::Action("save","SAVE",false),ActionBar::Action("back","BACK")});
 auto*save=caption("SAVE")->parent,*back=caption("BACK")->parent;
 assert(save->x==670-20-104&&save->w==104&&save->h==34&&back->x+104+16==save->x&&(save->state&128));
 auto*material=static_cast<fake::Node*>(form.add(FieldRow::dropdown("material","Select\nA\nB",1,160,66,490).labelled("Material",20,80,130,28)));
 auto*value=static_cast<fake::Node*>(form.add(FieldRow::value("temp","220",160,134,200)));
 auto*swatch=static_cast<fake::Node*>(form.add(FieldRow::swatch("colour",0xff009cdeU,380,134,64,64).bordered(4,lv::theme::accent,8)));
 assert(material&&value&&swatch&&caption("Material")&&caption("220")->parent==value);
 assert(swatch->background_color==0xff009cdeU&&swatch->border_width==4&&value->h>=lv::theme::min_touch);
 assert(!form.dirty());
 fake::send(material,31);material->selected=2;fake::send(material,28);
 assert(events.back()=="changed:material"&&form.dirty()&&form.selected("material")==2);
 form.baseline("material","2");assert(!form.dirty());
 form.set_text("temp","230");assert(caption("230")&&form.dirty());form.baseline("temp","230");assert(!form.dirty());
 fake::send(value,7);fake::send(swatch,7);assert(events.back()=="field:colour"&&events[events.size()-2]=="field:temp");
 form.enable_fields(false);assert(material->state&128);
 const auto before=events.size();fake::send(value,7);fake::send(material,31);fake::send(material,28);assert(events.size()==before);
 fake::send(save,7);assert(events.size()==before); // Disabled action.
 page->flags|=1;fake::send(back,7);assert(events.size()==before);page->flags&=~1U; // Hidden page.
 fake::send(back,7);assert(events.back()=="action:back");
 form.notice("Finish the print first.");assert(caption("Finish the print first.")->y==214);
 form.remove("colour");assert(!form.has("colour")&&!swatch->live);
 form.clear_rows();assert(!material->live&&!value->live&&!caption("Material")&&form.active());
 fake::del(page);assert(!form.active()&&deletions==1);
 // A body holds the rows below the header; clear_rows empties it.
 page=fake::make(fake::screen);layout=FormLayout();layout.body=true;layout.rule_y=35;
 assert(form.open(page,8,8,654,324,layout));
 auto*row=static_cast<fake::Node*>(form.add(FieldRow::option("file-1","PLA.json","",8,4,606)));
 assert(row&&row->parent!=form.root()&&row->parent->y==40&&row->h==64);
 fake::send(row,7);assert(events.back()=="field:file-1");
 auto*body=row->parent;form.clear_rows();assert(body->live&&body->children.empty());
 form.close();assert(!form.active()&&deletions==1);fake::del(page);
 // Transparent, untitled, with a scrollable body and a wrapping coloured note.
 page=fake::make(fake::screen);layout=FormLayout();layout.body=true;layout.opaque=false;layout.title=false;layout.body_scrollable=true;
 assert(form.open(page,0,0,670,340,layout)&&!form.title_label()&&form.rule());
 auto*root=static_cast<fake::Node*>(form.root());assert(root->background_opacity==0&&root->children.size()==2);
 body=static_cast<fake::Node*>(form.rows_parent());assert((body->flags&16)&&body->dir==12);
 auto*note=static_cast<fake::Node*>(form.add(FieldRow::note("summary","Long text",8,0,600,-1).wrapping().text_colour(0xffffffffU)));
 assert(note->w==600&&note->label_long_mode==0&&note->text_color==0xffffffffU&&note->text=="Long text");
 form.close();fake::del(page);
 // Default header: the page title font (PageShell's) and Bold 20 action captions.
 page=fake::make(fake::screen);layout=FormLayout();
 assert(form.open(page,0,0,670,340,layout));form.actions({{"back","BACK"}});
 assert(static_cast<fake::Node*>(form.title_label())->font_address==lv::theme::font_title&&static_cast<fake::Node*>(form.title_label())->h>=MyriadPro_Bold_24_line_height);
 assert(static_cast<fake::Node*>(form.action_button("back"))->children[0]->font_address==lv::theme::font_action);
 form.close();fake::del(page);
 // A title in its own colour.
 page=fake::make(fake::screen);layout=FormLayout();layout.title_colour=0xffffffffU;layout.title_font=MyriadPro_Regular_22;
 assert(form.open(page,0,0,670,340,layout));
 assert(static_cast<fake::Node*>(form.title_label())->text_color==0xffffffffU&&static_cast<fake::Node*>(form.title_label())->font_address==MyriadPro_Regular_22);
 form.close();fake::del(page);
}
// StockHomeStatus: header actions are an ActionBar (180x40, primary
// rightmost); the prominent STOP is the centred red button.
void home_status_actions_test(){
 StockHomeStatus status;std::vector<std::string> events;
 assert(status.show(fake::sys));
 // The card is a PageShell root: opaque card colour over the whole surface, no title or body.
 auto*card=fake::sys->children.back();
 assert(card->background_color==lv::theme::card&&card->background_opacity==255&&card->w==800&&card->h==480&&(card->flags&2));
 auto*cancel=static_cast<fake::Node*>(status.header_action("primary"));
 assert(cancel&&cancel->children[0]->text=="CANCEL"&&!status.header_action("secondary"));
 status.prompt("Raise bed for clearance","Bed raised 25 mm.","HOME Z",[&]{events.push_back("home");},
               "RAISE MORE",[&]{events.push_back("more");});
 auto*primary=static_cast<fake::Node*>(status.header_action("primary"));
 auto*secondary=static_cast<fake::Node*>(status.header_action("secondary"));
 assert(primary&&secondary&&primary->children[0]->text=="HOME Z"&&secondary->children[0]->text=="RAISE MORE");
 assert(primary->w==180&&primary->h==40&&primary->x==800-8-180&&primary->y==0);
 assert(secondary->w==180&&secondary->h==40&&secondary->x+secondary->w+8==primary->x);
 fake::send(secondary,7);fake::send(primary,7);assert((events==std::vector<std::string>{"more","home"}));
 status.prompt("Raise bed for clearance","Raising.","STOP",[&]{events.push_back("stop");},{},{},true);
 assert(!status.header_action("primary")&&!status.header_action("secondary"));
 fake::Node*stop=nullptr;
 for(auto*n:fake::sys->children.back()->children)if(!(n->flags&1)&&!n->children.empty()&&n->children[0]->text=="STOP")stop=n;
 assert(stop&&stop->w==220&&stop->h==64&&stop->x==(800-220)/2&&stop->y==(480-64)*2/3);
 assert(stop->background_color==0xffb42318U&&stop->background_opacity==255);
 fake::send(stop,7);assert(events.back()=="stop");
 status.prompt("Raise bed for clearance","Stopping.","");
 assert((stop->flags&1)&&!status.header_action("primary"));
 status.prompt("Raise bed for clearance","Waiting.","CLOSE");                  // No callback: disabled.
 auto*closing=static_cast<fake::Node*>(status.header_action("primary"));
 assert(closing&&(closing->state&128));fake::send(closing,7);assert(events.size()==3);
 status.close();assert(!status.visible());
 // Deleting the parent's children ends the view; close() is then safe.
 assert(status.show(fake::sys));fake::del(fake::sys->children.back());assert(!status.visible());status.close();
}

static void widget_tests(){
 {
  // Opacity: any colour below FF is drawn over the grey checker at its alpha.
  // A legacy "translucent" appearance without alpha is 80.
  const Json identity={{"color","#123456"},{"appearance","translucent"}};
  assert(filament_alpha(identity)==0x80&&filament_alpha(Json{{"color","#12345640"}})==0x40);
  auto tiles=filament_appearance_tiles(identity,88,48);assert(!tiles.empty());
  assert(tiles.front().colour!=tiles[1].colour);
  assert(filament_appearance_tiles(Json{{"color","#12345680"}},88,48).size()==tiles.size());
  // 0x12 at 80 over 235: (18*128+235*127+127)/255 = 126 = 0x7e.
  assert((tiles.front().colour>>16&255)==0x7eU);
  int area=0;bool first=false,last=false;
  for(const auto&t:filament_appearance_tiles(identity,71,71)){area+=t.w*t.h;first|=t.x==0&&t.y==0;last|=t.x+t.w==71&&t.y+t.h==71;}
  assert(area==71*71&&first&&last); // Full cells reach every edge; LVGL masks them.
  auto*mask=fake::make(nullptr);clip_appearance(mask,32767);assert(mask->clip_corner&&mask->radius==32767);fake::del(mask);
  assert(filament_appearance_tiles(Json{{"color","#123456"}},88,48).empty());
  assert(filament_appearance_tiles(Json{{"color","#123456ff"}},88,48).empty());
  // #RRGGBB00 is clear: the plain checker, like openACE transparent.
  for(const auto&t:filament_appearance_tiles(Json{{"color","#ff000000"}},88,48))assert(t.colour==0xffebebebU||t.colour==0xff9b9b9bU);
  assert(filament_clear(Json{{"color","#ff000000"}})&&!filament_clear(Json{{"color","#ff000001"}}));
  // Gradient and co-extrusion stops carry their own opacity.
  const Json stripes={{"color","#ff0000"},{"appearance","co-extrusion"},{"additional_colors",{"#0000ff00"}}};
  const auto striped=filament_appearance_tiles(stripes,88,48);
  bool solid_red=false,clear_right=true;
  for(const auto&t:striped){if(t.x+t.w<=44&&t.colour==0xffff0000U)solid_red=true;if(t.x>=48&&t.colour!=0xffebebebU&&t.colour!=0xff9b9b9bU)clear_right=false;}
  assert(solid_red&&clear_right);
  assert(filament_appearance_tiles(Json{{"color","#ff0000"},{"appearance","co-extrusion"},{"additional_colors",{"#0000ff"}}},88,48).size()==2);
  // Colour text: 7 or 9 characters; captions in plain words.
  assert(filament_colour_text("#A0b0C0")&&filament_colour_text("#a0b0c080")&&!filament_colour_text("#a0b0c0f")&&!filament_colour_text("a0b0c080"));
  assert(filament_colour_hex(0xff0000,255)=="#ff0000"&&filament_colour_hex(0xff0000,0x80)=="#ff000080"&&filament_colour_hex(0xff0000,0)=="#ff000000");
  assert(filament_colour_caption(Json{{"color","#ff000080"}})=="#ff0000 · Translucent 50%");
  assert(filament_colour_caption(Json{{"color","#ff0000"}})=="#ff0000"&&filament_colour_caption(Json{{"color","#ff000000"}})=="Clear");
  {Json legacy={{"color","#123456"},{"appearance","translucent"}};filament_migrate_translucent(legacy);
   assert(legacy["appearance"]=="standard"&&legacy["color"]=="#12345680");}
  {std::uint32_t rgb=0;assert(stock_rgb("#12345680",rgb)&&rgb==0xff123456U);}
 }
 {
  // Clear filament (openACE transparent): the untinted grey checker over any
  // recorded RGB or appearance, drawn by every TileArt tile and SlotCard.
  const Json clear={{"color","#FF0000"},{"transparent",true},{"appearance","gradient"},{"additional_colors",{"#00FF00"}}};
  const auto tiles=filament_appearance_tiles(clear,88,48);
  int area=0;for(const auto&t:tiles){area+=t.w*t.h;assert(t.colour==0xffebebebU||t.colour==0xff9b9b9bU);}
  assert(area==88*48&&tiles.front().colour!=tiles[1].colour&&filament_clear(clear));
  assert(filament_appearance_tiles(Json{{"color","#FF0000"},{"transparent",false}},88,48).empty());
  assert(filament_appearance_tiles(Json{{"color","#FF0000"}},88,48).empty());
  auto*parent=fake::make(nullptr);KeyedTree tree;tree.begin_frame();
  const auto drawn=TileArt::tiles(tree,parent,"tiles",clear,0,0,151,92,0);
  assert(!drawn.empty()&&parent->children.size()==1&&parent->children[0]->clip_corner);
  int covered=0;for(auto*tile:parent->children[0]->children){covered+=tile->w*tile->h;assert(tile->background_color==0xffebebebU||tile->background_color==0xff9b9b9bU);}
  assert(covered==151*92&&TileArt::ink_on(TileArt::mean_rgb(drawn,0xffff0000U))==TileArt::dark_ink);
  tree.begin_frame();TileArt::spool(tree,parent,"spool",0,0,60,clear,true);
  fake::Node*core_tiles=nullptr;for(const auto&node:fake::nodes)if(node->live&&node->parent&&node->parent->parent==parent&&node->w==12&&node->clip_corner)core_tiles=node.get();
  assert(core_tiles&&!core_tiles->children.empty()&&core_tiles->children[0]->background_color==0xffebebebU);
  fake::del(parent);
  auto*page=fake::make(fake::screen);SlotList list;SlotCard::Model m;m.key="ace0:2";m.title="A3";m.identity=clear;
  list.render(page,{m},8,8,600);
  auto*swatch=static_cast<fake::Node*>(list.card("ace0:2"))->children[1];
  assert(swatch->children.size()==1&&swatch->children[0]->children[0]->background_color==0xffebebebU);
  fake::del(page);list.clear();
 }
 {auto*button=fake::make(nullptr);auto*caption=fake::make(button);button->w=130;button->h=54;button->pending_layout=true;
 wmp_ui::native::center_button_caption(button,caption,"Choose source");
 assert(!button->pending_layout&&caption->w>0&&caption->h==MyriadPro_Bold_20_line_height);
 button->h=64;center_button_caption(button,caption,"Confirm",40);
 assert(caption->h==25&&caption->y==(40-25)/2);
 }


 {
  // Every offered colour is RGB, selectable, and fits the smallest supported
  // stock content area. Cancel/hidden-page events never modify the draft.
  auto*page=fake::make(fake::screen);page->w=640;page->h=360;
  SolidColourPicker picker;std::string selected;unsigned picks=0,cancels=0;
  picker.chosen=[&](const std::string&colour){selected=colour;++picks;};
  picker.cancelled=[&](){++cancels;};
  std::set<std::string>colours;
  for(unsigned i=0;i<kFilamentSolidColourCount;++i){
   std::uint32_t rgb=0;assert(stock_rgb(filament_solid_colour(i),rgb));
   assert(colours.insert(filament_solid_colour(i)).second);
   assert(picker.show(page,filament_solid_colour(i)));
   auto*modal=static_cast<fake::Node*>(picker.modal());
   std::vector<fake::Node*>swatches;
   for(auto*child:modal->children)if(child->background_color==rgb&&child->y==280)swatches.push_back(child);
   unsigned shades=0;for(auto*child:modal->children)if(child->y==280)++shades;assert(shades==7);
   assert(swatches.size()==1);auto*swatch=swatches.front();
   assert(swatch->w>=lv::theme::min_touch&&swatch->h>=48&&swatch->x>=0&&swatch->y>=60&&swatch->x+swatch->w<=page->w&&swatch->y+swatch->h<=page->h);
   page->flags|=1;fake::send(swatch,7);assert(picks==i);page->flags&=~1U;
   fake::send(swatch,7);assert(picks==i+1&&selected==filament_solid_colour(i)&&!picker.modal());
  }
  assert(kFilamentSolidColourCount==70&&!filament_solid_colour(70));
  assert(picker.show(page,"#ffffff"));
  auto*families=static_cast<fake::Node*>(picker.modal());fake::Node*blue_family=nullptr;
  for(auto*child:families->children)for(auto*label:child->children)if(label->text=="Blue")blue_family=child;
  assert(blue_family);fake::send(blue_family,7);assert(picks==70&&picker.modal());
  fake::Node*blue=nullptr;for(auto*child:families->children)if(child->y==280&&child->background_color==0xff009cdeU)blue=child;
  assert(blue&&blue->w>=lv::theme::min_touch&&blue->h>=48);
  fake::Node*violet_family=nullptr,*pink_family=nullptr,*teal_family=nullptr;unsigned family_count=0;
  for(auto*child:families->children)if(child->y==56||child->y==126){
   ++family_count;assert(child->w>=110&&child->h>=60);
   for(auto*caption:child->children){if(caption->text=="Violet")violet_family=child;if(caption->text=="Pink /\nmagenta")pink_family=child;if(caption->text=="Teal /\ncyan")teal_family=child;}
  }
  assert(family_count==10&&violet_family&&pink_family&&teal_family);
  fake::send(violet_family,7);assert(picks==70);
  for(auto*child:families->children)if(child->y==280)assert(child->background_color!=0xffe10098U);
  fake::send(pink_family,7);assert(picks==70);bool magenta=false;
  for(auto*child:families->children)if(child->y==280&&child->background_color==0xffe10098U)magenta=true;
  assert(magenta);picker.close();

  // Pure primaries and secondaries, and the stock black, are offered in their own family,
  // and fit finger-sized on the 800 px screen.
  {
   struct Pure{const char*colour;const char*family;};
   const Pure pure[]={{"#ff0000","Red"},{"#00ff00","Green"},{"#0000ff","Blue"},{"#ffff00","Yellow"},
    {"#00ffff","Teal / cyan"},{"#ff00ff","Pink / magenta"},{"#0c0809","Neutral"}};
   assert(SolidColourPicker::family_of(kFilamentSolidColourCount-1)==9);
   for(unsigned i=0;i<kFilamentSolidColourCount;++i)assert(std::string(filament_solid_colour(i))!="#000000");
   // Neighbouring shades differ visibly (CIE76 delta E of at least 11.5) and
   // each family runs light to dark.
   auto lab=[](const char*hex){
    std::uint32_t rgb=0;assert(stock_rgb(hex,rgb));
    auto lin=[](double c){c/=255.0;return c>0.04045?std::pow((c+0.055)/1.055,2.4):c/12.92;};
    const double r=lin((rgb>>16)&255),g=lin((rgb>>8)&255),b=lin(rgb&255);
    auto f=[](double t){return t>0.008856?std::cbrt(t):7.787*t+16.0/116.0;};
    const double x=f((0.4124*r+0.3576*g+0.1805*b)/0.95047),y=f(0.2126*r+0.7152*g+0.0722*b),z=f((0.0193*r+0.1192*g+0.9505*b)/1.08883);
    return std::array<double,3>{{116*y-16,500*(x-y),200*(y-z)}};
   };
   for(unsigned f=0;f<10;++f)for(unsigned i=f*kFilamentSolidShades;i+1<(f+1)*kFilamentSolidShades;++i){
    const auto a=lab(filament_solid_colour(i)),b=lab(filament_solid_colour(i+1));
    assert(std::sqrt((a[0]-b[0])*(a[0]-b[0])+(a[1]-b[1])*(a[1]-b[1])+(a[2]-b[2])*(a[2]-b[2]))>=11.5);
    assert(a[0]+0.5>=b[0]);
   }
   auto*wide=fake::make(fake::screen);wide->w=800;wide->h=480;
   for(const auto&p:pure){
    unsigned index=kFilamentSolidColourCount;
    for(unsigned i=0;i<kFilamentSolidColourCount;++i)if(std::string(filament_solid_colour(i))==p.colour)index=i;
    assert(index<kFilamentSolidColourCount);
    assert(std::string(SolidColourPicker::family_label(SolidColourPicker::family_of(index)))==p.family);
    std::uint32_t rgb=0;assert(stock_rgb(p.colour,rgb));
    assert(picker.show(wide,p.colour));auto*shown=static_cast<fake::Node*>(picker.modal());
    fake::Node*swatch=nullptr;
    for(auto*child:shown->children)if(child->y==280&&child->background_color==rgb)swatch=child;
    assert(swatch&&swatch->w>=lv::theme::min_touch&&swatch->h>=lv::theme::min_touch&&swatch->x+swatch->w<=wide->w);
    picker.close();
   }
   fake::del(wide);
  }

  assert(picker.show(page,"#123456"));auto*modal=static_cast<fake::Node*>(picker.modal());
  fake::Node*cancel=nullptr;for(auto*child:modal->children)for(auto*label:child->children)if(label->text=="CANCEL")cancel=child;
  assert(cancel&&cancel->background_opacity==0&&cancel->border_width==0);fake::send(cancel,7);assert(cancels==1&&picks==70&&!picker.modal());
  assert(picker.show(page,"#ffffff"));fake::del(page);assert(!picker.modal());
 }
 {
  // Opacity slider (WM-74): Clear 00 .. Solid FF under the families, snaps
  // at 00/80/FF, free values between; the shades follow it over the checker
  // and a shade tap returns #RRGGBBAA (#RRGGBB when solid).
  auto*page=fake::make(fake::screen);page->w=695;page->h=357;
  SolidColourPicker picker;std::string selected;picker.chosen=[&](const std::string&c){selected=c;};
  const auto live_text=[&](const std::string&text){for(const auto&n:fake::nodes)if(n->live&&n->text==text&&lv::shown_chain(n.get()))return n.get();return static_cast<fake::Node*>(nullptr);};
  const auto shade=[&](std::uint32_t rgb){auto*m=static_cast<fake::Node*>(picker.modal());for(auto*c:m->children)if(c->y==280&&c->background_color==rgb)return c;return static_cast<fake::Node*>(nullptr);};
  const auto tiles_under=[](fake::Node*swatch){unsigned n=0;for(auto*mask:swatch->children)if(!(mask->flags&1))for(auto*t:mask->children)if(t->live)++n;return n;};
  // Solid red: no checker, readout "Solid · 100%", no heading.
  assert(picker.show(page,"#ff0000"));
  assert(picker.alpha()==0xff&&live_text("Solid · 100%")&&live_text("Clear")&&live_text("Solid")&&!live_text("Choose a colour family"));
  auto*red=shade(0xffff0000U);assert(red&&red->border_width==4&&tiles_under(red)==0);
  auto&slider=picker.opacity();auto*touch=static_cast<fake::Node*>(slider.touch_area());auto*thumb=static_cast<fake::Node*>(slider.thumb_object());
  assert(touch&&touch->h==64&&thumb->w==40&&thumb->h==40&&touch->y+touch->h<=280&&touch->y>=126+64);
  // Translucent red from the colour: thumb at the middle, shades over the checker.
  assert(picker.show(page,"#ff000080"));
  auto&s2=picker.opacity();touch=static_cast<fake::Node*>(s2.touch_area());thumb=static_cast<fake::Node*>(s2.thumb_object());
  assert(picker.alpha()==0x80&&live_text("Translucent · 50%"));
  red=shade(0xffff0000U);assert(red&&tiles_under(red)>0);
  // Drag: a press sets the value; within 8 of a mark it snaps.
  fake::screen_coords=true;
  short track[4];{auto*track_node=static_cast<fake::Node*>(nullptr);for(auto*c:static_cast<fake::Node*>(picker.modal())->children)if(c->h==16&&c->y==236)track_node=c;assert(track_node);fake::coords(track_node,track);}
  const int track_w=track[2]-track[0]+1;
  const auto press=[&](int code,int offset){fake::touch_point[0]=short(track[0]+offset);fake::touch_point[1]=short(track[1]+8);fake::send(touch,code);};
  press(1,track_w/4);assert(picker.alpha()==unsigned((track_w/4*255+track_w/2)/track_w)&&picker.alpha()!=0x80);
  press(2,track_w/2+3);assert(picker.alpha()==0x80);                   // Snapped to 80.
  press(2,-40);assert(picker.alpha()==0&&live_text("Clear · 0%"));     // Past the end: Clear.
  press(8,-40);
  // At Clear every shade is the plain checker; unselected ones keep a 4 px ring.
  auto*pale=shade(0xffffd6d6U);assert(pale&&tiles_under(pale)>0);
  {bool ring=false;for(auto*mask:pale->children)if(!(mask->flags&1)&&mask->x==4&&mask->y==4)ring=true;assert(ring);}
  fake::send(pale,7);assert(selected=="#ffd6d600");
  assert(picker.show(page,"#ff000000"));red=shade(0xffff0000U);assert(red&&red->border_width==4&&picker.alpha()==0);
  fake::send(red,7);assert(selected=="#ff000000");                     // The shade is kept at Clear.
  assert(picker.show(page,"#ff0000"));
  auto&s3=picker.opacity();touch=static_cast<fake::Node*>(s3.touch_area());
  {short t[4];for(auto*c:static_cast<fake::Node*>(picker.modal())->children)if(c->h==16&&c->y==236)fake::coords(c,t);std::copy(t,t+4,track);}
  press(1,track_w/2-5);press(8,track_w/2-5);assert(picker.alpha()==0x80);
  fake::send(shade(0xffff0000U),7);assert(selected=="#ff000080");
  // Hidden page: presses change nothing.
  assert(picker.show(page,"#ff0000"));touch=static_cast<fake::Node*>(picker.opacity().touch_area());
  {short t[4];for(auto*c:static_cast<fake::Node*>(picker.modal())->children)if(c->h==16&&c->y==236)fake::coords(c,t);std::copy(t,t+4,track);}
  page->flags|=1;press(1,0);assert(picker.alpha()==0xff);page->flags&=~1U;
  // Snapping and the readout text.
  assert(OpacitySlider::snapped(7)==0&&OpacitySlider::snapped(9)==9&&OpacitySlider::snapped(121)==128&&OpacitySlider::snapped(250)==255&&OpacitySlider::snapped(200)==200);
  assert(OpacitySlider::readout_text(0)=="Clear · 0%"&&OpacitySlider::readout_text(128)=="Translucent · 50%"&&OpacitySlider::readout_text(255)=="Solid · 100%");
  fake::screen_coords=false;picker.close();
  // The page goes away under an open picker (printer check, dev-preview-20):
  // the slider and the shade masks forget their objects, so the next close()
  // or show() never deletes an object that reused a freed address.
  {auto*host=fake::make(fake::screen);host->w=695;host->h=357;
   assert(picker.show(host,"#ff000080")&&picker.opacity().active());
   fake::del(host);
   assert(!picker.opacity().active()&&!picker.opacity().touch_area()&&!picker.opacity().thumb_object()&&!picker.modal());
   const auto live=fake::nodes.size();picker.close();assert(fake::nodes.size()==live);
   assert(picker.show(page,"#ff000080")&&picker.opacity().active());picker.close();}
  {auto*host=fake::make(fake::screen);AppearanceMask mask;
   mask.render(host,Json{{"color","#ff000080"}},0,0,40,40,8);assert(mask.object());
   fake::del(host);assert(!mask.object());}
  fake::del(page);
 }

 {
  // LVGL child coordinates start at the parent's border/content origin.
  // Compare physical centres, rather than just mirroring a position literal.
  auto*page=fake::make(fake::screen);
  auto row=StockOptionRow::create(page,"Wire brush","Clean each nozzle",0,0,600);
  auto*dot=static_cast<fake::Node*>(row.dot);assert(dot&&dot->parent);
  auto*ring=dot->parent;
  assert(2*(ring->border_width+dot->x)+dot->w==ring->w);
  assert(2*(ring->border_width+dot->y)+dot->h==ring->h);
  row.select(true);assert(!(dot->flags&1));row.select(false);assert(dot->flags&1);
  row.close();fake::del(page);
 }

 {
  const auto view=print_preparation_view({{"print_preparation",{{"phase","file"},
    {"steps",Json::array({{{"phase","file"},{"label","Prepare print file"}}})},
    {"file_progress",{{"bytes",80},{"total",200}}}}}});
  assert(view.at("value")=="File checked: 40%");
  assert(view.at("steps").at(0).at("state")=="running");
 }

 {
  // Stock page_to schedules construction: sidebar selection must survive
  // beyond the navigation callback, until the actual menu builder runs.
  wmp_openace::original_page.store(&fake::page_route);
  wmp_openace::original_sidebar.store(&fake::menu);
  wmp_openace::unified_page_to("camera_page");
  wmp_openace::unified_sidebar(nullptr,2);assert(fake::menu_selection==1);
  wmp_openace::unified_page_to("move_page");
  wmp_openace::unified_sidebar(nullptr,2);assert(fake::menu_selection==2);
  wmp_openace::original_page.store(nullptr);wmp_openace::original_sidebar.store(nullptr);
  StockNavigationTabs tabs;unsigned tools=0,videos=0;
  tabs.tools=[&]{++tools;};tabs.video=[&]{++videos;};
  auto*page=fake::make(fake::screen);std::array<void*,5>buttons{};
  for(auto&button:buttons){button=fake::make(page);fake::make_label(button);
   fake::bind(button,reinterpret_cast<void(*)(void*)>(stock_menu_event),1,nullptr);}
  tabs.settings(buttons);tabs.settings(buttons);
  auto*tool=static_cast<fake::Node*>(buttons[2]);
  assert(tool->children[0]->text=="Tools"&&tool->callbacks.size()==1);
  assert(static_cast<fake::Node*>(buttons[1])->callbacks.size()==1);
  fake::send(tool,1);assert(tools==0); // Original pressed handler was removed.
  fake::send(tool,7);assert(tools==1);
  tool->state|=128;fake::send(tool,7);assert(tools==1);tool->state&=~128U;
  page->flags|=1;fake::send(tool,7);assert(tools==1);page->flags&=~1U;
  auto*files=fake::make(fake::screen);std::array<void*,3>file_buttons{};
  for(auto&button:file_buttons)button=fake::make(files);
  static_cast<fake::Node*>(file_buttons[1])->flags|=1;
  fake::video_translation="Vidéo";tabs.files(file_buttons,false);
  auto*video=files->children.back();assert(video->x==280&&video->w==135&&video->h==45);
  assert(video->children[0]->text=="Vidéo"&&fake::style_resets==1);fake::video_translation="Video";
  fake::send(video,7);assert(videos==1);
  const auto allocations=fake::nodes.size();tabs.refresh();assert(fake::nodes.size()==allocations);
  static_cast<fake::Node*>(file_buttons[1])->flags&=~1U;tabs.refresh();assert(video->x==420);
  static_cast<fake::Node*>(file_buttons[1])->flags|=1;tabs.refresh();assert(video->x==280);
  auto*camera=fake::make(fake::screen);for(auto&button:file_buttons)button=fake::make(camera);
  tabs.files(file_buttons,true);auto*selected=camera->children.back();assert(selected->state&128);
  fake::send(selected,7);assert(videos==1);
  fake::del(files);fake::del(camera);fake::del(page);tabs.refresh();
 }
}
