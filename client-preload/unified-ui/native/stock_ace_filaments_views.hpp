// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Part of StockAceFilaments (stock_ace_filaments.hpp): rendering of the overview, slot cards, source editor, dryer, adoption and unit views.
#include "stock_ace_filaments.hpp"
#include "ui/filament_trays.hpp"
namespace wmp_ui { namespace native {
inline void StockAceFilaments::update(const Json&data,const std::string&head,int width,int height,int footer){
  // A confirmed standalone owner retires ACE-only views, while keeping any
  // submitted lifecycle receipt for later reconciliation if openACE returns.
  if(mode_of(data).live_standalone()&&
     (unit_preview_.active()||adoption_visible_||!dryer_unit_.empty()||(source_editor_.is_object()&&source_editor_.value("kind",std::string())=="ace")))discard_drafts();
  if(!dryer_unit_.empty()&&(snapshot_.value("dryer_session",Json())!=data.value("dryer_session",Json())
    ||snapshot_.value("dryers",Json::object()).value(dryer_unit_,Json::object()).value("session",Json())
      !=data.value("dryers",Json::object()).value(dryer_unit_,Json::object()).value("session",Json()))){dryer_temperature_=dryer_minutes_=0;dryer_material_.clear();dryer_choose_profile_=false;}
  if(!dryer_material_.empty()&&
    dryer_profile(data.value("dryers",Json::object()).value(dryer_unit_,Json::object()),dryer_material_).is_null())
   dryer_material_.clear();
  bind_initial_editor_readback(data);
  snapshot_=data;selected_head_=head;observe_adoption(data);
  fresh_=data.value("fresh",false)&&mode_of(data).controlled();
  if(!valid(pane_)||width<640||height<300)return;
  std::string adopted_unit;
  if(adoption_visible_&&fresh_&&adoption_.atomic()&&adoption_.operation().is_object()&&
     adoption_.operation().value("state","")=="complete"&&
     snapshot_.value("session","")==adoption_.operation().value("session","")){
   adopted_unit=adoption_.operation().value("unit","");
   adoption_visible_=false;
  }
  if(adoption_visible_&&adopted_unit_available()){
   if(unit_preview_.begin(snapshot_,adoption_.candidate().value("logical_name",""))){
    unit_notice_.clear();adoption_visible_=false;quick_assign_=false;
    remove_confirmation_.close();pending_scroll_=0;
   }
  }
  const bool modal=modal_active();
  stock_dialog_backdrop(pane_);
  if(modal){
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(pane_,lv::theme::panel,0);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(pane_,255,0);
  }
  const bool scrollable=!modal||unit_preview_.active()||(source_editor_.is_object()&&palette_supported());
  fn<void(*)(void*,unsigned)>(scrollable?lv_obj_add_flag:lv_obj_clear_flag)(pane_,16);
  const bool head_tabs=data.value("head_tabs_visible",true);
  constexpr int head_tabs_height=52;
  const int pane_height=modal?height-16:height-(!head_tabs?4:head_tabs_height+4)-footer;
  rect(pane_,modal?8:0,modal?8:!head_tabs?0:head_tabs_height,modal?width-16:width,pane_height);
  if(modal)width-=16;
  fit_open_lists();
  auto units=data.value("units",Json::array()),sources=data.value("sources",Json::array()),candidates=data.value("candidates",Json::array());
  if(!mode_of(data).openace()){units=Json::array();candidates=Json::array();}
  Json presence=Json::object();for(const auto&h:data.value("heads",Json::array()))presence[h.value("id","")]=h.value("loaded",Json::object());
  const auto notice=unit_preview_.active()?unit_notice_:data.value("openace_attention","");
  const auto hub=hub_search_text(data);
  const auto key=Json{{"notice",notice},{"hub",hub},{"details_ready",filament_details_ready(data)},{"filament_repairs",data.value("filament_repairs",Json::array())},{"management_capabilities",data.value("capabilities",Json::object())},{"dryers",data.value("dryers",Json::object())},{"dryer_result",dryer_result?dryer_result(dryer_unit_):Json::object()},{"dryer_material",dryer_material_},{"dryer_choose_profile",dryer_choose_profile_},{"dryer_temperature",dryer_temperature_},{"dryer_minutes",dryer_minutes_},{"removal_available",data.value("capabilities",Json::object()).value("remove_unit",false)},{"mapping_table",data.value("tool_map_table",Json())},{"mapping_capacity",data.value("tool_map_capacity",Json())},{"mapping_revision",data.value("ace_config_revision",Json())},{"mapping_available",data.value("capabilities",Json::object()).value("save_assignments",false)},{"mapping_result",data.value("tool_map_operation",Json::object())},{"owner",data.value("owner","")},{"load_temperature",load_temperature_notice()},{"declared_hint",declared_hint(data)},{"presence",presence},{"dryer_unit",dryer_unit_},{"slot_menu",slot_menu_},{"units",units},{"sources",sources},{"routes",data.value("routes",Json::array())},{"candidates",candidates},{"head",head},{"fresh",fresh_},{"adoption_visible",adoption_visible_},{"adoption",adoption_.candidate()},{"adoption_settings",adoption_.settings()},{"adoption_operation",adoption_.operation()},{"adoptable",adoption_.can_confirm(data)},{"adoption_editor_revision",adoption_visible_?data.value("openace_editor_revision",Json()):Json()},{"colour_save_ready",colour_save_ready_},{"catalogue",data.value("filament_catalogue",Json::array())},{"temperature_input",bool(filament_temperature_input)},{"source_temperature",source_temperature_},{"profile_draft",profile_draft_},{"source_colour",source_colour_},{"brand_picker",brand_picker_},{"brand_page",brand_page_},{"source_brand",source_brand_},{"source_material",source_material_},{"source_appearance",source_appearance_},{"source_palette",source_palette_},{"brands",data.value("brands",Json::array())},{"filament_position",data.value("filament_position",Json::object())},{"source_notice",source_notice_},{"source_editor",source_editor_},{"source_valid",source_editor_valid()},{"unit",unit_preview_.draft()},{"draft",unit_preview_.assignments()},{"slot",unit_preview_.slot()},{"quick_assign",quick_assign_},{"draft_valid",unit_preview_.valid(data)},{"idle",AceUnitPreview::idle(data)}}.dump();
  if(layout_==key&&width_==width&&height_==height)return;
  int scroll=pending_scroll_>=0?pending_scroll_:fn<int(*)(void*)>(lv_obj_get_scroll_y)(pane_);pending_scroll_=-1;
  const auto view=source_editor_.is_object()?(brand_picker_?"brands:":"source:")+source_editor_.value("id",""):
   unit_preview_.active()?"unit":!dryer_unit_.empty()?"dryer:"+dryer_unit_:adoption_visible_?"adoption":"overview";
  if(view_!=view){tree_.clear();fn<void(*)(void*)>(lv_obj_clean)(pane_);view_=view;}
  RenderFrame render(*this,scroll);layout_=key;width_=width;height_=height;
  if(adoption_visible_&&adoption_.active()){render_adoption(width);fn<void(*)(void*)>(lv_obj_update_layout)(pane_);fn<void(*)(void*,int,int)>(lv_obj_scroll_to_y)(pane_,scroll,0);return;}
  if(!dryer_unit_.empty()){render_dryer(width);return;}
  if(source_editor_.is_object()){render_source(width);fn<void(*)(void*)>(lv_obj_update_layout)(pane_);fn<void(*)(void*,int,int)>(lv_obj_scroll_to_y)(pane_,scroll,0);return;}
  if(unit_preview_.active()){render_unit(width,notice);fn<void(*)(void*)>(lv_obj_update_layout)(pane_);fn<void(*)(void*,int,int)>(lv_obj_scroll_to_y)(pane_,scroll,0);return;}
  int y=0;
  if(!hub.empty()){label(pane_,hub,12,y,width-24,80);y+=86;}
  if(!notice.empty()){label(pane_,notice,12,y,width-24,48);y+=52;}
  // Status feedback uses existing headings so updates never shift targets.
  if(mode_of(data).openace()&&adoption_.operation().is_object()&&
     adoption_.operation().value("state","")!="complete"){
   button(pane_,"adopt-status","ACE registration: "+adoption_.operation().value("state","unknown")+" - View",12,y,width-24,46);y+=52;
  }
  const auto mapping=data.value("tool_map_operation",Json::object());
  if(mode_of(data).openace()&&(mapping.value("state","")=="pending"||mapping.value("state","")=="unknown")){
   label(pane_,mapping.value("state","")=="pending"?"Saving slot assignments":"Last mapping save is unconfirmed. Review current assignments before saving again.",12,y,width-24,52);y+=58;
   if(mapping.value("state","")=="unknown"&&mapping.value("readback_allowed",false)){
    button(pane_,"mapping-refresh","Refresh save result",12,y,width-24,42);y+=48;
   }
  }
  // Display attention on this page when openACE has identified an issue.
  // A configured route alone does not show that the current print uses it.
  if(fresh_&&mode_of(data).openace()){
   for(const auto&repair:data.value("filament_repairs",Json::array())){
    if(!repair.is_object()||!repair.value("label",Json()).is_string()||!repair.value("reason",Json()).is_string())continue;
    label(pane_,repair.at("label").get<std::string>()+"\n"+repair.at("reason").get<std::string>(),12,y,width-24,92);y+=98;
   }
  }
  for(const auto&candidate:candidates){
   auto name=candidate.value("name","New ACE unit"),device=candidate.value("device_label","");
   if(!device.empty()&&device!=name)name+=" - "+device;
   // openACE has not yet confirmed which ACE this is: no Adopt until its UID arrives.
   const bool identifying=candidate.value("identifying",false);
   button(pane_,"adopt:"+candidate.value("id",""),"Adopt "+name,12,y,width-24,46,!adoption_.pending()&&!identifying);y+=52;
   if(identifying){lv::colour(label(pane_,AceAdoption::identifying_text(),12,y,width-24,24),lv::theme::muted);y+=28;}
  }
  if(mode_of(snapshot_).openace()&&units.empty()&&candidates.empty()){
   label(pane_,fresh_?"Connect an ACE unit to begin setup.":"ACE status unavailable. Waiting for connection.",12,y,width-24,28);y+=36;
  }
  bool animate_reveal=false;
  const auto reveal=[&](const std::string&key,int top,int group_height){
   if(slot_menu_.empty()||reveal_group_!=key)return;
   const int prior=scroll;
   if(top<scroll||pane_height<group_height)scroll=top;
   else if(top+group_height>scroll+pane_height)scroll=top+group_height-pane_height;
   animate_reveal=scroll!=prior;
  };
  const int tile_w=FilamentTrays::tile_w(width);
  for(const auto&unit:units){
   const auto id=unit.value("id","");
   const bool connected=unit.value("connected",false);
   const bool hidden=fresh_&&!connected;
   if(!hidden&&!adopted_unit.empty()&&adopted_unit==id)scroll=std::max(0,y-(head_tabs?head_tabs_height:8));
   const auto key="unit:"+id;
   if(!hidden)reveal(key,y,FilamentTrays::unit_h);
   auto*box=FilamentTrays::tray(tree_,pane_,key,y,width,FilamentTrays::unit_h);
   // Keep the widgets alive if a connection change arrives mid-gesture.
   fn<void(*)(void*,unsigned)>(hidden?lv_obj_add_flag:lv_obj_clear_flag)(box,1);
   for(int slot=0;slot<4;++slot){Json source;
    for(const auto&s:sources)if(ace_source(s)&&s.value("unit","")==id&&s.value("slot",-1)==slot){source=s;break;}
    const int x=FilamentTrays::tile_x(width,slot);
    if(source.is_null()){
     FilamentTrays::Tile m;m.title="Slot "+std::to_string(slot+1);m.detail="Unavailable";
     auto*t=FilamentTrays::tile(tree_,box,"slot:"+std::to_string(slot)+":unavailable",x,tile_w,m);
     fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(t,2);continue;
    }
    slot_tile(box,source,head,x,tile_w,ace_slot_title(source,slot),width);
   }
   // Footer row: unit name, dryer, Edit unit.
   const int fy=FilamentTrays::footer_y(),tw=FilamentTrays::tray_w(width);
   TileArt::label(tree_,box,"unit-name",ace_unit_name(units,id)+(!fresh_?" - status unavailable":""),12,fy+11,tw-24-124-112-16,26,MyriadPro_Regular_20,lv::theme::text);
   const auto dry=dryer_status(id);const auto phase=dry.value("state","unknown");
   const bool on=phase=="starting"||phase=="keeping",off=phase=="stop";
   const auto humidity=dry.value("humidity_percent",Json());
   auto dryer_caption=on?dryer_countdown(dry):off?"Dryer Off":"Dryer ?";
   if(humidity.is_number()&&(on||off))
    dryer_caption=std::to_string(humidity.get<int>())+"%  "+(on?dryer_caption:"Off");
   auto*control=button(box,"dryer:"+id,dryer_caption,tw-FilamentTrays::pad-112-8-124,fy,124,FilamentTrays::footer_h);
   auto*caption=fn<void*(*)(void*,int)>(lv_obj_get_child)(control,0);rect(caption,32,(FilamentTrays::footer_h-24)/2,86,24);
   // Neutral sun + question mark: unknown is not the confirmed-off gray state.
   sun(control,8,(FilamentTrays::footer_h-20)/2,on?0xffffa52bU:off?lv::theme::muted:lv::theme::text);
   button(box,"unit:"+id,"Edit unit",tw-FilamentTrays::pad-112,fy,112,FilamentTrays::footer_h);
   if(!hidden)y+=FilamentTrays::unit_h+FilamentTrays::gap;
   if(fresh_&&unit.value("unidentified",false)){
    // openACE cannot tell whether an attached ACE is this unit: it is removed
    // and the attached ACE is added again as a new unit.
    label(pane_,unidentified_line(unit,id),12,y,width-164,56);
    auto*remove=button(pane_,"unit-remove:"+id,"Remove",width-140,y+4,128,48,
     AceUnitPreview::idle(snapshot_)&&snapshot_.value("capabilities",Json::object()).value("remove_unit",false));
    fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(remove,0xffa52b2bU,0);
    fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(remove,255,0);
    y+=62;
   }
   // The unit's current error from openACE, as written (e.g. a port still
   // being identified); gone when openACE clears it.
   if(fresh_&&!unit.value("unidentified",false)&&unit.value("error",Json()).is_string()){
    label(pane_,ace_unit_name(units,id)+": "+unit.at("error").get<std::string>(),12,y,width-24,52);
    y+=58;
   }
   const auto&adoption=adoption_.operation();
   if(fresh_&&adoption.is_object()&&adoption.value("action","")=="adopt_atomic"&&
      adoption.value("state","")=="complete"&&adoption.value("session","")==snapshot_.value("session","")&&
      adoption.value("unit","")==id&&!unit.value("connected",false)){
    const auto detail=adoption.value("message","");
    label(pane_,detail.empty()?"The ACE was registered but is unavailable.":detail,12,y,width-24,60);
    y+=66;
   }
  }
  // Hand-fed heads no ACE slot feeds share the External tray, by physical head.
  Json external=Json::array();
  for(unsigned index=0;index<4;++index){
   const auto physical_head="h"+std::to_string(index);bool assigned=false;
   for(const auto&other:sources)if(ace_source(other)&&other.value("head","")==physical_head)assigned=true;
   if(assigned)continue;
   for(const auto&source:sources)if(external_source(source)&&source.value("head","")==physical_head){external.push_back(source);break;}
  }
  if(!external.empty()){
   reveal("external",y,FilamentTrays::external_h);
   auto*box=FilamentTrays::tray(tree_,pane_,"external",y,width,FilamentTrays::external_h);
   for(std::size_t i=0;i<external.size();++i)slot_tile(box,external[i],head,FilamentTrays::tile_x(width,int(i)),tile_w,head_label(external[i].value("head",""),external[i].value("name","")),width);
   TileArt::label(tree_,box,"name",fresh_?"External":"External - status unavailable",FilamentTrays::pad,FilamentTrays::pad+FilamentTrays::external_tile_h+4,FilamentTrays::tray_w(width)-2*FilamentTrays::pad,22,MyriadPro_Regular_16,lv::theme::text,2);
   y+=FilamentTrays::external_h+FilamentTrays::gap;
  }
  if(units.empty()&&y==0)label(pane_,"No ACE units registered",12,0,width-24,28);
  fn<void(*)(void*)>(lv_obj_update_layout)(pane_);
  // Avoid canceling the native ease-out scroll on an unrelated refresh.
  if(scroll!=fn<int(*)(void*)>(lv_obj_get_scroll_y)(pane_))
   fn<void(*)(void*,int,int)>(lv_obj_scroll_to_y)(pane_,scroll,animate_reveal?1:0);
  reveal_group_.clear();
 }
inline void StockAceFilaments::appearance_tiles(void*parent,const Json&identity,int width,int height,bool circular,int inset){
  const auto tiles=filament_appearance_tiles(identity,width-2*inset,height-2*inset);
  if(tiles.empty())return;
  if(circular){
   auto*mask=panel(parent,inset,inset,width-2*inset,height-2*inset,"appearance-mask");
   stock_dialog_backdrop(mask);fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(mask,2);
   clip_appearance(mask,32767);parent=mask;width-=2*inset;height-=2*inset;
  }else clip_appearance(parent);
  for(const auto&t:tiles){
   auto*tile=panel(parent,t.x,t.y,t.w,t.h);
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(tile,t.colour,0);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(tile,255,0);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_radius)(tile,0,0);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_border_width)(tile,0,0);
   fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(tile,2);
  }
 }
