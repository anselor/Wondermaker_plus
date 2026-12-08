// Part of native_lifecycle.cpp (included there, one translation unit).
// Geometry and press handling of the identification panel, the openACE print
// notice, the pause prompt card and the RunningNow list and dialog.
static fake::Node*overlay_text(fake::Node*root,const std::string&text){
 for(const auto&n:fake::nodes)if(n->live&&n->text==text)for(auto*p=n->parent;p;p=p->parent)if(p==root)return n.get();
 return nullptr;
}
static void overlay_box_at(int line,fake::Node*n,int x,int y,int w,int h){
 if(!n||n->x!=x||n->y!=y||n->w!=w||n->h!=h){std::cerr<<"overlay_box line "<<line<<": ";if(n)std::cerr<<n->x<<","<<n->y<<","<<n->w<<","<<n->h;else std::cerr<<"missing";std::cerr<<" want "<<x<<","<<y<<","<<w<<","<<h<<"\n";assert(false);}
}
#define overlay_box(...) overlay_box_at(__LINE__,__VA_ARGS__)

// FormPage options: title colour, fixed rule width, scrolling body and a
// paragraph row that wraps at a fixed width.
static void form_page_options_test(){
 auto*page=fake::make(fake::screen);FormPage form;FormLayout layout;
 layout.title_colour=0xfff4ba67U;layout.rule_w=300;layout.body=true;layout.body_scrollable=true;
 assert(form.open(page,0,0,600,300,layout));form.title("Options");
 auto*title=overlay_text(page,"Options");assert(title&&title->text_color==0xfff4ba67U);
 fake::Node*rule=nullptr,*body=nullptr;
 for(auto*c:static_cast<fake::Node*>(form.root())->children){if(c->h==1)rule=c;if(c==form.rows_parent())body=c;}
 assert(rule&&rule->w==300&&body&&(body->flags&16));
 auto*text=static_cast<fake::Node*>(form.add(FieldRow::paragraph("text","Wrapped text",0,4,218)));
 assert(text&&text->parent==body&&text->x==0&&text->y==4&&text->w==218&&text->h==480&&text->label_long_mode==0);
 assert(text->text=="Wrapped text"&&text->font_address==lv::theme::font_body&&text->text_color==lv::theme::text);
 FormLayout plain;assert(form.open(page,0,0,600,300,plain));
 for(auto*c:static_cast<fake::Node*>(form.root())->children)if(c->h==1)assert(c->w==600-2*plain.rule_x);
 fake::del(page);assert(!form.active());
}

// ConfirmDialog: a hidden primary ignores presses; attempt() decides whether
// a confirmation closes the dialog.
static void confirm_dialog_options_test(){
 ConfirmDialog dialog;unsigned confirmed=0,attempts=0;bool accept=false;
 dialog.confirmed=[&]{++confirmed;};dialog.attempt=[&]{++attempts;return accept;};
 ConfirmDialog::Options options;options.title="Title";options.body="Body";options.primary="GO";options.centered=false;
 assert(dialog.show(fake::screen,options)&&dialog.primary_shown());
 auto*go=overlay_text(fake::screen,"GO")->parent;
 dialog.set_primary_shown(false);assert(!dialog.primary_shown()&&(go->flags&1));
 fake::send(go,7);assert(attempts==0&&confirmed==0&&dialog.active());
 dialog.set_primary_shown(true);assert(!(go->flags&1));
 fake::send(go,7);assert(attempts==1&&confirmed==0&&dialog.active());
 accept=true;fake::send(go,7);assert(attempts==2&&confirmed==1&&!dialog.active());
 // A middle action: three equal actions in one row, gated by middle_attempt().
 unsigned middles=0,dismissed=0;bool middle_ok=false;
 dialog.middle_attempt=[&]{return middle_ok;};dialog.middle_confirmed=[&]{++middles;};dialog.dismissed=[&]{++dismissed;};
 options.middle="MID";assert(dialog.show(fake::screen,options));
 auto*mid=overlay_text(fake::screen,"MID")->parent;auto*card=mid->parent;const int third=(card->w-48)/3;
 overlay_box(overlay_text(fake::screen,"GO")->parent,16,card->h-72,third,56);overlay_box(mid,24+third,card->h-72,third,56);
 overlay_box(overlay_text(fake::screen,"CANCEL")->parent,32+2*third,card->h-72,third,56);
 fake::send(mid,7);assert(middles==0&&dialog.active());
 dialog.set_middle_enabled(false);middle_ok=true;fake::send(mid,7);assert(middles==0&&dialog.active()&&(mid->state&128));
 dialog.set_middle_enabled(true);fake::send(mid,7);assert(middles==1&&confirmed==1&&dismissed==0&&!dialog.active());
 // Without it the two-action layout is unchanged.
 options.middle.clear();assert(dialog.show(fake::screen,options)&&!overlay_text(fake::screen,"MID"));
 auto*go2=overlay_text(fake::screen,"GO")->parent;overlay_box(go2,16,go2->parent->h-72,go2->parent->w/2-24,56);
 dialog.close();
}

