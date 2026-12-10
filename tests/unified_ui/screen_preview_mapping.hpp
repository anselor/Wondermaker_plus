// SPDX-License-Identifier: GPL-3.0-or-later
// Part of screen_preview.cpp (included there, one translation unit).
// Print mapping cards, the source chooser and the Filament tab trays, drawn
// by the production views (StockPreviewRows/MappingCards, SlotTrays,
// StockFilamentNative/StockAceFilaments with FilamentTrays) from openACE
// data projected by project(). Scenarios "mapping-cards" and "filament-trays".
namespace mapping_preview {

// openACE ui (openace_ui.slot_at_hub.json reshaped): two ACE units (A, B),
// four heads; A4 is held at the hub, A3 and B4 are empty, Head 4 is hand-fed.
inline Json design_ui(const std::string&root){
 std::ifstream in(root+"tests/fixtures/openace/openace_ui.slot_at_hub.json");Json ui;in>>ui;
 ui["heads"]=Json::array();
 const char*loaded[][3]={{"h0","#f4f4f0","ace0:0"},{"h1","#00CCCC","ace0:1"},{"h2","#202020","ace1:1"},{"h3","#e05050","external:h3"}};
 for(const auto&h:loaded){
  Json head={{"can",Json::array({"unload"})},{"color",h[1]},{"feed",std::string(h[0])=="h3"?"direct":"unit"},{"id",h[0]},
   {"material",std::string(h[0])=="h2"?"PETG":"PLA"},{"name",""},{"sensor",true},{"source",h[2]},
   {"source_label",Json()},{"state","loaded"},{"temp",220},{"vendor",std::string(h[0])=="h1"?"ELEGOO":"Generic"}};
  ui["heads"].push_back(head);
 }
 auto&a=ui["units"][0];a["name"]="ACE A";
 a["slots"][0]={{"color","#f4f4f0"},{"head","h0"},{"index",0},{"label","A1"},{"material","PLA"},{"name","PLA White"},{"position","rest"},{"present",true},{"temp",210},{"vendor","Generic"}};
 a["slots"][1]["head"]="h1";a["slots"][1]["material"]="PETG";
 a["slots"][3]={{"color","#3060d0"},{"head","h1"},{"index",3},{"label","A4"},{"material","PLA"},{"name","PLA Blue"},{"position","hub"},{"present",true},{"temp",210},{"vendor","Polymaker"}};
 Json b={{"connected",true},{"dryer",true},{"id","ace1"},{"label","B"},{"name","ACE B"},{"slots",Json::array()}};
 const char*bs[][4]={{"#e03030","PLA","h0","1"},{"#202020","PETG","h2","1"},{"#40a040","PLA","h1","1"},{"","","","0"}};
 for(int i=0;i<4;++i)b["slots"].push_back({{"color",bs[i][0]},{"head",std::string(bs[i][2]).empty()?Json():Json(bs[i][2])},{"index",i},
  {"label","B"+std::to_string(i+1)},{"material",bs[i][1]},{"name",""},{"position","rest"},{"present",std::string(bs[i][3])=="1"},{"temp",220},{"vendor","Generic"}});
 ui["units"].push_back(b);
 ui["tools"]=Json::object();
 return ui;
}
// Projected by production code; appearance identities added to some slots
// (the source's look: clear A1 (openACE transparent), translucent A2,
// gradient B1, co-extrusion B3).
inline Json design_project(const Json&ui){
 const Json status={{"extruder",Json::object()},{"extruder1",Json::object()},{"extruder2",Json::object()},{"extruder3",Json::object()}};
 auto data=project(status,openace_ui_projection(ui),true,"preview");data["fresh"]=true;
 for(auto&s:data["sources"]){
  const auto id=s.value("id","");
  if(id=="ace0:0")s["identity"]["transparent"]=true;
  if(id=="ace0:1")s["identity"]["color"]=filament_colour_with_alpha(s["identity"].value("color","#888888"),kFilamentTranslucent);
  if(id=="ace1:0"){s["identity"]["appearance"]="gradient";s["identity"]["additional_colors"]=Json::array({"#f0c020","#3060d0"});}
  if(id=="ace1:2"){s["identity"]["appearance"]="co-extrusion";s["identity"]["additional_colors"]=Json::array({"#f4f4f0","#3060d0"});}
 }
 return data;
}
inline Json design_openace(const std::string&root){return design_project(design_ui(root));}
// Routes as the backends publish them: one per (tool, source), eligible.
inline Json design_route(const Json&data,const std::string&tool,const std::string&source){
 for(const auto&s:data.at("sources"))if(s.value("id","")==source){
  const auto head=s.value("head","");
  return {{"id","T"+tool+":"+source},{"tool",std::stoi(tool)},{"source",source},{"head",head},{"eligible",true},
   {"label","Tool T"+tool+" · "+identity_display_text(s,"label",s.value("name",""))+" · "+head_label(head)}};
 }
 return Json();
}
inline Json source_of(const Json&data,const std::string&id){for(const auto&s:data.at("sources"))if(s.value("id","")==id)return s;return Json();}
// One preview_state() row: {id, sliced, route, source, eligible}.
inline Json design_row(const Json&data,const std::string&tool,Json sliced,const std::string&source,bool eligible=true){
 sliced["id"]=tool;
 const auto route=source.empty()?Json():design_route(data,tool,source);
 return {{"id",tool},{"sliced",sliced},{"route",route},{"source",source.empty()?Json():source_of(data,source)},{"eligible",!source.empty()&&eligible}};
}
// A sliced row as preview_file() builds it (material, color, brand, usage).
inline Json slice(const std::string&material,const std::string&colour,double grams=-1){
 Json row={{"material",material},{"color",colour},{"color_known",true},{"brand","Generic"}};
 if(grams>=0)row["filament_used_g"]=grams;
 return row;
}

// Stock preview content with the mapping panel at the draw_preview geometry
// (389 x 270 at (281,66), 1 px border: 387 x 268 inside); returns the panel.
inline fake::Node*print_frame(){
 auto*page=frame(1);
 auto*content=box(page,90,60,695,407,panel_bg,6);
 text(content,"Sample_enclosure.gcode",33,12,425,20,MyriadPro_Regular_16,white,1);
 auto*thumb_panel=box(content,60,66,149,149,tile_bg,4);
 auto*thumb=box(thumb_panel,0,0,149,149);thumb->kind="image";thumb->is_image=true;thumb->image="stock:file-thumbnail";
 const char*captions[]={"Adaptive mesh","Knife pairing","Timelapse"};
 for(int i=0;i<3;++i)if(i!=1){
  auto*option=box(content,60,259+i*46,149,30,0xff424446U);option->kind="button";option->border_width=1;
  auto*icon=box(option,12,5,20,20);icon->kind="image";icon->image="/home/t13dp/TM_T1/access/screen_maintenance_no_select.bin";
  text(option,captions[i],38,5,111,20,MyriadPro_Regular_16,white,1);
 }
 auto*cancel=box(content,385,2,100,32,tile_bg,4);cancel->kind="button";text(cancel,"CANCEL",0,4,100,24,MyriadPro_Regular_16);
 auto*start=box(content,580,2,90,32,tab_selected,4);start->kind="button";text(start,"PRINT",0,4,90,24,MyriadPro_Regular_16);
 auto*panel=box(content,281,66,389,270,tile_bg,6);panel->inset_x=2;panel->inset_y=2;panel->border_width=1;
 return panel;
}

inline Json cards_page(const Json&data,const std::string&id,const std::string&title,const Json&rows,const std::string&note,int scroll=0){
 auto*panel=print_frame();
 StockPreviewWidgets w;w.content=panel->parent;
 for(auto&source:w.sources)source=box(panel,0,0,10,10);
 for(auto&destination:w.destinations)destination=box(panel,0,0,10,10);
 StockPreviewRows cards;cards.mount(w,"stock-white.bin");
 cards.update({{"fresh",true},{"editable",true},{"rows",rows},{"heads",data.value("heads",Json::array())}},panel->w-panel->inset_x);
 panel->scroll=scroll;
 auto result=capture(id,title,"mapping-cards","Production: StockPreviewRows with MappingCards in the stock mapping panel (draw_preview geometry, "
  "387 x 268 inside). Stand-in: the stock preview page. "+note);
 reset();return result;
}

inline Json chooser_page(const Json&chooser,const Json&row,const std::string&id,const std::string&title,const std::string&note,const std::string&tap=""){
 auto*page=frame(1);auto*content=box(page,90,60,695,407,panel_bg,6);
 SlotTrays trays;trays.mount(content);
 const auto render=[&]{trays.update(chooser,row,content->w,content->h,true);};
 trays.redraw=render;render();
 if(!tap.empty())fake::send(static_cast<fake::Node*>(trays.tile_of(tap)),7);
 auto result=capture(id,title,"mapping-cards","Production: SlotTrays on the preview content (the view StockPreviewPage opens for a card). "
  "Stand-in: the stock preview content (695 x 407). "+note);
 trays.clear();reset();return result;
}

inline Json trays_page(Json data,const std::string&id,const std::string&title,const std::string&note,const std::string&menu="",int scroll=0){
 StockNavigationTabs tabs;auto f=filament_frame(1,tabs);
 StockFilamentNative view;view.attach(f.widgets,f.page,f.actions,f.tips);
 view.ace_mode(true,0);view.clear_ace_filter();view.tool_data(data,10,220);
 view.tick(true,true);view.tick(true,true);
 fake::Node*pane=nullptr;for(auto*child:f.content->children)if(child->dir==12)pane=child;
 if(!menu.empty()){for(const auto&n:fake::nodes)if(n->live&&n->is_label&&n->text==menu&&n->parent&&n->parent->parent&&n->parent->parent->parent==pane){fake::send(n->parent,7);break;}
  view.tick(true,true);}
 if(pane)pane->scroll=scroll;
 auto result=capture(id,title,"filament-trays","Tab pane. Production: StockFilamentNative in ACE mode; StockAceFilaments draws unit trays and the "
  "External tray with FilamentTrays (tiles 151 x 92: slot id with the circled head number (or the struck ring when detached) right of it, then brand and material; unit tray 160, External 164); the trays use the full content height "
  "(the 46 px FINISH footer only during setup). Stand-in: the stock Filament page objects. "+note);
 reset();return result;
}

inline void pages(const std::string&root,Json&pages){
 const auto data=design_openace(root);
 {
  Json rows=Json::array({design_row(data,"0",slice("PLA","#f4f4f0",49.31),"ace0:0")});
  pages.push_back(cards_page(data,"mapping-cards-1","Mapping cards: 1 tool",rows,"90 x 128 card: plain file colour header with material and \">\", \"49 g\", spool and A1 / PLA, nozzle and circled 1."));
 }
 {
  Json rows=Json::array({design_row(data,"0",slice("PETG","#202020",128.4),"ace1:1"),design_row(data,"1",slice("PLA","#e05050",0.3),"external:h3")});
  pages.push_back(cards_page(data,"mapping-cards-2","Mapping cards: 2 tools (ACE slot, hand-fed head)",rows,"Black PETG from B2 on Head 3; red PLA from the hand-fed head 4 (circled 4, material on the source line)."));
 }
 {
  Json rows=Json::array({design_row(data,"0",slice("PETG","#00CCCC",22.6),"ace0:1"),design_row(data,"1",slice("PLA","#e03030",61),"ace1:0"),
   design_row(data,"2",slice("PLA","#40a040",9.8),"ace1:2"),design_row(data,"3",slice("PLA","#3060d0",14),"")});
  pages.push_back(cards_page(data,"mapping-cards-4","Mapping cards: 4 tools (translucent, gradient, co-extrusion sources; one not set)",rows,
   "The spool shows the source's look; the fourth tool has no source (accent outline, \"Choose\")."));
 }
 {
  Json rows=Json::array();
  const char*colours[]={"#f4f4f0","#e03030","#202020","#40a040","#3060d0","#00CCCC","#f0c020","#9255cc","#ff8000","#d2b48c"};
  const char*sources[]={"ace0:0","ace1:0","ace1:1","ace1:2","ace0:3","ace0:1","","external:h3","",""};
  const double grams[]={49.3,12,8.1,3,0,22.6,5,1.4,30,2};
  for(int i=0;i<10;++i)rows.push_back(design_row(data,std::to_string(i),slice(i==2?"PETG":i==8?"PLA-CF":"PLA",colours[i],grams[i]),sources[i],i!=4));
  pages.push_back(cards_page(data,"mapping-cards-10","Mapping cards: 10 tools (third row peeks in)",rows,
   "9 or more tools: 90 x 120 cards, the third row's header shows below two rows. The fifth tool's route is unusable (red outline)."));
  pages.push_back(cards_page(data,"mapping-cards-10-scrolled","Mapping cards: 10 tools (scrolled)",rows,"The same panel scrolled by one card row (122 px).",122));
 }
 for(int variant=0;variant<3;++variant){
  auto chooser=data;
  if(variant==2){
   const auto units=chooser["units"];
   for(int u=0;u<2;++u){auto unit=units[u];const std::string id=u?"ace3":"ace2",label=u?"D":"C";unit["id"]=id;unit["label"]=label;unit["name"]="ACE "+label;chooser["units"].push_back(unit);}
   const auto sources=chooser["sources"];
   for(const auto&s:sources)if(s.value("kind","")=="ace"){
    auto copy=s;const bool b=s.value("unit","")=="ace1";copy["unit"]=b?"ace3":"ace2";
    copy["id"]=copy.value("unit","")+":"+std::to_string(s.value("slot",0));copy["label"]=std::string(b?"D":"C")+std::to_string(s.value("slot",0)+1);copy["name"]=copy["label"];
    chooser["sources"].push_back(copy);
   }
  }
  const auto row=design_row(chooser,"0",slice("PETG","#00CCCC",22.6),"ace0:1");
  Json choices=Json::object();
  for(const auto&s:chooser["sources"]){
   const auto id=s.value("id","");Json routes=Json::array();
   if(s.value("available",false)&&id!="ace1:2"&&id!="ace3:2")routes.push_back(design_route(chooser,"0",id));
   choices[id]=routes;
  }
  chooser["picker_choices"]=choices;chooser["picker_open"]=true;chooser["picker_row"]="0";chooser["picker_editable"]=true;
  const std::string ids[]={"chooser","chooser-reason","chooser-4-units"};
  const std::string titles[]={"Source chooser: 2 ACE units + External","Source chooser: unusable tile tapped","Source chooser: 4 ACE units + External"};
  const std::string notes[]={"A2 (current source) has the accent ring; A3/B4 empty show \"/\"; A4 (held at the hub) circled 2; A3/B4 empty and detached (struck ring); B3 has no route (dimmed).",
   "B3 tapped: the reason line under the title.","Four units + External: the third row scrolls."};
  pages.push_back(chooser_page(chooser,row,ids[variant],titles[variant],notes[variant],variant==1?"ace1:2":""));
 }
 // Filament tab trays.
 auto one=design_ui(root);one["units"].erase(1);
 for(auto&h:one["heads"])if(h.value("id","")=="h2"){h["feed"]="direct";h["source"]=nullptr;h["state"]="empty";}
 Json dry=Json::object();dry["ace0"]={{"state","stop"},{"humidity_percent",38}};dry["ace1"]={{"state","stop"},{"humidity_percent",41}};
 auto one_data=design_project(one);one_data["dryers"]=dry;
 pages.push_back(trays_page(one_data,"filament-trays-1-unit","Filament tab: 1 ACE unit + External","A3 empty; A4 (held at the hub) shows the circled 2; External: Head 3 empty (Load), Head 4 red PLA."));
 pages.push_back(trays_page(one_data,"filament-trays-slot-menu","Filament tab: slot menu (A4)","A tap on A4 opens the slot menu as a row over the unit's tiles.","A4"));
 auto two=design_project(design_ui(root));two["dryers"]=dry;
 pages.push_back(trays_page(two,"filament-trays-2-units","Filament tab: 2 ACE units + External","Two unit trays and External; the pane scrolls."));
 pages.push_back(trays_page(two,"filament-trays-2-units-scrolled","Filament tab: 2 ACE units + External (scrolled)","Scrolled to ACE B and External.","",168));
 auto hub=one;
 for(auto&h:hub["heads"])if(h.value("id","")=="h1"){h["source"]=nullptr;h["state"]="empty";}
 hub["units"][0]["slots"][1]["present"]=false;hub["units"][0]["slots"][1]["color"]="";hub["units"][0]["slots"][1]["material"]="";
 hub["units"][0]["slots"][2]={{"color","#f0c020"},{"head",nullptr},{"index",2},{"label","A3"},{"material","PETG"},{"name",""},{"position","hub"},{"present",true},{"temp",240},{"vendor","Bambu Lab"}};
 auto hub_data=design_project(hub);hub_data["dryers"]=dry;
 pages.push_back(trays_page(hub_data,"filament-trays-hub-empty","Filament tab: empty and detached slots","A2 empty; A3 detached (struck ring); A4 head 2."));
 // Head icons on white, black and mid-colour fills, numbered and struck.
 auto icons=one;
 icons["units"][0]["slots"][0]={{"color","#f4f4f0"},{"head","h0"},{"index",0},{"label","A1"},{"material","PLA"},{"name",""},{"position","rest"},{"present",true},{"temp",210},{"vendor","Generic"}};
 icons["units"][0]["slots"][1]={{"color","#101010"},{"head",nullptr},{"index",1},{"label","A2"},{"material","PETG"},{"name",""},{"position","rest"},{"present",true},{"temp",240},{"vendor","Generic"}};
 icons["units"][0]["slots"][2]={{"color","#f4f4f0"},{"head",nullptr},{"index",2},{"label","A3"},{"material","PLA"},{"name",""},{"position","rest"},{"present",true},{"temp",210},{"vendor","Generic"}};
 icons["units"][0]["slots"][3]={{"color","#3060d0"},{"head",nullptr},{"index",3},{"label","A4"},{"material","PLA"},{"name",""},{"position","rest"},{"present",true},{"temp",210},{"vendor","Polymaker"}};
 for(auto&h:icons["heads"])if(h.value("id","")=="h1"){h["source"]=nullptr;h["state"]="empty";}
 auto icons_data=design_project(icons);icons_data["dryers"]=dry;
 pages.push_back(trays_page(icons_data,"filament-trays-icons","Filament tab: head icons on light, dark and mid fills",
  "A1 white, circled 1 (dark ink); A2 black, A3 white, A4 blue: detached, struck ring (dark ink on light fills, grey ring and white stroke otherwise)."));
 auto drying=one_data;drying["dryers"]["ace0"]={{"state","keeping"},{"humidity_percent",45},{"remaining_seconds",4800}};
 pages.push_back(trays_page(drying,"filament-trays-drying","Filament tab: drying","Dryer button: orange sun and \"45%  1:20\"."));
 auto unknown=design_ui(root);unknown["units"][1]["unidentified"]=true;
 auto unknown_data=design_project(unknown);unknown_data["dryers"]=dry;
 pages.push_back(trays_page(unknown_data,"filament-trays-unidentified","Filament tab: unidentified unit (Remove)","ACE B: the line and red Remove under its tray (scrolled).","",168));
}
}