// One slot tile (ACE slot or hand-fed head) in its tray, with today's
// content and actions: tap opens the slot menu; a hand-fed head offers Load
// when empty and Unload for filament nobody recorded.
inline void StockAceFilaments::slot_tile(void*tray,const Json&s,const std::string&head,int x,int width,const std::string&title,int pane_width){
  auto identity=s.value("identity",Json::object());
  const bool ace_empty=ace_source(s)&&s.value("present",Json())==Json(false);
  bool empty=ace_empty,loaded=false,corrective_unload=false,loadable_head=false,swap_head=false;
  for(const auto&h:snapshot_.value("heads",Json::array()))if(h.value("id","")==s.value("head","")){
   const auto state=h.value("loaded",Json::object());
   loaded=state.value("state","")=="loaded"&&state.value("source","")==s.value("id","");
   corrective_unload=state.value("state","")=="in_transit"&&state.value("unload_review_source","")==s.value("id","");
   loadable_head=state.value("state","")=="empty"||
    (state.value("state","")=="in_transit"&&state.value("load_allowed",false));
   // A head loaded from another ACE slot swaps to this one (openACE unloads, then loads).
   swap_head=ace_source(s)&&ModePolicy::swap(state,s.value("id",""));
  }
  const bool external=external_source(s);
  if(external){
   // Configured defaults are useful in the loading editor, but they are not
   // evidence of the filament physically present in a standalone head.
   identity=Json::object();
   for(const auto&h:snapshot_.value("heads",Json::array()))if(h.value("id","")==s.value("head","")){
    const auto state=h.value("loaded",Json::object());empty=state.value("state","")=="empty";
    if(loaded)identity=state.value("identity",Json::object());
   }
  }
  if(empty)identity=Json::object();
  const auto assigned=s.value("head","");
  const bool valid_head=TileArt::head_index(assigned)>=0;
  FilamentTrays::Tile m;m.title=title;m.identity=identity;m.empty=ace_empty||(external&&empty);
  // An ACE slot: its head icon right of the slot id (the struck ring
  // without a head path), then brand and material. A hand-fed head (its
  // circled number as the title): brand, material.
  const auto brand=identity.empty()?"Unknown filament":identity_display_text(identity,"brand","Unknown brand");
  if(external){m.title_head=TileArt::head_index(s.value("head",""));m.detail=empty?"":brand;m.target=empty||identity.empty()?"":identity.value("material","Unknown");}
  else{
   m.head=valid_head?TileArt::head_index(assigned):-1;
   m.detail=ace_empty?"Empty":identity.empty()?"Unknown filament":brand+" "+identity.value("material","Unknown");
  }
  const int tile_h=external?FilamentTrays::external_tile_h:FilamentTrays::tile_h;
  auto*tile=FilamentTrays::tile(tree_,tray,s.value("id",""),x,width,m,tile_h);
  if(empty&&external)button(tile,"load-source:"+s.value("id",""),"Load",6,tile_h-54,width-12,48,s.value("available",false));
  // Filament the head sensor sees but nobody recorded (HEAD-LOADED, unknown
  // material): Unload on the tile. An ACE-fed head unloads through openACE.
  else if(loaded&&external&&identity.empty())button(tile,"unload-source:"+s.value("id",""),"Unload",6,tile_h-54,width-12,48,fresh_);
  bind(tile,"menu:"+s.value("id",""));
  enabled(tile,fresh_);
  fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_opa)(tile,(head.empty()||assigned==head)?255:100,0);
  if(slot_menu_==s.value("id","")){
   // The slot menu covers the tray's tile row.
   auto*menu=FilamentTrays::menu(tree_,tray,pane_width,s.value("id",""),title,tile_h);
   // Observe deletion when changing views: LVGL may reuse this address for
   // another widget before the next menu opens. Validity alone is insufficient.
   bind(menu,"");slot_menu_object_=menu;
   const bool ready=!assigned.empty();
   const bool unload=loaded||corrective_unload;
   const bool load=s.value("available",false)&&(external?empty:(loadable_head||swap_head));
   std::vector<std::pair<std::string,std::string>>items{{"edit:"+slot_menu_,"Edit"}};
   if(load)items.push_back({"load-source:"+slot_menu_,"Load"});
   if(unload)items.push_back({"unload-source:"+slot_menu_,"Unload"});
   items.push_back({"menu-close","Cancel"});
   const int bw=FilamentTrays::menu_button_w(pane_width,int(items.size()));
   for(std::size_t i=0;i<items.size();++i){
    const bool motion=items[i].second=="Load"||items[i].second=="Unload";
    button(menu,items[i].first,items[i].second,FilamentTrays::menu_buttons_x+int(i)*(bw+8),(tile_h-48)/2,bw,48,!motion||ready);
   }
  }
 }