// Status glyphs and LayerPopup (ui/status_glyph.hpp, ui/layer_popup.hpp).
static void layer_popup_glyph_test(){
 auto*bar=fake::make(fake::screen);
 auto*hit=static_cast<fake::Node*>(glyph::hit_area(bar,10,0,60,55));
 assert(hit&&(hit->flags&2)&&!(hit->flags&16)&&hit->background_opacity==0);overlay_box(hit,10,0,60,55);
 assert(glyph::spool(hit,14,11)&&hit->children.size()==2);
 for(auto*c:hit->children)assert(!(c->flags&2)&&c->background_color==lv::theme::text);
 assert(glyph::mesh(hit,0,0)&&glyph::toolhead(hit,0,0)&&glyph::busy(hit,0,0)&&hit->children.size()==2+9+3+3);
 fake::del(bar);
 assert(LayerPopup::system_layer()==fake::sys);
 fake::sys->flags|=1;assert(!LayerPopup::system_layer());fake::sys->flags&=~1U;
 LayerPopup popup;std::vector<std::string> pressed;popup.pressed=[&](const std::string&id){pressed.push_back(id);};
 assert(popup.open(fake::sys)&&popup.active());
 auto*root=static_cast<fake::Node*>(popup.root());overlay_box(root,0,0,800,480);
 assert(root->background_color==LayerPopup::dim&&root->background_opacity==LayerPopup::dim_opacity);
 auto*panel=static_cast<fake::Node*>(popup.panel(root,100,100,300,200,lv::theme::card));
 auto*row=static_cast<fake::Node*>(popup.row(panel,"row",4,4,292,60,lv::theme::panel));
 auto*ok=static_cast<fake::Node*>(popup.action(panel,"ok","OK",4,130,140,64,lv::theme::accent));
 auto*label=static_cast<fake::Node*>(popup.label(row,"Row",56,16,200,30,lv::theme::font_large,1));
 assert(panel&&row&&ok&&label&&(panel->flags&2)&&popup.object("ok")==ok);
 overlay_box(overlay_text(root,"OK"),0,20,140,28);assert(label->label_long_mode==1&&label->font_address==lv::theme::font_large);
 fake::send(panel,7);fake::send(row,7);fake::send(ok,7);
 assert((pressed==std::vector<std::string>{"row","ok"})&&popup.active());
 fake::send(root,7);assert(!popup.active()&&!root->live&&pressed.size()==2);
 assert(popup.open(fake::sys));fake::del(popup.root());assert(!popup.active()&&!popup.object("ok"));
}

static void identification_geometry_test(){
 for(const bool setup:{false,true}){
  StockIdentification view;auto*page=fake::make(fake::screen);unsigned submits=0,backs=0;
  if(!setup){page->y=55;page->h=425;} // The stock page below the status bar.
  view.submit=[&]{++submits;};view.back=[&]{++backs;};view.created(page,setup);
  Json state={{"fresh",true},{"identification",{{"steps",Json::array({{{"label","Identify Head 1"},{"state","active"}}})}}}};
  view.update(state,"Identifying heads",true,false);
  auto*title=overlay_text(page,"Extruder Setup");assert(title);auto*panel=title->parent;
  if(setup)overlay_box(panel,0,0,800,480);else overlay_box(panel,90,55,695,357);
  overlay_box(title,12,10,436,30);
  assert(panel->background_color==0xff3c3f41U&&panel->background_opacity==255);
  overlay_box(overlay_text(page,"START")->parent,setup?680:580,0,110,40);
  if(!setup)overlay_box(overlay_text(page,"BACK")->parent,460,0,110,40);
  else assert(!overlay_text(page,"BACK"));
  fake::Node*rule=nullptr;for(auto*c:panel->children)if(c->h==1)rule=c;
  overlay_box(rule,12,40,676,1);assert(rule->background_color==0xff606060U);
  overlay_box(overlay_text(page,"Identifying heads"),12,48,670,65);
  overlay_box(overlay_text(page,"Identify Head 1"),20,116,660,28);
  fake::send(overlay_text(page,"START")->parent,7);assert(submits==1);
  if(!setup){fake::send(overlay_text(page,"BACK")->parent,7);assert(backs==1);}
  fake::del(page);
 }
}

