// SPDX-License-Identifier: GPL-3.0-or-later
// Browser preview source: builds touchscreen pages with the production views
// (native/*.hpp) against the fake LVGL of fake_lvgl.hpp and prints the
// resulting widget trees as JSON. client-preload/unified-ui/preview.py turns
// that JSON into HTML. The vendor draws the page frames (status bar, sidebar,
// Settings tabs, panel, XYZ and Home controls) on the printer; here they are
// minimal stand-ins, marked "standin" in the output. Everything else is
// created by the production code.
// usage: screen_preview <fixture.json> <openace management fixture.json>
#define WMP_NATIVE_TEST 1
#include "native/stock_filament_native.hpp"
#include "native/stock_filament_procedure.hpp"
#include "native/ui/stock_navigation_tabs.hpp"
#include "native/stock_raise_bed.hpp"
#include "native/stock_home_status.hpp"
#include "native/home_mini.hpp"
#include "native/stock_probe_editor.hpp"
#include "native/projection.hpp"
#include "native/stock_bed_level.hpp"
#include "native/stock_tramming_row.hpp"
#include "native/stock_bed_temperature.hpp"
#include "native/solid_colour_picker.hpp"
#include "native/openace_activity.hpp"
#include "native/stock_print_preparation.hpp"
#include "native/stock_recovery_progress.hpp"
#include "native/running_now_view.hpp"
#include "native/stock_calibration_status.hpp"
#include "native/stock_pause_prompt.hpp"
#include "native/ui/notice.hpp"
#include "native/stock_nozzle_scrub.hpp"
#include "native/stock_diagnostics.hpp"
#include "native/wmp_openace_ui.hpp"
#include "native/resume_command.hpp"
#include "native/stock_preview_page.hpp"
#include "native/preload_view.hpp"
#include <fstream>
#include <iostream>
#include <set>
using namespace wmp_ui;using namespace wmp_ui::native;
#include "fake_lvgl.hpp"