inline void StockAceFilaments::render_brand(int width,const std::string&selected,bool editable,int y){
  auto*p=button(pane_,"source-brand",selected,156,y,width-168,46,editable);
  auto*caption=fn<void*(*)(void*,int)>(lv_obj_get_child)(p,0);
  fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(caption,reinterpret_cast<void*>(MyriadPro_Regular_20),0);
  fn<void(*)(void*,int,int)>(lv_obj_set_size)(caption,width-180,26);
  fn<void(*)(void*,int,int,int)>(lv_obj_align)(caption,1,0,10);
  fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_text_align)(caption,0,0);
 }
inline void StockAceFilaments::render_brand_picker(int width){
  header_title("Select brand",12,2,width-150);
  header_action("source-back","BACK",width-112,100,true);
  KeyedControls::rule(tree_,pane_,12,34,width-24,lv::theme::rule);
  const unsigned count=brands_per_page(),pages=std::max(1U,unsigned((brand_options_.size()+count-1)/count));
  brand_page_=std::min(brand_page_,pages-1);
  const int cell=(width-40)/3;
  for(unsigned n=0;n<count&&brand_page_*count+n<brand_options_.size();++n){
   const auto&name=brand_options_[brand_page_*count+n];
   auto caption=name;if(caption.size()>18){const auto space=caption.rfind(' ',18);if(space!=std::string::npos)caption[space]='\n';}
   auto*p=button(pane_,"source-brand-choice:"+name,caption,12+(n%3)*(cell+8),44+(n/3)*48,cell,42,!identity_busy_&&source_editor_valid());
   const bool selected=name==identity_display_text(draft_identity(),"brand","Generic");
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(p,selected?0xffbf4900U:0xff53555aU,0);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(p,255,0);
  }
  const int bottom=height_-62;
  button(pane_,"source-brand-prev","Previous",12,bottom,150,38,brand_page_>0);
  label(pane_,std::to_string(brand_page_+1)+" / "+std::to_string(pages),width/2-36,bottom+6,72,26);
  button(pane_,"source-brand-next","Next",width-162,bottom,150,38,brand_page_+1<pages);
 }