static void openace_print_notice_test(){
 OpenAcePrintNotice notice;notice.navigation("main_page");
 Json data={{"fresh",true},{"session","s"},{"openace_print_notice","Slot 2 is running out."},{"openace_print_notice_head","h1"}};
 notice.update(data,true);
 auto*title=overlay_text(fake::screen,"Filament running out \xc2\xb7 Head 2");assert(title);
 auto*root=title->parent;overlay_box(root,116,172,248,198);
 assert(root->background_color==lv::theme::card&&root->background_opacity==255&&root->parent==fake::screen);
 overlay_box(title,10,8,228,25);assert(title->text_color==0xfff4ba67U&&title->font_address==MyriadPro_Regular_16);
 auto*message=overlay_text(root,"Slot 2 is running out.");assert(message&&message->x==0&&message->y==0&&message->w==218);
 assert(message->font_address==MyriadPro_Regular_16&&message->text_color==lv::theme::text&&message->label_long_mode==0);
 overlay_box(message->parent,10,40,228,120);assert(message->parent->flags&16);
 auto*dismiss=overlay_text(root,"DISMISS")->parent;overlay_box(dismiss,142,160,100,36);
 const auto count=fake::nodes.size();notice.update(data,true);assert(fake::nodes.size()==count);
 fake::send(dismiss,7);assert(!root->live);
 notice.update(data,true);assert(!overlay_text(fake::screen,"Slot 2 is running out."));
 data["openace_print_notice"]="Slot 3 is running out.";notice.update(data,true);
 assert(overlay_text(fake::screen,"Slot 3 is running out."));
 notice.navigation("print_page");assert(!overlay_text(fake::screen,"Slot 3 is running out."));
}

static void running_now_geometry_test(){
 RunningNowView view;unsigned saved=0;view.save=[&]{++saved;};
 assert(view.show_save_dialog());
 auto*message=overlay_text(fake::sys,"Save calibration results?\n\nSave writes them to the printer settings and restarts the printer firmware. "
  "Discard restores the saved bed mesh without a restart; other results stay until the next restart.");
 assert(message);overlay_box(message,20,16,480,180);
 // Centred in the tab pane, on the system layer.
 auto*panel=message->parent;overlay_box(panel,87,28,520,300);assert(panel->background_color==lv::theme::card);
 auto*backdrop=panel->parent;overlay_box(backdrop,90,110,695,357);
 assert(backdrop->parent==fake::sys&&backdrop->background_color==0xff000000U&&backdrop->background_opacity==96);
 overlay_box(overlay_text(fake::sys,"Save")->parent,20,220,230,64);
 overlay_box(overlay_text(fake::sys,"Discard")->parent,270,220,230,64);
 fake::send(panel,7);assert(view.dialog_shown());
 fake::send(backdrop,7);assert(!view.dialog_shown()&&saved==0);
 assert(view.show_save_dialog(false));
 overlay_box(overlay_text(fake::sys,"Save")->parent,145,220,230,64);assert(!overlay_text(fake::sys,"Discard"));
 view.close_dialog();
 RunningNow r;r.begin();r.running("a","First","filament");r.save("b","Second","head");r.end();
 auto*bar=fake::make(fake::screen);bar->w=800;bar->h=55;view.update(r,bar);
 view.tapped("");assert(view.list_shown());
 auto*label=overlay_text(fake::sys,"Second");overlay_box(label,56,16,256,30);assert(label->label_long_mode==1);
 auto*row=label->parent;overlay_box(row,4,68,352,60);overlay_box(row->parent,335,0,360,136);
 overlay_box(row->parent->parent,90,110,695,357);assert(row->parent->parent->parent==fake::sys);
 bool mark=false;for(auto*c:row->children)if(c->background_color==RunningNowView::save_colour){overlay_box(c,322,23,14,14);mark=true;}
 assert(mark);
 view.close_list();fake::del(bar);
}

static void overlay_tests(){
 form_page_options_test();
 confirm_dialog_options_test();
 layer_popup_glyph_test();
 identification_geometry_test();
 openace_print_notice_test();
 running_now_geometry_test();
}