namespace {
std::set<const fake::Node*> standins;
// Colours of the stock 1.1.13 frame, from photographs of the screen.
constexpr std::uint32_t screen_bg=0xff2b2c30U,bar_bg=0xff1c1d20U,panel_bg=0xff3c3e42U,
 tile_bg=0xff4a4b50U,tab_bg=0xff404146U,tab_selected=0xffcc4815U,white=0xffffffffU;

fake::Node*box(fake::Node*parent,int x,int y,int w,int h,std::uint32_t bg=0,int radius=0){
 auto*n=fake::make(parent);standins.insert(n);
 n->x=x;n->y=y;n->w=w;n->h=h;n->width_fixed=n->height_fixed=true;n->radius=radius;
 if(bg){n->background_color=bg;n->backgrounds[0]=bg;}
 return n;
}
fake::Node*text(fake::Node*parent,const std::string&value,int x,int y,int w,int h,
                std::uintptr_t font=MyriadPro_Regular_22,std::uint32_t colour=white,int align=2){
 auto*n=static_cast<fake::Node*>(fake::make_label(parent));standins.insert(n);
 n->text=value;n->x=x;n->y=y;n->w=w;n->h=h;n->width_fixed=n->height_fixed=true;
 n->font_address=font;n->text_color=colour;n->text_alignment=align;
 return n;
}
// Status bar and sidebar; `section` 0 Home, 1 Files, 2 Settings.
fake::Node*frame(int section){
 auto*page=box(fake::screen,0,0,800,480,screen_bg);
 auto*bar=box(page,0,0,800,55,bar_bg);
 text(bar,"stock status bar",440,16,340,24,MyriadPro_Regular_16,0xff888888U,3);
 const char*names[]={"Home","Files","Settings"};
 for(int i=0;i<3;++i)text(page,names[i],0,118+i*135,90,30,MyriadPro_Regular_16,i==section?0xffff6600U:white);
 return page;
}
// Stock Settings tab row; the production StockNavigationTabs relabels it.
std::array<void*,5> settings_tabs(fake::Node*page,unsigned selected,StockNavigationTabs&tabs){
 std::array<void*,5>buttons{};
 const char*names[]={"XYZ","Filament","Video","Wi-Fi","General"};
 for(unsigned i=0;i<5;++i){
  auto*b=box(page,90+int(i)*140,60,135,45,i==selected?tab_selected:tab_bg,4);b->kind="button";
  text(b,names[i],0,8,135,30);
  fake::bind(b,reinterpret_cast<void(*)(void*)>(stock_menu_event),7,nullptr);
  buttons[i]=b;
 }
 tabs.settings(buttons);
 return buttons;
}
// Stock filament page objects that StockFilamentNative attaches to.
struct FilamentFrame {fake::Node*page,*content,*actions,*tips;StockFilamentWidgets widgets;};
FilamentFrame filament_frame(unsigned selected_tab,StockNavigationTabs&tabs){
 FilamentFrame f{};f.page=frame(2);settings_tabs(f.page,selected_tab,tabs);
 f.content=box(f.page,90,110,695,357,panel_bg,6);f.content->inset_x=25;f.content->inset_y=17; // 670 x 340
 box(f.content,0,30,670,1,0xff55575bU);                                                    // stock rule
 f.actions=box(f.content,300,0,370,28);
 const char*captions[]={"TAKE","RELEASE","UNLOAD","LOAD"};
 for(int i=0;i<4;++i)text(f.actions,captions[i],i*92,0,92,28,MyriadPro_Bold_20);
 f.tips=text(f.content,"",0,0,300,28,MyriadPro_Regular_16,white,1);
 f.widgets.content=f.content;f.widgets.count=4;
 for(unsigned i=0;i<4;++i){
  auto&s=f.widgets.slots[i];
  auto*card=box(f.content,int(i%2)*330,40+int(i/2)*150,322,142,tile_bg,6);s.card=card;
  auto*number=box(card,8,8,35,35);number->kind="image";number->image="stock:head-number-"+std::to_string(i+1);s.number=number;
  auto*colour=box(card,80,30,83,83);colour->kind="image";colour->image="stock:filament-colour";s.colour=colour;
  auto*material=box(card,170,30,140,75,0,10);material->kind="button";material->border_width=1;material->line_color=0xff888888U;s.material=material;
  s.material_label=text(material,"PLA",0,22,140,30);
 }
 return f;
}

const char*font_name(std::uintptr_t address){
 struct Font{std::uintptr_t address;const char*name;};
 static const Font fonts[]={{MyriadPro_Bold_20,"MyriadPro_Bold_20"},{MyriadPro_Bold_24,"MyriadPro_Bold_24"},
  {MyriadPro_Bold_30,"MyriadPro_Bold_30"},{MyriadPro_Regular_16,"MyriadPro_Regular_16"},
  {MyriadPro_Regular_20,"MyriadPro_Regular_20"},{MyriadPro_Regular_22,"MyriadPro_Regular_22"},
  {MyriadPro_Regular_24,"MyriadPro_Regular_24"},{lv_font_montserrat_14,"Montserrat_14"}};
 for(const auto&f:fonts)if(f.address==address)return f.name;
 return address?"unknown":"";
}
Json dump(const fake::Node*n){
 Json j={{"kind",n->kind.empty()?"obj":n->kind},{"x",n->x},{"y",n->y},{"w",n->w},{"h",n->h},
  {"width_fixed",n->width_fixed},{"height_fixed",n->height_fixed},{"hidden",(n->flags&1)!=0},
  {"clickable",(n->flags&2)!=0},{"disabled",(n->state&128)!=0},{"opacity",n->opacity},
  {"bg_opacity",n->background_opacity},{"radius",n->radius},{"border_width",n->border_width},
  {"border_color",n->line_color},{"clip_corner",n->clip_corner},{"scroll",n->scroll},
  {"inset_x",n->inset_x},{"inset_y",n->inset_y}};
 if(standins.count(n))j["standin"]=true;
 if(!n->backgrounds.empty()){
  // Stock selectors: 0 default, 0x20 pressed, 0x80 disabled (stock "selected").
  auto it=n->backgrounds.find((n->state&128)?128U:0U);
  if(it==n->backgrounds.end())it=n->backgrounds.find(0);
  if(it!=n->backgrounds.end())j["bg"]=it->second;
 }else if(n->background_color)j["bg"]=n->background_color;
 if(n->backgrounds.count(128))j["disabled_bg"]=true; // Disabled state styled explicitly.
 if(n->kind=="label"||n->is_label){j["text"]=n->text;j["long_mode"]=n->label_long_mode;}
 if(n->font_address)j["font"]=font_name(n->font_address);
 if(n->text_color)j["text_color"]=n->text_color;
 if(n->text_alignment)j["text_align"]=n->text_alignment;
 if(!n->image.empty()){
  // The fake stores the source as a path; a compiled image descriptor is not one.
  bool path=true;for(unsigned char c:n->image)if(c<32||c>126)path=false;
  j["image"]=path?n->image:"image descriptor";
 }
 if(n->tint_opa[0])j["tint"]=n->tint[0];
 if(!n->options.empty())j["options"]=n->options;
 if(!n->points.empty()){Json p=Json::array();for(const auto&xy:n->points)p.push_back({xy.first,xy.second});j["points"]=p;}
 if(!n->styles.empty()){Json s=Json::array();for(auto style:n->styles){char hex[24];std::snprintf(hex,sizeof(hex),"0x%lx",static_cast<unsigned long>(style));s.push_back(hex);}j["styles"]=s;}
 Json children=Json::array();for(const auto*c:n->children)children.push_back(dump(c));
 j["children"]=children;
 return j;
}
Json capture(const std::string&id,const std::string&title,const std::string&scenario,const std::string&note){
 return {{"id",id},{"title",title},{"scenario",scenario},{"note",note},{"width",800},{"height",480},
  {"layers",Json::array({dump(fake::screen),dump(fake::top),dump(fake::sys)})}};
}
void reset(){fake::clean(fake::screen);fake::clean(fake::top);fake::clean(fake::sys);standins.clear();}

Json home(const Json&data,const std::string&scenario){
 auto*page=frame(0);
 box(page,90,60,135,45,tab_selected,4)->kind="button";text(page->children.back(),"State",0,8,135,30);
 auto*panel=box(page,90,110,695,357,panel_bg,6);
 auto*files=box(panel,25,60,250,278,tile_bg,6);text(files,"Print Files",0,220,250,30,MyriadPro_Regular_20);
 auto*bed=box(panel,285,60,126,213,tile_bg,6);text(bed,"Bed / chamber",0,90,126,30,MyriadPro_Regular_16);
 auto*heads=box(panel,415,60,256,213,tile_bg,6);text(heads,"Heads 1-4",0,90,256,30,MyriadPro_Regular_16);
 box(panel,285,281,126,57,tile_bg,6);box(panel,415,281,126,57,tile_bg,6);
 auto*mini=box(page,634,392,126,57,tile_bg,6);mini->kind="button";
 auto*icon=box(mini,20,12,86,33);icon->kind="image";icon->image="stock:filament-status";
 HomeMini view;view.update(data,page,icon);
 auto result=capture("home-"+scenario,"Home",scenario,
  "Production: HomeMini filament indicators in the bottom-right tile. Stand-in: the stock Home page.");
 reset();return result;
}
Json homing(const std::string&scenario){
 frame(0);
 StockHomeStatus status;status.show(fake::sys);
 status.prompt("Raise bed for clearance","Bed raised 25 mm.","HOME Z",[]{},"RAISE MORE",[]{});
 auto result=capture("homing-"+scenario,"Home: raise bed prompt",scenario,
  "Production: StockHomeStatus on the system layer (header ActionBar, progress panel).");
 reset();return result;
}
Json probe(const std::string&scenario,bool guide,const std::string&title="Probe calibration",
           const std::string&note="Production: StockProbeEditor on the tab pane (header ActionBar, jog ActionBars, paper guide). Stand-in: the stock page frame."){
 auto*page=frame(2);box(page,90,110,695,357,panel_bg,6);
 StockProbeEditor view;view.created(page);
 const Json state={{"fresh",true},{"invalidated",false},
  {"editor",{{"available",true},{"state","editing"},{"reprobe_protocol",1},{"z_position",1.245},{"contact_gap",0.145}}},
  {"actions",{{"JOG",true},{"ACCEPT",true},{"ABORT",true},{"REPROBE",true},{"SAVE",false}}}};
 view.update(state);
 if(guide)for(const auto&n:fake::nodes)if(n->live&&n->text=="PAPER GUIDE"){fake::send(n->parent,7);break;}
 auto result=capture("probe-"+scenario,title,scenario,note);
 view.dismiss();reset();return result;
}
Json xyz(const Json&data,const std::string&scenario){
 StockNavigationTabs tabs;auto*page=frame(2);settings_tabs(page,0,tabs);
 box(page,90,110,695,357,panel_bg,6);
 const char*steps[]={"1","10","25","50"};
 for(int i=0;i<4;++i){auto*b=box(page,123,123+i*69,60,60,tile_bg,4);b->kind="button";text(b,steps[i],0,15,60,30);}
 struct Key{int x,y;const char*caption;};
 const Key keys[]={{322,154,"Up"},{220,252,"Left"},{322,252,"XY"},{426,252,"Right"},{322,348,"Down"},
  {542,154,"Z+"},{542,348,"Z-"},{668,154,"ALL"},{668,252,"X"},{668,348,"Y"}};
 for(const auto&k:keys){auto*b=box(page,k.x,k.y,80,80,tile_bg,4);b->kind="button";text(b,k.caption,0,25,80,30,MyriadPro_Bold_20);}
 // Home Z: the stock XYZ handler with click id 13, which StockRaiseBed finds.
 auto*home_z=box(page,542,252,78,78,tile_bg,4);home_z->kind="button";text(home_z,"Z",0,24,78,30,MyriadPro_Bold_20);
 fake::bind(home_z,reinterpret_cast<void(*)(void*)>(home_event),7,reinterpret_cast<void*>(13));
 StockRaiseBed raise;raise.install(fake::screen);
 // The same condition as Runtime::gui_step (runtime_gui_step.hpp).
 raise.show(data.value("fresh",false)&&data.value("bed_raise_available",false));
 auto result=capture("xyz-"+scenario,"XYZ",scenario,
  "Production: StockRaiseBed (\"Raise bed 25 mm\", shown when bed_raise_available) and the Tools tab caption. Stand-in: the stock XYZ controls.");
 reset();return result;
}
Json filament(const Json&data,const std::string&scenario){
 StockNavigationTabs tabs;auto f=filament_frame(1,tabs);
 StockFilamentNative view;view.attach(f.widgets,f.page,f.actions,f.tips);
 view.ace_mode(true,0);view.clear_ace_filter();view.tool_data(data,10,220);
 view.tick(true,true);view.tick(true,true);
 auto result=capture("filament-"+scenario,"Filament",scenario,
  "Production: StockFilamentNative in ACE mode with StockAceFilaments. Stand-in: the stock filament page objects it adopts.");
 reset();return result;
}
Json tools(const Json&data,const std::string&scenario,unsigned head){
 StockNavigationTabs tabs;auto f=filament_frame(2,tabs);
 StockFilamentNative view;view.attach(f.widgets,f.page,f.actions,f.tips);
 view.tool_mode(true,head);view.tool_data(data,10,220);
 view.tick(true,true);view.tick(true,true);
 auto result=capture("tools-"+scenario+(head?"-head"+std::to_string(head+1):""),
  "Tools"+(head?" ("+head_label(head)+")":std::string()),scenario,
  "Production: StockFilamentNative in tool mode with StockToolheadView (HeadTabs, JogPad, TempField). Stand-in: the stock filament page objects it adopts.");
 reset();return result;
}

// Surface rule (native/ui/surface.hpp): views on the tab pane leave the stock
// sidebar and status bar uncovered; alerts cover the full screen. Each page
// draws the stock frame and content panel stand-ins under the view. Fixture
// data is the lifecycle tests' (tests/unified_ui/native_lifecycle_*.hpp).
const std::string pane_scenario="surface-tab-pane",full_scenario="surface-full-screen";
const std::string pane_note="Tab pane: the sidebar and status bar stay uncovered. ",
 full_note="Full screen (alert): covers the sidebar and status bar. ";
fake::Node*pane_frame(int section){auto*page=frame(section);box(page,90,110,695,357,panel_bg,6);return page;}
Json bed_level(){
 pane_frame(2);
 StockBedLevel view;view.create(surface::tab_pane(fake::sys));
 const auto rows=Json::array({
  {{"corner",0},{"reference",true},{"repeatability",0.012}},{{"corner",1},{"turns","00:00"},{"repeatability",0.0}},
  {{"corner",2},{"direction","CW"},{"turns","00:15"},{"repeatability",0.031}},{{"corner",3},{"direction","CCW"},{"turns","00:08"}}});
 view.update({{"state","complete"},{"fresh",true},{"rows",rows}});
 auto result=capture("bed-level","Bed tramming (result)",pane_scenario,
  pane_note+"Production: StockBedLevel on the system layer's tab pane (native_lifecycle_home.hpp result rows).");
 view.dismiss();reset();return result;
}
// Maintenance auto_check_prepare_page with Bed Leveling selected (the
// stepper is hidden otherwise). Stand-in
// geometry follows screen_auto_check_prepare (1.1.13): header with START and
// BACK, a 693x314 list at y 41, 693x74 rows at y 75*i with a 20x20 icon at
// (36,12), a 22 px title and a 16 px second line at x 75.
Json maintenance_bed_temperature(){
 auto*page=frame(2);auto*panel=box(page,90,110,695,357,panel_bg,6);
 text(panel,"MAINTENANCE",16,8,200,28,MyriadPro_Bold_24,white,1);
 auto*back=box(panel,695-246,0,110,40,tile_bg,4);back->kind="button";text(back,"BACK",0,8,110,25,MyriadPro_Bold_20);
 auto*start=box(panel,695-126,0,120,40,tab_selected,4);start->kind="button";text(start,"START",0,8,120,25,MyriadPro_Bold_20);
 auto*list=box(panel,1,41,693,314);
 const char*titles[]={"Bed Leveling","Vibration Compensation","Nozzle Temperature Calibration","Extruder Offsets Calibration"};
 const char*details[]={"Keep the bed flat to improve print quality.","Automatically detect and minimizes ringing.","Keep print stability.","Extruder Offsets Calibration"};
 for(int i=0;i<4;++i){
  auto*row=box(list,0,75*i,693,74);row->kind="button";fake::vendor_rows[i]=row;
  auto*icon=box(row,36,12,20,20);icon->kind="image";
  icon->image=std::string("/home/t13dp/TM_T1/access/screen_maintenance_")+(i==0?"selected.bin":"no_select.bin");
  text(row,titles[i],75,8,400,28,MyriadPro_Regular_22,white,1);
  text(row,details[i],75,42,400,20,MyriadPro_Regular_16,0xffaaaaaaU,1);
  box(row,20,73,650,1,0xff707070U);
 }
 fake::vendor_selected[0]=1;
 // Production: Bed Tramming above the stock rows, which move down one row.
 StockTrammingRow tramming;tramming.install();
 // Klipper publishes the G29 limit (stock heater_bed max_temp 120 - 5).
 StockBedTemperature field;field.attach(Json{{"bed_temperature_max",115}});
 auto result=capture("maintenance-bed-temperature","Maintenance: Bed Leveling with bed temperature",pane_scenario,
  pane_note+"Production: StockBedTemperature (TempField::stepper through ControlSet) in the stock Bed Leveling row; "
  "bed_temperature_max 115 published; START sends G29 BED=<value>. StockTrammingRow adds Bed Tramming as the first row. Stand-in: the stock Maintenance page frame, rows and texts.");
 fake::vendor_selected[0]=0;for(auto&row:fake::vendor_rows)row=nullptr;reset();return result;
}
// Print dialog: the stock file preview page (draw_preview) with the
// production StockPreviewPage attached. Stand-in geometry follows the stock
// constructor where known: option buttons 149x30 at x 60, y 259/305/351,
// a 20x20 icon at x 11 and a MyriadPro_Regular_16 caption 6 px right of it.
Json print_dialog(const Json&fixture){
 auto*page=frame(1);
 auto*content=box(page,90,60,695,407,panel_bg,6);
 auto*title=text(content,"Sample_enclosure.gcode",33,12,425,20,MyriadPro_Regular_16,white,1);
 StockPreviewWidgets w;w.page=page;w.content=content;w.title=title;
 auto*thumb_panel=box(content,60,90,149,149,tile_bg,4);
 auto*thumb=box(thumb_panel,0,0,149,149);thumb->kind="image";thumb->is_image=true;thumb->image="stock:file-thumbnail";
 const char*captions[]={"Bed Leveling","Knife pairing","Timelapse"};
 for(unsigned i=0;i<3;++i){
  auto*option=box(content,60,259+int(i)*46,149,30,0xff424446U);option->kind="button";option->border_width=1;
  fake::bind(option,reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(i));
  // Outer-box coordinates: 1 px border + 11, and 38 = 1 + 11 + 20 + 6. The
  // caption box is the 111 px left before the button's clipping edge.
  auto*icon=box(option,12,5,20,20);icon->kind="image";icon->image="/home/t13dp/TM_T1/access/screen_maintenance_no_select.bin";
  text(option,captions[i],38,5,111,20,MyriadPro_Regular_16,white,1);
  w.options[i]=option;w.option_icons[i]=icon;
 }
 auto*panel=box(content,281,66,389,270,tile_bg,6);panel->inset_x=2;panel->inset_y=2;panel->border_width=1; // draw_preview
 for(auto&source:w.sources)source=box(panel,0,0,10,10);
 for(auto&destination:w.destinations)destination=box(panel,0,0,10,10);
 auto*cancel=box(content,470,2,100,32,tile_bg,4);cancel->kind="button";text(cancel,"Cancel",0,4,100,24,MyriadPro_Regular_16);
 auto*start=box(content,580,2,90,32,tab_selected,4);start->kind="button";text(start,"Print",0,4,90,24,MyriadPro_Regular_16);
 fake::bind(cancel,reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(3));
 fake::bind(start,reinterpret_cast<void(*)(void*)>(preview_event),7,reinterpret_cast<void*>(4));
 fake::bind(content,reinterpret_cast<void(*)(void*)>(preview_refresh_event),30,nullptr);
 StubBackend backend;App app(backend);app.print_options(true,false,true);app.update(fixture);app.event("file:demo-file");
 StockPreviewPage view(app);
 Json result;
 if(view.attach(w,"stock-white.bin"))result=capture("print-dialog","Print dialog (file preview)","fixture",
  "Production: StockPreviewPage on the stock file preview: header notice and buttons, source rows, option captions "
  "(first option relabelled \"Adaptive mesh\"). Stand-in: the stock preview page objects it adopts.");
 else result=capture("print-dialog","Print dialog (file preview): attach failed","fixture","StockPreviewPage did not attach.");
 view.close();reset();return result;
}
Json colour_picker(const std::string&selected,const std::string&family){
 StockNavigationTabs tabs;auto f=filament_frame(1,tabs);
 SolidColourPicker picker;picker.show(surface::tab_pane(f.page),selected);
 auto result=capture("colour-picker-"+family,"Colour picker ("+family+")",pane_scenario,
  pane_note+"Production: SolidColourPicker on the Filament page's tab pane (Runtime opens it from Edit filament).");
 picker.close();reset();return result;
}
Json openace_activity_page(const std::string&root){
 pane_frame(0);
 std::ifstream in(root+"tests/fixtures/openace/openace_progress.running.json");Json running;in>>running;
 Json data={{"fresh",true},{"owner","openace"},{"session",running.at("session")},{"job",{{"state","standby"}}},
  {"heads",Json::array({{{"id","h0"}},{{"id","h1"},{"actual",180},{"target",220}}})},
  {"sources",Json::array({{{"id","ace0:1"},{"unit","ace0"},{"slot",1},{"label","A2"},{"kind","ace"}},{{"id","ace0:3"},{"unit","ace0"},{"slot",3},{"label","A4"},{"kind","ace"}}})},
  {"openace_progress",running}};
 OpenAceActivity view;view.update(data,true,"");
 auto result=capture("openace-activity","openACE activity (idle printer)",pane_scenario,
  pane_note+"Production: OpenAceActivity full progress view for a console load (openace_progress.running.json).");
 view.yield();reset();return result;
}
// START_PRINT's first load inside print preparation: one panel, the
// preparation list with openACE's step line and STOP (print cancel) in its
// header; the openACE activity card is held back while preparation owns the
// screen (Runtime::gui_step, StockPrintPreparation::owns).
Json print_preparation_load_page(const std::string&root){
 pane_frame(0);
 std::ifstream in(root+"tests/fixtures/openace/openace_progress.running.json");Json running;in>>running;
 running["operation"]["message"]="Feeding A2 to Head 2";running["operation"]["step"]="feed";
 const auto session=running.at("session");
 Json data={{"fresh",true},{"owner","openace"},{"session",session},{"job",{{"state","printing"}}},{"openace_step_message",true},
  {"heads",Json::array({{{"id","h0"}},{{"id","h1"},{"actual",218},{"target",220}}})},
  {"sources",Json::array({{{"id","ace0:1"},{"unit","ace0"},{"slot",1},{"label","A2"},{"kind","ace"}}})},
  {"openace_progress",running},
  {"print_preparation",{{"active",true},{"id","job-1"},{"phase","initial_tool"},
   {"steps",Json::array({{{"phase","file"},{"label","Check file"}},{{"phase","homing"},{"label","Home printer"}},
    {{"phase","bed"},{"label","Heat bed"}},{{"phase","mesh"},{"label","Prepare bed mesh"}},
    {{"phase","initial_tool"},{"label","Select initial tool"}},{{"phase","nozzle"},{"label","Heat print nozzle"}}})},
   {"initial_tool",{{"session",session},{"tool",2},{"previous","old"}}}}}};
 StockPrintPreparation preparation;preparation.stop=[]{};preparation.navigation("main_page");preparation.update(data);
 OpenAceActivity activity;activity.navigation("main_page");activity.update(data,!preparation.owns(),"");
 auto result=capture("print-preparation-load","Print preparation (start-up openACE load)",pane_scenario,
  pane_note+"Production: StockPrintPreparation during START_PRINT's first load of A2 into Head 2, with openACE's running "
  "sentence as the step line; STOP (CANCEL_PRINT) and CLOSE in the header. OpenAceActivity stays closed while print "
  "preparation owns the screen (activity shown: "+std::string(activity.active()?"yes":"no")+").");
 activity.yield();preparation.close();reset();return result;
}
// openACE step_message: a running operation's message is the step line
// (openace_progress.retry.json with the sentence from native_lifecycle_ace.hpp).
// openace_step_message is projected from openace_ui.slot_at_hub.json's
// features, with step_message added when `feature`; an older openACE
// without it shows the message as the instruction.
Json openace_step_page(const std::string&root,bool feature){
 pane_frame(0);
 std::ifstream ui_in(root+"tests/fixtures/openace/openace_ui.slot_at_hub.json");Json ui;ui_in>>ui;
 if(feature)ui["features"].push_back("step_message");
 const auto projected=project(Json{{"extruder1",Json::object()}},openace_ui_projection(ui),true,"preview");
 std::ifstream in(root+"tests/fixtures/openace/openace_progress.retry.json");Json retry;in>>retry;
 retry["operation"]["message"]="Feeding A2 to Head 2";retry["operation"]["step"]="feed";
 Json data={{"fresh",true},{"owner","openace"},{"session",retry.at("session")},{"job",{{"state","standby"}}},
  {"heads",Json::array({{{"id","h0"}},{{"id","h1"},{"actual",180},{"target",220}}})},
  {"sources",Json::array({{{"id","ace0:1"},{"unit","ace0"},{"slot",1},{"label","A2"},{"kind","ace"}}})},
  {"openace_progress",retry},{"openace_step_message",projected.at("openace_step_message")}};
 OpenAceActivity view;view.update(data,true,"");
 auto result=feature?capture("openace-step-message","openACE activity (running step sentence)",pane_scenario,
   pane_note+"Production: OpenAceActivity with openACE's running message as the step line, no attempt count beside it (openace_progress.retry.json, attempt 2 of 5; openACE reports step_message).")
  :capture("openace-step-message-older","openACE activity (openACE without step_message)",pane_scenario,
   pane_note+"Production: OpenAceActivity for an openACE that does not report step_message: the message is not the step line; openace_step_message="+
   projected.at("openace_step_message").dump()+".");
 view.yield();reset();return result;
}
// openACE config notice (REL-02) on About WonderMaker+, projected from
// openace_ui.slot_at_hub.json with the notice of tests/unified_ui/projection.cpp.
Json openace_config_notice(const std::string&root){
 auto*page=pane_frame(2);
 auto*content=page->children.back();content->inset_x=12;content->inset_y=8; // 670 x 340
 auto*list=box(content,0,0,670,314);
 const char*rows[]={"Device name","Firmware version","Serial number","IP address","Storage","Legal"};
 for(int i=0;i<6;++i){auto*row=box(list,0,i*57,670,56,tile_bg,4);text(row,rows[i],16,14,400,30,MyriadPro_Regular_22,white,1);}
 std::ifstream in(root+"tests/fixtures/openace/openace_ui.slot_at_hub.json");Json ui;in>>ui;
 ui["config_notice"]={{"code","config_notice"},{"head",nullptr},{"source",nullptr},{"tool",nullptr},
  {"message","openACE ignored 1 setting; see the list."},{"resume",false},{"detail","feed_retries is not used by this version."}};
 auto data=project(Json{{"extruder1",Json::object()}},openace_ui_projection(ui),true,"preview");data["fresh"]=true;
 StockDiagnostics view;view.created(page);
 for(const auto&n:fake::nodes)if(n->live&&n->text=="WonderMaker+"){fake::send(n->parent,7);break;}
 view.update(data);
 auto result=capture("openace-config-notice","About WonderMaker+ (openACE settings notice)",pane_scenario,
  pane_note+"Production: StockDiagnostics on stock About with openace_config_notice projected by openace_ui_projection() and project(). Stand-in: the stock About list.");
 view.close();reset();return result;
}
// openACE start-up hold (RB-14): openACE holds START_PRINT paused after a
// failed feed; RESUME on the pause prompt releases it. Without the start_hold
// feature (older openACE) the same data is not a hold and RESUME retries.
Json openace_hold(const std::string&root,bool feature){
 frame(0);
 std::ifstream in(root+"tests/fixtures/openace/openace_ui.slot_at_hub.json");Json ui;in>>ui;
 if(feature)for(const auto*f:{"step_message","start_hold"})ui["features"].push_back(f);
 ui["job"]={{"active",true},{"paused_tool",2},{"resuming",nullptr},{"tools",Json::object()},
  {"hold",{{"id","fil-1-2"},{"state","holding"},{"macro","START_PRINT"},{"tool",2},{"head","Head 2"},
           {"source","A2"},{"reason","Feed failed."},{"actions",Json::array({"resume","cancel","run"})}}}};
 ui["attention"]={{"code","feed_failed"},{"head","h1"},{"source","ace0:1"},{"tool",2},
  {"message","Feed failed. Check the filament path from A2, then use Resume."},{"resume",true}};
 const Json status={{"extruder1",{{"temperature",215.0},{"target",220.0}}},{"print_stats",{{"state","paused"},{"filename","part.gcode"}}}};
 auto data=project(status,openace_ui_projection(ui),true,"preview");
 data["fresh"]=true;data["recovery_tool_retry"]={{"message",""}};
 StockPausePrompt prompt;prompt.update(data);
 const std::string hold=data.contains("openace_hold")?"openace_hold projected":"no openace_hold";
 auto result=feature?capture("openace-hold","openACE start-up hold: RESUME releases it",full_scenario,
   full_note+"Production: StockPausePrompt (ConfirmDialog) for openace_pause_attention; openACE reports start_hold, "+hold+"; RESUME sends "+
   resume_command_for(data)+" (resume_command_for).")
  :capture("openace-hold-older","openACE pause (openACE without start_hold)",full_scenario,
   full_note+"Production: StockPausePrompt (ConfirmDialog) for the same hold data from an openACE that does not report start_hold: "+hold+"; RESUME sends "+
   resume_command_for(data)+" (resume_command_for).");
 prompt.close();reset();return result;
}
Json stop_result(){
 pane_frame(0);fake::top->flags&=~1U;
 StockRecoveryProgress view;
 const Json receipt={{"state","complete"},{"stages",Json::array({{{"name","draining"},{"state","complete"}},{{"name","cooling"},{"state","complete"}},{{"name","cancelling"},{"state","complete"}}})}};
 view.open(fake::top,{{"kind","print_cancel"},{"id","cancel-1"},{"state","complete"},{"fresh",true},{"receipt",receipt}});
 auto result=capture("stop-result","Stop/cancel result",pane_scenario,
  pane_note+"Production: StockRecoveryProgress in cancel mode on the top layer.");
 view.close();fake::top->flags|=1;reset();return result;
}
Json running_now(bool dialog){
 auto*page=pane_frame(0);
 RunningNowView view;
 if(dialog)view.show_save_dialog();
 else{
  RunningNow r;r.begin();r.running("a","First","filament");r.save("b","Second","head");r.end();
  view.update(r,page->children.front());view.tapped("");
 }
 auto result=dialog?capture("running-now-save","RunningNow: Save/Discard",pane_scenario,
   pane_note+"Production: RunningNowView save dialog on the system layer's tab pane."):
  capture("running-now-list","RunningNow list",pane_scenario,
   pane_note+"Production: RunningNowView list on the system layer's tab pane (status bar icon from the same view).");
 view.close_dialog();view.close_list();reset();return result;
}
Json calibration_result(){
 auto*page=pane_frame(2);
 StockCalibrationStatus view;view.created(page);
 const std::string session(32,'a'),next(32,'b'),request(32,'c');view.begin(session,request);
 Json state={{"fresh",true},{"calibration_session",session},{"calibration_failed",""},{"maintenance_worker_returned",false},
  {"calibration_attempt",{{"protocol",1},{"session",session},{"request",request},{"state","complete"},{"error",""}}}};
 view.update(state);
 state["maintenance_save_requested"]=true;
 state["calibration_save_result"]={{"protocol",1},{"session",session},{"request",request},{"state","saved"},{"error",""}};
 view.update(state);
 state={{"fresh",true},{"calibration_session",next},{"calibration_failed",""},{"maintenance_worker_returned",true},
  {"calibration_attempt",Json::object()},{"calibration_save_result",calibration_save_result(
   Json{{"protocol",1},{"state","unconfirmed"},{"session",""},{"request",""},{"error",""}})}};
 view.update(state);
 auto result=capture("calibration-result","Calibration result (saved)",pane_scenario,
  pane_note+"Production: StockCalibrationStatus after a finished calibration and its save restart.");
 view.created(nullptr);reset();return result;
}
Json pause_prompt(const Json&fixture){
 frame(0);
 StockPausePrompt prompt;
 auto paused=fixture;paused["fresh"]=true;paused["owner"]="standalone";paused["session"]="prompt-session";
 paused["job"]={{"state","paused"}};paused["filament_operation"]=Json::object();paused["toolhead_operation"]=Json::object();
 paused["heads"]=Json::array({{{"id","h2"},{"loaded",{{"state","empty"}}}}});
 paused["paused_filament"]={{"available",true},{"head","h2"},{"serviced",false},
  {"origin",{{"head","h2"},{"session","prompt-session"},{"id",std::string(32,'c')},{"file_position",120}}}};
 prompt.update(paused);
 auto result=capture("pause-prompt","Pause prompt (filament needed)",full_scenario,
  full_note+"Production: StockPausePrompt (ConfirmDialog) on the active screen.");
 prompt.close();reset();return result;
}
Json m600_prompt(const Json&fixture){
 frame(0);
 StockPausePrompt prompt;
 auto paused=fixture;paused["fresh"]=true;paused["owner"]="standalone";paused["session"]="m600-session";
 paused["job"]={{"state","paused"}};paused["filament_operation"]=Json::object();paused["toolhead_operation"]=Json::object();
 paused["heads"]=Json::array({{{"id","h2"},{"loaded",{{"state","loaded"}}}}});
 paused["paused_filament"]={{"available",true},{"head","h2"},{"serviced",false},{"filament_change",true},
  {"declared_filament",{{"id",7},{"file_tool",2},{"material","PLA"},{"color","#112233"},{"name","Galaxy Black"}}},
  {"declaration_note",""},
  {"origin",{{"head","h2"},{"session","m600-session"},{"id",std::string(32,'c')},{"file_position",120}}}};
 prompt.update(paused);
 auto result=capture("m600-prompt","Pause prompt (M600 filament change)",full_scenario,
  full_note+"Production: StockPausePrompt (ConfirmDialog) for a hand-fed M600: UNLOAD while the head is loaded, LOAD once empty, beside RESUME and CANCEL.");
 prompt.close();reset();return result;
}
Json dock_rehome(){
 frame(0);
 StockNotice notice;
 notice.show(surface::full_screen(fake::sys),"Confirm "+head_label("h2")+" is clear of the dock and the X/Y travel path is clear. "
  "Stay with the printer while it rehomes. The print will remain paused.","REHOME X/Y");
 auto result=capture("dock-rehome","Dock fault: rehome X/Y",full_scenario,
  full_note+"Production: StockNotice with Runtime::update_dock_rehome's message on the system layer.");
 notice.close();reset();return result;
}
Json power_loss(){
 frame(0);fake::top->flags&=~1U;
 StockRecoveryProgress view;
 view.open(fake::top,{{"id","saved-print"},{"saved_print_offer",true},{"retirement_mode",true},
  {"fresh",true},{"can_continue",true},{"file","part.gcode"},{"message","part.gcode"}});
 auto result=capture("power-loss","Power-loss recovery: Continue at boot",full_scenario,
  full_note+"Production: StockRecoveryProgress saved-print offer on the top layer (card on a full-screen blocker).");
 view.close();fake::top->flags|=1;reset();return result;
}
// recheck: the Re-check screen (header choices); otherwise the Scrub step
// of head 2 with the wire-brush illustration.
Json nozzle_scrub(bool recheck){
 auto*page=pane_frame(2);
 StockNozzleScrub view;view.created(page);
 ScrubView v;
 if(recheck){
  // Re-check, as nozzle_scrub_lifecycle.hpp's scrub_view(ScrubState::Recheck).
  v=ScrubView{ScrubState::Recheck,3,4,true,true,true,true,false,"","","",0,0,{"",""},{"",""},true,{},{},false};
  v.heading="Heads 2 and 4 may not be clean";v.body="Their measurements did not repeat, which usually means residue on the nozzle.";
  v.option_title[0]="Clean again";v.option_detail[0]="Scrub the flagged heads, then measure again.";
  v.option_title[1]="Save anyway";v.option_detail[1]="Keep the offsets as measured.";v.flagged={1,3};
  for(unsigned i=0;i<4;++i)v.rows.push_back({"Head "+std::to_string(i+1),i%2?"0.041 mm":"0.012 mm",i%2?ScrubMark::Flagged:ScrubMark::Passed});
 }else{
  ScrubFacts f{};f.state=ScrubState::Scrub;f.heads=4;f.head=1;f.brush=true;f.confirm_enabled=true;
  v=nozzle_scrub_view(f);
 }
 view.update(v);
 const std::string note=pane_note+"Production: StockNozzleScrub (PageShell, ActionBar, Figure) in the calibration page's tab pane; ";
 auto result=recheck?capture("nozzle-scrub","Nozzle scrub: Re-check",pane_scenario,
   note+"every Re-check action is in the header, nothing to press in the body."):
  capture("nozzle-scrub-scrub","Nozzle scrub: Scrub head 2",pane_scenario,
   note+"Scrub step (wire brush) from nozzle_scrub_view.");
 view.created(nullptr);reset();return result;
}
// The person left a running scrub for another tab: the status-bar icon
// (calibration) and its list entry lead back to it. attention: the scrub
// waits on the person (brush step, cooled head, Re-check choice); the icon
// and the entry carry the yellow badge.
Json running_now_scrub(bool attention=false){
 auto*page=pane_frame(1);
 RunningNow r;RunningNowFacts f;f.calibration="running";f.scrub=attention?"attention":"running";
 report_running_now(r,{{"fresh",true},{"job",{{"state","idle"}}}},f);
 RunningNowView view;view.update(r,page->children.front());view.tapped("");
 auto result=attention?capture("running-now-scrub-attention","RunningNow: nozzle scrub waits on you",pane_scenario,
  pane_note+"Production: RunningNowView icon and list with the scrub's entry (report_running_now, scrub attention): yellow badge "
  "while the scrub waits on the person; no popup. A tap opens the calibration page with the scrub in its current stage."):
  capture("running-now-scrub","RunningNow: nozzle scrub in another tab",pane_scenario,
  pane_note+"Production: RunningNowView list on the system layer's tab pane with the scrub's entry (report_running_now, scrub running); "
  "a tap on the icon or the entry opens the calibration page, where the scrub is shown again in its current stage.");
 view.close_list();reset();return result;
}
}