inline void StockAceFilaments::render_material_preview(int width){
  label(pane_,"Material selection - preview",12,0,width-24,28);
  label(pane_,"Current: "+draft_identity().value("material","Unknown"),12,34,width-24,28);
  label(pane_,"Example choices only. Material/profile changes are not connected yet.",12,68,width-24,48);
  const char*examples[]={"PLA","PETG","ABS","ASA","TPU","PA","PC"};
  const int cell=(width-32)/3;
  for(int i=0;i<7;++i)button(pane_,"material-preview-choice",examples[i],12+(i%3)*(cell+4),124+(i/3)*48,cell,40,false);
  button(pane_,"source-back","Back to filament settings",12,280,300,38);
 }
inline void StockAceFilaments::header_action(const std::string&id,const std::string&text,int x,int width,bool enabled,int height){
  bind(KeyedControls::header_action(tree_,pane_,id,text,x,width,enabled,height),id);
 }
inline void StockAceFilaments::header_rule(int width,int y){
  KeyedControls::rule(tree_,pane_,12,y,width-24,0xff55575aU);
 }
inline void StockAceFilaments::sun(void*parent,int x,int y,std::uint32_t colour){
  const int parts[][4]={{6,6,8,8},{9,0,2,4},{9,16,2,4},{0,9,4,2},{16,9,4,2},{2,2,3,3},{15,2,3,3},{2,15,3,3},{15,15,3,3}};
  for(unsigned i=0;i<9;++i){auto*p=panel(parent,x+parts[i][0],y+parts[i][1],parts[i][2],parts[i][3]);stock_dialog_backdrop(p);
   fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(p,2);
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(p,colour,0);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(p,255,0);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_radius)(p,i?0:4,0);
  }
 }
