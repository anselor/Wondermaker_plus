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
#include "native/stock_navigation_tabs.hpp"
#include "native/stock_raise_bed.hpp"
#include "native/stock_home_status.hpp"
#include "native/home_mini.hpp"
#include "native/projection.hpp"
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
 if(!n->image.empty())j["image"]=n->image;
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
}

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
 std::cout<<Json{{"pages",pages},{"scenarios",{{"fixture",fixture},{"openace1080",projected}}}}.dump()<<"\n";
 return 0;
}