#include "screen_preview_preload.hpp"
#include "screen_preview_mapping.hpp"
#include "screen_preview_tools.hpp"
#include "screen_preview_procedure.hpp"
#include "screen_preview_editor.hpp"
int main(int argc,char**argv){
 if(argc!=3){std::cerr<<"usage: screen_preview <fixture.json> <openace management fixture.json>\n";return 2;}
 fake::top->flags|=1; // Stock Home keeps the shared top layer hidden.
 Json fixture;{std::ifstream input(argv[1]);input>>fixture;}
 Json ace;{std::ifstream input(argv[2]);input>>ace;}
 // A Moonraker status around the openACE object, projected by production code.
 const Json status={{"webhooks",{{"state","ready"}}},{"print_stats",{{"state","standby"},{"filename",""}}},
  {"extruder",{{"temperature",28.0},{"target",0.0}}},{"extruder1",{{"temperature",31.0},{"target",0.0}}},
  {"extruder2",{{"temperature",29.0},{"target",0.0}}},{"extruder3",{{"temperature",27.0},{"target",0.0}}}};
 Json projected=project(status,ace,true,"preview");
 struct Scenario{std::string id;Json data;};
 const std::vector<Scenario>scenarios={{"fixture",fixture},{"openace1080",projected}};
 Json pages=Json::array();
 for(const auto&s:scenarios){
  pages.push_back(home(s.data,s.id));
  pages.push_back(filament(s.data,s.id));
  pages.push_back(tools(s.data,s.id,0));
  pages.push_back(xyz(s.data,s.id));
 }
 pages.push_back(tools(fixture,"fixture",2));
 auto raise=fixture;raise["bed_raise_available"]=true;
 pages.push_back(xyz(raise,"fixture-bed-raise"));
 pages.push_back(homing("fixture"));
 pages.push_back(probe("editing",false));
 pages.push_back(probe("guide",true));
 std::string root=argv[1];root=root.substr(0,root.find("client-preload/"));
 pages.push_back(probe(pane_scenario,false,"Probe calibration (paper Z, RE-PROBE)",
  pane_note+"Production: StockProbeEditor editing with reprobe_protocol 1 and contact_gap."));
 pages.push_back(bed_level());
 pages.push_back(maintenance_bed_temperature());
 pages.push_back(print_dialog(fixture));
 {
  const char* const families[][2]={{"#97999b","neutral"},{"#d2b48c","brown"},{"#ff0000","red"},{"#ff8000","orange"},{"#ffff00","yellow"},
   {"#00ff00","green"},{"#00ffff","teal-cyan"},{"#0000ff","blue"},{"#9255cc","violet"},{"#ff00ff","pink-magenta"}};
  for(const auto&f:families)pages.push_back(colour_picker(f[0],f[1]));
  // Opacity (WM-74): solid, translucent (80) and clear red.
  for(const auto&o:{std::make_pair("#ff0000","solid-red"),std::make_pair("#ff000080","translucent-red"),std::make_pair("#ff000000","clear-red")})
   pages.push_back(colour_picker(o.first,o.second));
 }
 pages.push_back(openace_activity_page(root));
 pages.push_back(openace_step_page(root,true));
 pages.push_back(openace_step_page(root,false));
 pages.push_back(print_preparation_load_page(root));
 pages.push_back(openace_config_notice(root));
 pages.push_back(stop_result());
 pages.push_back(running_now(false));
 pages.push_back(running_now(true));
 pages.push_back(calibration_result());
 pages.push_back(pause_prompt(fixture));
 pages.push_back(m600_prompt(fixture));
 pages.push_back(openace_hold(root,true));
 pages.push_back(openace_hold(root,false));
 pages.push_back(dock_rehome());
 pages.push_back(power_loss());
 pages.push_back(nozzle_scrub(false));
 pages.push_back(nozzle_scrub(true));
 pages.push_back(running_now_scrub());
 pages.push_back(running_now_scrub(true));
 preload_pages(root,pages);
 mapping_preview::pages(root,pages);
 tools_preview::pages(root,pages);
 procedure_preview::pages(fixture,pages);
 editor_scrolled_pages(pages);
 std::cout<<Json{{"pages",pages},{"scenarios",{{"fixture",fixture},{"openace1080",projected}}}}.dump()<<"\n";
 return 0;
}