inline void StockAceFilaments::render_dryer(int width){
  std::string name=ace_unit_name(snapshot_.value("units",Json::array()),dryer_unit_);if(name.empty())name="ACE unit";
  const auto data=dryer_status(dryer_unit_);const auto state=data.value("state","unknown");
  const std::string title="Dryer";
  const bool can_start=dryer_start_applicable(),can_stop=dryer_stop_applicable();
  const bool has_action=can_start||can_stop;
  header_title(name+" - "+title,12,2,width-(has_action?244:140));
  header_action("dryer-close","CLOSE",width-(has_action?220:112),100,true);
  if(can_stop)header_action("dryer-stop","STOP",width-112,100,true);
  else if(can_start)header_action("dryer-start","START",width-112,100,dryer_start_ready());
  KeyedControls::rule(tree_,pane_,12,34,width-24,lv::theme::rule);
  auto number=[&data](const char*key){const auto value=data.value(key,Json());return value.is_number()?std::to_string(int(value.get<double>())):std::string("--");};
  const bool compact=data.value("native_openace",false);
  const bool show_humidity=data.value("humidity_percent",Json()).is_number();
  if(show_humidity)label(pane_,"Humidity: "+number("humidity_percent")+" %",12,44,width/2-24,28);
  const auto target=state=="stop"?std::string("off"):number("target_c")+" C";
  label(pane_,"Temperature: "+number("temperature_c")+" C / "+target,show_humidity?width/2:12,44,width/2-12,28);
  const std::string status=state=="keeping"?"Drying":state=="starting"?"Starting":state=="stopping"?"Stopping":state=="stop"?"":state=="ptc_error"?"Dryer heater fault":state=="ntc_error"?"Dryer temperature sensor fault":state=="error"?"Dryer fault":"Status unavailable";
  if(!status.empty())label(pane_,status,12,78,width-24,24);
  if(state=="keeping"||state=="starting"||state=="stopping"){
   const bool feeding=data.value("policy",Json::object()).value("feeding",false);
   label(pane_,dryer_countdown(data)+" left"+(feeding?" / Reduced while printing":""),12,104,width-24,24);
  }
  int notice_y=254;
  if(can_start&&data.contains("policy")){
   const auto policy=data.value("policy",Json());
   const auto profile=dryer_profile(data,dryer_material_);
   if(!profile.is_null()){
    const auto material=profile.at("material").get<std::string>();
    const auto choices=policy.value("choices",Json::array());
    label(pane_,"Profile:",12,91,100,28);
    button(pane_,"dryer-choose-profile",
     material+" "+std::to_string(profile.at("effective").get<int>())+" C",118,81,138,44,!choices.empty());
    label(pane_,"Duration:",12,145,100,28);
    button(pane_,"dryer-duration",dryer_time(dryer_duration(profile)),118,135,138,44,bool(dryer_input));
    if(dryer_choose_profile_){
     int index=0;
     for(const auto&option:choices){
      if(!option.is_object())continue;
      const auto token=option.value("material",Json());
      if(!token.is_string())continue;
      const auto candidate=dryer_profile(data,token.get<std::string>());
      if(candidate.is_null())continue;
      const int column=(width-32)/4;
      button(pane_,"dryer-profile:"+token.get<std::string>(),
        token.get<std::string>()+" "+std::to_string(candidate.at("effective").get<int>())+" C",
        12+(index%4)*column,188+(index/4)*42,column-6,38);
      if(++index==8)break;
     }
     notice_y=188+((index+3)/4)*42;
    }
   }else label(pane_,"No drying profile is available. Check the loaded materials.",12,128,width-24,48);
  }else if(!data.contains("policy")&&(!compact||can_start)){
   label(pane_,"New target",12,150,132,28);button(pane_,"dryer-target",dryer_temperature_?std::to_string(dryer_temperature_)+" C":"Set target",156,140,168,44,dryer_available()&&bool(dryer_input));
   label(pane_,"Duration",width/2+12,150,100,28);button(pane_,"dryer-duration",dryer_minutes_?dryer_time(dryer_minutes_):"Set hours",width-172,140,160,44,dryer_available()&&bool(dryer_input));
  }
  auto receipt=dryer_result?dryer_result(dryer_unit_):Json::object();
  if(receipt.empty())receipt=snapshot_.value("dryer_operations",Json::object()).value(dryer_unit_,Json::object());
  if(receipt.value("session",Json())!=snapshot_.value("dryer_session",Json())
    ||receipt.value("unit_session",Json())!=data.value("session",Json()))receipt=Json::object();
  const auto result=receipt.value("result",Json::object());const auto outcome=result.value("state","");
  std::string notice=!dryer_available()?"Dryer control unavailable for this unit.":outcome=="acknowledged"||outcome=="pending"?"":result.value("reason","");
  if(!notice.empty())label(pane_,notice,12,notice_y,width-24,48);
 }
inline void StockAceFilaments::bind_initial_editor_readback(const Json&data){
  if(!source_editor_.is_object()||!source_context_.is_object()||
     !mode_of(source_context_).openace()||!source_context_.value("openace_editor_supported",false)||
     source_context_.contains("openace_editor")||!data.contains("openace_editor")||!data.value("fresh",false)||
     !data.value("capabilities",Json::object()).value("save_identity",false))return;
  // The first contextual read enriches the same draft only. An actual owner,
  // configuration, identity or print change still requires reopening.
  for(const auto*key:{"owner","session","ace_config_revision","openace_editor_revision","job"})
   if(data.value(key,Json())!=source_context_.value(key,Json()))return;
  Json selected;
  for(const auto&source:data.value("sources",Json::array()))if(source.value("id","")==source_editor_.value("id","")){
   if(selected.is_object())return;
   for(const auto*key:{"kind","head","unit","slot","accepted_identity"})
    if(source.value(key,Json())!=source_editor_.value(key,Json()))return;
   selected=source;
  }
  if(selected.is_object()){source_editor_=std::move(selected);source_context_=data;}
 }
inline void StockAceFilaments::render_source(int width){
  if(brand_picker_){render_brand_picker(width);return;}
  if(material_preview_){render_material_preview(width);return;}
  const auto identity=draft_identity();
  std::string title=source_editor_.value("name",source_editor_.value("id",""));
  if(ace_source(source_editor_)){
   const auto unit=ace_unit_name(snapshot_.value("units",Json::array()),source_editor_.value("unit",""));if(!unit.empty())title=unit+" - "+title;
  }else title="External - "+title;
  if(loading_)title="Load filament - "+source_editor_.value("name","");
  if(preload_.on)title=preload_.title;
  header_title(title,12,2,preload_.on?width-(preload_.single?300:436):width-244);
  // A preload page's header targets are 48 px tall: the body starts below them.
  const int dy=preload_.on?KeyedControls::preload_header_height-KeyedControls::header_action_height:0;
  KeyedControls::rule(tree_,pane_,12,34+dy,width-24,lv::theme::rule);
  const bool waiting_for_editor=snapshot_.value("openace_editor_supported",false)&&!snapshot_.contains("openace_editor");
  const bool editable=!identity_busy_&&!waiting_for_editor&&source_editor_valid();
  label(pane_,"Brand",12,56+dy,136,28);
  label(pane_,"Material",12,112+dy,136,28);
  label(pane_,"Colour",12,168+dy,136,28);
  render_brand(width,identity_display_text(identity,"brand","Generic"),editable,44+dy);
  auto*materials=KeyedControls::form_dropdown(tree_,pane_,"material",156,100+dy,width-168,46);
  material_options_.clear();
  for(const auto&name:snapshot_.value("materials",Json::array({"PLA","PETG","ABS","ASA","TPU","PA","PC"})))if(name.is_string())material_options_.push_back(name.get<std::string>());
  const auto current=identity.value("material","");
  if(std::find(material_options_.begin(),material_options_.end(),current)==material_options_.end())material_options_.push_back(current);
  unsigned selected=0;std::string options;
  for(unsigned i=0;i<material_options_.size();++i){if(i)options+="\n";options+=material_options_[i];if(material_options_[i]==current)selected=i;}
  dropdown(materials,options,selected);
  bind(materials,"material-dropdown");enabled(materials,editable);
  // "#ff0000", "#ff0000 · Translucent 50%", or "Clear".
  const auto colour_text=filament_colour_caption(identity);
  label(pane_,colour_text,256,168+dy,width-268,28);
  auto*swatch=panel(pane_,156,156+dy,88,48);std::uint32_t colour=lv::theme::muted;
  stock_rgb(source_colour_.empty()?identity_display_text(identity,"color",""):source_colour_,colour);
  fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(swatch,colour,0);
  fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(swatch,255,0);
  fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(swatch,2);
  bind(swatch,"source-colour");
  appearance_tiles(swatch,identity,88,48);
  enabled(swatch,editable);
  const bool appearance_supported=mode_of(snapshot_).standalone();
  if(appearance_supported){
   label(pane_,"Appearance",12,224+dy,136,28);
   auto*appearance=KeyedControls::form_dropdown(tree_,pane_,"appearance",156,212+dy,width-168,46);
   const auto a=identity_display_text(identity,"appearance","standard");
   dropdown(appearance,"Standard\nGradient\nCo-extrusion",a=="gradient"?1:a=="co-extrusion"?2:0);
   bind(appearance,"appearance-dropdown");enabled(appearance,editable);
  }
  // Gradient and Co-extrusion: one 56 x 48 swatch per extra colour (tap to
  // pick it again), "+" while another is allowed, "Remove" for the last one
  // while more than one remains.
  const bool palette_visible=palette_supported()&&palette_appearance(identity);
  if(palette_visible){
   const auto palette=identity.value("additional_colors",Json::array());
   const auto limit=filament_extra_colour_limit(identity.value("appearance","standard"));
   label(pane_,"Extra colours",12,280+dy,136,28);
   int x=156;
   for(unsigned index=0;index<palette.size();++index,x+=64){
    auto*swatch=panel(pane_,x,268+dy,56,48,"extra-swatch:"+std::to_string(index));std::uint32_t colour=lv::theme::muted;
    stock_rgb(additional_colour(index),colour);
    fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(swatch,colour,0);
    fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(swatch,255,0);
    fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(swatch,2);
    appearance_tiles(swatch,Json{{"color",additional_colour(index)}},56,48);
    bind(swatch,"extra-colour:"+std::to_string(index));enabled(swatch,editable);
   }
   if(palette.size()<limit){button(pane_,"extra-colour:"+std::to_string(palette.size()),"+",x,268+dy,56,48,editable);x+=64;}
   if(palette.size()>1)button(pane_,"remove-extra-colour","Remove",x,268+dy,96,48,editable);
  }
  const int appearance_offset=(appearance_supported?56:0)+(palette_visible?56:0);
  profile_options_.clear();
  if(mode_of(snapshot_).standalone())for(const auto&profile:snapshot_.value("filament_catalogue",Json::array()))if(profile.is_object()&&profile.contains("identity"))profile_options_.push_back(profile);
  if(!profile_options_.empty()){
   label(pane_,"Profile",12,224+appearance_offset+dy,136,28);
   auto*profiles=KeyedControls::form_dropdown(tree_,pane_,"profile",156,212+appearance_offset+dy,width-168,46);
   std::string names="Custom";unsigned selected_profile=0;
   for(unsigned i=0;i<profile_options_.size();++i){names+="\n"+profile_options_[i].value("name","");if(profile_options_[i].value("name","")==profile_name_)selected_profile=i+1;}
   dropdown(profiles,names,selected_profile);
   bind(profiles,"profile-dropdown");style_list(profiles);enabled(profiles,editable);
  }

  auto notice=!fresh_?std::string("Printer status unavailable."):!source_editor_valid()?filament_identity_reason(snapshot_,source_editor_.value("head","")):load_position_ready()?source_notice_:snapshot_.value("filament_position",Json::object()).value("reason","Printer position is unavailable.");
  if(fresh_&&!snapshot_.value("capabilities",Json::object()).value("save_identity",false))
   notice=waiting_for_editor?"Reading filament settings...":"Filament settings cannot be saved on this printer.";
  // Fields are disabled while a save is unconfirmed or openACE's editor
  // values are missing: say so rather than leave taps doing nothing.
  if(notice.empty()&&identity_busy_)notice="Saving filament settings...";
  if(notice.empty()&&waiting_for_editor)notice="Reading filament settings...";
  if(fresh_&&source_editor_valid()&&load_position_ready()){
   const auto temperature=load_temperature_notice();
   if(!temperature.empty()){if(!notice.empty())notice+="\n";notice+=temperature;}
  }
  if(preload_.on)notice=preload_.notice+(notice.empty()?"":"\n"+notice);
  const auto declared=declared_hint(snapshot_);
  if(!declared.empty())notice=declared+(notice.empty()?"":"\n"+notice);
  if(!loading_&&draft_identity()!=source_editor_.value("identity",Json::object())){
   if(!notice.empty())notice+="\n";
   notice+="Back discards unsaved changes.";
  }
  const bool temperature_editor=mode_of(snapshot_).openace();
  if(temperature_editor){
   label(pane_,"Load temp",12,224+appearance_offset+dy,136,28);
   const auto identity=draft_identity();
   const double temperature=identity.value("nozzle_temp",double(filament_default_temperature(identity.value("material",""))));
   const auto caption=temperature>0?std::to_string(int(temperature))+(identity.contains("nozzle_temp")?" C":" C (default)"):"Set temperature";
   button(pane_,"source-temperature",caption,156,212+appearance_offset+dy,width-168,46,editable&&bool(filament_temperature_input));
  }
  const int notice_y=(profile_options_.empty()&&!temperature_editor?220+appearance_offset:264+appearance_offset)+dy;
  // As tall as its text: the pane's content height then counts every line,
  // so scrolling to the bottom shows the whole notice below a long form.
  KeyedControls::text_label(tree_,pane_,"source-notice",notice,12,notice_y,width-24,lv_font_montserrat_14);
  if(preload_.on){preload_actions(width);return;}
  header_action("source-back","BACK",width-232,112,true);
  header_action("source-save",loading_?"NEXT":"SAVE",width-112,100,identity_ready());
 }
// Preload page header, left to right: RELEASE, PREVIOUS, NEXT (LOAD on the
// last page and on a failed head's page). 128 x 48 targets; PREVIOUS keeps
// its slot on the first page; one head has RELEASE and LOAD only.
inline void StockAceFilaments::preload_actions(int width){
  const int w=128,gap=8,h=KeyedControls::preload_header_height;int x=width-12-w;
  if(preload_.load())header_action("preload-load","LOAD",x,w,preload_ready(true),h);
  else header_action("preload-next","NEXT",x,w,preload_ready(false),h);
  x-=w+gap;
  if(!preload_.single){
   if(!preload_.first)header_action("preload-previous","PREVIOUS",x,w,!identity_busy_,h);
   x-=w+gap;
  }
  // Filament that reached the nozzle is not released (Klipper refuses it).
  header_action("preload-release",preload_.releasing?"RELEASING":"RELEASE",x,w,!preload_.releasing&&!preload_.fed&&!identity_busy_,h);
 }
inline bool StockAceFilaments::adopted_unit_available()const{
  const auto&op=adoption_.operation();
  if(!fresh_||!op.is_object()||op.value("state","")!="complete"||
     snapshot_.value("owner","")!=op.value("owner","")||snapshot_.value("session","")!=op.value("session",""))return false;
  const auto id=adoption_.candidate().value("logical_name","");if(id.empty())return false;
  unsigned count=0;for(const auto&unit:snapshot_.value("units",Json::array()))if(unit.value("id","")==id)++count;
  return count==1;
 }
inline std::vector<std::string> StockAceFilaments::adoption_heads()const{
  const auto heads=snapshot_.value("openace_editor",Json::object()).value("heads",Json::object());
  std::vector<std::string> ids;
  for(const auto*id:{"h0","h1","h2","h3"})if(heads.contains(id))ids.emplace_back(id);
  return ids;
 }
inline void StockAceFilaments::unit_name_button(const std::string&id,const std::string&name,int width,bool ready){
  auto*control=button(pane_,id,name,12,0,width-264,46,ready);
  auto*caption=fn<void*(*)(void*,int)>(lv_obj_get_child)(control,0);
  fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(caption,reinterpret_cast<void*>(MyriadPro_Bold_20),0);
  fn<void(*)(void*,int)>(lv_label_set_long_mode)(caption,1);
 }
inline void StockAceFilaments::render_adoption(int width){
  const auto&candidate=adoption_.candidate();const auto&op=adoption_.operation();
  if(adoption_.atomic()){
   const bool ready=adoption_.can_confirm(snapshot_);
   const auto name=adoption_.settings().value("name","");
   const auto title=candidate.value("name","ACE unit");
   unit_name_button("adopt-name",name.empty()?title:title+" - "+name,width,ready);
   header_rule(width,50);
   const auto heads=adoption_heads();
   const auto&slots=adoption_.settings().at("slots");
   auto*bulk=KeyedControls::head_dropdown(tree_,pane_,"adopt-all-slots",12,60,260,false);
   std::string bulk_options="All slots to one head";
   for(const auto&head:heads)bulk_options+="\n"+head_label(head);
   dropdown(bulk,bulk_options,0);
   bind(bulk,"adopt-all-slots");enabled(bulk,ready&&!heads.empty());
   button(pane_,"adopt-distribute","Auto-distribute",280,60,200,38,ready&&heads.size()>=slots.size());
   std::string options;
   for(const auto&head:heads)options+=head_label(head)+"\n";
   options+="Unassigned";
   const int slot_width=(width-40)/int(slots.size());
   for(unsigned index=0;index<slots.size();++index){
    const auto slot=std::to_string(index);
    const int x=12+int(index)*(slot_width+4);
    const auto letter=candidate.value("unit_letter","");
    label(pane_,letter.empty()?ace_slot_title(Json::object(),int(index)):letter+std::to_string(index+1),x,109,slot_width,24);
    auto*choice=KeyedControls::head_dropdown(tree_,pane_,"adopt-slot:"+slot,x,134,slot_width,!slots[index].at("head").is_null());
    const auto head=slots[index].value("head",Json());
    const auto assigned=head.is_string()?head.get<std::string>():"";
    const auto it=std::find(heads.begin(),heads.end(),assigned);
    dropdown(choice,options,unsigned(it-heads.begin()));
    bind(choice,"adopt-slot:"+slot);enabled(choice,ready);
   }
   if(!ready){
    const auto why=op.is_object()?op.value("message",""):adoption_.unavailable(snapshot_);
    auto*reason=label(pane_,why,12,190,width-24,55);
    if(why==AceAdoption::identifying_text())lv::colour(reason,lv::theme::muted);
   }
   // The ACE's firmware identity, shortened: tells two new ACEs apart.
   auto uid=candidate.value("uid","");
   if(uid.compare(0,4,"uid:")==0)uid.erase(0,4);
   if(!uid.empty())lv::colour(label(pane_,"ID "+(uid.size()>8?uid.substr(0,8)+"\xe2\x80\xa6":uid),12,250,width-24,24),lv::theme::muted);
   header_action("adopt-cancel",op.is_object()?"BACK":"CANCEL",width-248,112,true);
   header_action("adopt-confirm","ADOPT",width-128,116,ready&&bool(adopt_configured));
   return;
  }
  header_title("Adopt "+candidate.value("name","new ACE unit")+"?",12,8,width-260);
  label(pane_,candidate.value("device_label","Device identity unavailable"),12,60,width-24,52);
  label(pane_,op.is_null()?(adoption_.can_confirm(snapshot_)?"Register this unit, then review its slot assignments.":adoption_.unavailable(snapshot_)):op.value("message","Waiting for unit status."),12,120,width-24,52);
  const int active=op.is_null()?-1:op.value("state","")=="complete"?1:0;
  for(int i=0;i<2;++i){
   auto*p=label(pane_,i==0?"1. Register and verify ACE unit":"2. Review slot assignments",12,180+i*30,width-24,28);
   lv::colour(p,stage_color(i,active));
  }
  header_action("adopt-cancel",op.is_null()?"CANCEL":"BACK",width-248,112,true);
  if(op.is_object()&&op.value("state","")=="complete")
   header_action("adopt-review","SLOTS",width-128,116,adopted_unit_available());
  else header_action("adopt-confirm","ADOPT",width-128,116,adoption_.can_confirm(snapshot_));
 }
inline void StockAceFilaments::render_unit(int width,const std::string&notice){
  mapping_review_=Json();
  const auto unit=unit_preview_.draft();const bool valid_draft=unit_preview_.valid(snapshot_);
  const bool assignments_unchanged=unit_preview_.assignments()==unit_preview_.unit().value("assignments",Json::object());
  const bool name_unchanged=unit.value("name","")==unit_preview_.unit().value("name","");
  const bool edit_routes=valid_draft&&name_unchanged;
  unit_name_button("unit-name",ace_unit_title(unit,ace_unit_name(snapshot_.value("units",Json::array()),unit.value("id",""))),width,
   valid_draft&&assignments_unchanged&&snapshot_.value("capabilities",Json::object()).value("save_unit",false));
  header_rule(width,50);
  if(quick_assign_){
   label(pane_,valid_draft?"Assign all four slots to one head":unit_preview_.invalid_reason(snapshot_),12,60,width-24,28);
   int x=12;for(const auto&h:snapshot_.value("heads",Json::array())){
    const auto id=h.value("id","");button(pane_,"all-head:"+id,h.value("name",id),x,88,120,42,valid_draft);x+=128;
   }
   header_action("slot-cancel","CANCEL",width-120,108,true);return;
  }
  const int bottom=std::max(190,fn<int(*)(void*)>(lv_obj_get_height)(pane_)-44);
  if(snapshot_.value("capabilities",Json::object()).value("remove_unit",false)){
  auto*remove=button(pane_,"unit-remove","Remove",width-132,bottom,120,38,valid_draft&&AceUnitPreview::idle(snapshot_));
  fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(remove,0xffa52b2bU,0);
  fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(remove,255,0);
  }
  if(!unit_preview_.slot().empty()){
   auto slot_name=unit_preview_.slot();
   for(const auto&source:snapshot_.value("sources",Json::array()))if(source.value("id","")==slot_name){
    slot_name=source.value("name",slot_name);break;
   }
   label(pane_,"Assign "+slot_name+" to:",12,108,width-24,28);
   int x=12;for(const auto&h:snapshot_.value("heads",Json::array())){
    const auto id=h.value("id","");button(pane_,"assign:"+id,h.value("name",id),x,144,120,38,valid_draft);x+=128;
   }
   button(pane_,"assign:","Unassigned",12,190,160,38,valid_draft);
   button(pane_,"slot-cancel","Cancel",180,190,140,38);
  }else{
   button(pane_,"all-to","All slots to one head",12,60,260,38,edit_routes);
   button(pane_,"distribute","Auto-distribute",280,60,200,38,edit_routes);
   const int sw=(width-40)/4;
   for(int index=0;index<4;++index){Json source;
    for(const auto&s:snapshot_.value("sources",Json::array()))if(s.value("unit","")==unit.value("id","")&&ace_source(s)&&s.value("slot",-1)==index){source=s;break;}
    if(source.is_null())continue;
    const auto id=source.value("id","");auto assigned=unit_preview_.assignments().value(id,"");
    label(pane_,ace_slot_title(source,index),12+index*(sw+4),106,sw,24);
    const bool changed=assigned!=unit_preview_.unit().at("assignments").value(id,"");
    auto*choice=KeyedControls::head_dropdown(tree_,pane_,"slot:"+id,12+index*(sw+4),134,sw,changed);
    const unsigned selected=assigned.size()==2&&assigned[0]=='h'&&assigned[1]>='0'&&assigned[1]<='3'?unsigned(assigned[1]-'0'):4;
    dropdown(choice,"Head 1\nHead 2\nHead 3\nHead 4\nUnassigned",selected);
    // Opening the list never commits an assignment, including Unassigned.
    bind(choice,"slot-dropdown:"+id);enabled(choice,edit_routes);
   }
  }
  header_action("unit-back","CANCEL",width-240,112,true);
  auto feedback=notice;
  const bool mapping_available=snapshot_.value("capabilities",Json::object()).value("save_assignments",false);
  if(unit_save_pending_)feedback=notice;
  else if(!valid_draft&&feedback.empty())feedback=unit_preview_.invalid_reason(snapshot_);
  else if(!assignments_unchanged&&mapping_available){
   try{
    mapping_review_=unit_tool_map_review(snapshot_,unit);
   }catch(const std::runtime_error&error){feedback=error.what();}
   catch(const std::exception&){feedback="Review current slot assignments before saving.";}
  }else if(!assignments_unchanged&&feedback.empty())feedback="Slot assignment saving is unavailable.";
  // openACE's live words for this unit: no recorded identity, or its error.
  for(const auto&row:snapshot_.value("units",Json::array())){
   if(!feedback.empty()||row.value("id","")!=unit.value("id",""))continue;
   if(row.value("unidentified",false))feedback=unidentified_line(row,unit.value("id",""));
   else if(row.value("error",Json()).is_string())feedback=row.at("error").get<std::string>();
  }
  if(!feedback.empty())label(pane_,feedback,12,184,width-156,44);
  if(!unit_save_pending_&&unit_preview_.can_refresh(snapshot_))
   header_action("unit-refresh","REFRESH",width-120,108,AceUnitPreview::idle(snapshot_));
  else header_action("unit-save","SAVE",width-120,108,!unit_save_pending_&&fresh_&&valid_draft&&AceUnitPreview::idle(snapshot_)&&((assignments_unchanged&&snapshot_.value("capabilities",Json::object()).value("save_unit",false))||(!assignments_unchanged&&mapping_review_.is_object())));
 }
}}
