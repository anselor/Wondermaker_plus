// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "wmp_openace_labels.hpp"
#include "ui/filament_tile.hpp"
#include "ui/control_set.hpp"
#include "ui/temp_field.hpp"
#include "ui/head_tabs.hpp"
#include "ui/jog_pad.hpp"
#include "stock_api.hpp"
#include "../model.hpp"
namespace wmp_ui { namespace native {
// Missing Toolhead controls live directly inside the stock content object.
// The stock page/card objects, navigation and refresh lifecycle remain owners.
class StockToolheadView {
public:
 std::function<void(const std::string&)> action;
 std::function<void(unsigned)> select_head;
 // A plain refusal for the hint line ("Edit A1 on the Filament tab.").
 std::function<void(const std::string&)> refused;
 StockToolheadView(){controls_.pressed=[this](const std::string&id){pressed(id);};}
 StockToolheadView(const StockToolheadView&)=delete;
 StockToolheadView&operator=(const StockToolheadView&)=delete;
 bool edit_allowed()const{return edit_allowed_;}
 void head_count(unsigned count){head_count_=count;}
 void mount(void*content){if(controls_.content()!=content){tile_tree_.clear();tile_=nullptr;}controls_.mount(content);}
 // Layout of the Filament content (670 x 340): tile column, Retract/Extrude.
 static constexpr int tile_y=86,tile_w=180,tile_h=128,feed_w=138,feed_h=92;
 static std::string mounting_for(const Json&data,unsigned head){
  if(!data.value("fresh",false))return "Attachment unknown";
  unsigned count=0;std::string mounting;
  for(const auto&h:data.value("heads",Json::array()))if(h.value("id","")=="h"+std::to_string(head)){mounting=h.value("mounting","");++count;}
  if(count!=1)return "Attachment unknown";
  for(const auto*state:{"Mounted","Not mounted","No head mounted"})if(mounting==state)return mounting;
  return "Attachment unknown";
 }
 static bool ace_managed(const Json&data,const std::string&head){
  for(const auto&s:data.value("sources",Json::array()))if(s.value("head","")==head&&ace_source(s))return true;
  return false;
 }
 static Json identity_for(const Json&data,unsigned head){
  const auto id="h"+std::to_string(head);
  for(const auto&h:data.value("heads",Json::array()))if(h.value("id","")==id){
   const auto loaded=h.value("loaded",Json::object());
   if(loaded.value("state","")=="loaded")return loaded.value("identity",Json::object());

  }
  return Json::object();
 }
 void update(const Json&data,unsigned head,int step,int /*target*/,int width,int /*height*/){
  if(!controls_.content())return;
  HeadTabs::build(controls_,head_count_,head,width,[&data](unsigned i){return mounting_for(data,i)=="Mounted";});
  // Columns: filament tile and its buttons (12..192), step/temperature/
  // nozzle (208..), Retract/Extrude (feed_w wide at the right).
  const int right=width-12-feed_w;
  const int middle=right-8-208;
  const bool filament_held=filament_service_blocked(data);
  JogPad::step_row(controls_,step,208,tile_y,middle,filament_held,filament_service_summary(data));
  Json selected;
  for(const auto&h:data.value("heads",Json::array()))if(h.value("id","")=="h"+std::to_string(head))selected=h;
  auto loaded=selected.is_object()?selected.value("loaded",Json::object()):Json::object();
  const bool is_loaded=loaded.value("state","")=="loaded";
  bool ace_managed=false;
  for(const auto&source:data.value("sources",Json::array()))
   if(source.value("head","")=="h"+std::to_string(head)&&ace_source(source))ace_managed=true;
  filament_tile(data,head,loaded);
  // An ACE-fed head's filament is edited on the Filament tab: a tap on its
  // tile says so. The slot is the one loaded in the head (openACE's
  // source_label first), else the head's assigned slot.
  ace_refusal_.clear();
  if(ace_managed){
   auto slot=identity_display_text(loaded,"source_label","");
   for(const auto&source:data.value("sources",Json::array()))
    if(slot.empty()&&ace_source(source)&&source.value("id","")==loaded.value("source",""))slot=slot_name(data,source,false);
   for(const auto&source:data.value("sources",Json::array()))
    if(slot.empty()&&source.value("head","")=="h"+std::to_string(head)&&ace_source(source))slot=slot_name(data,source,false);
   ace_refusal_="Edit "+(slot.empty()?std::string("this slot"):slot)+" on the Filament tab.";
  }
  const int below=tile_y+tile_h+8;
  button("load","Load",12,below,tile_w,48);button("unload","Unload",12,below,tile_w,48);
  // One of Load or Unload: Unload when filament is loaded or stuck in the
  // feed path, otherwise Load (a hand-inserted strand is loaded with Load).
  const bool corrective=loaded.value("state","")=="in_transit"&&!loaded.value("unload_review_source","").empty();
  const bool has_filament=is_loaded||corrective;
  visible("load",!has_filament&&!ace_managed);
  visible("unload",has_filament);
  TempField::control(controls_,selected,208,tile_y+80,middle,48,48);
  const auto busy=data.value("tool_ui_busy",Json::object());
  const auto operation=data.value("filament_operation",Json::object()).value("state","");
  const auto tool_operation=data.value("toolhead_operation",Json::object()).value("state","");
  const bool pending=busy.value("pending",false)||filament_held||operation=="running"||operation=="pending"||tool_operation=="running"||tool_operation=="pending";
  enabled("load",!pending&&data.value("fresh",false));enabled("unload",!pending&&data.value("fresh",false));
  const bool this_head=busy.value("head","")=="h"+std::to_string(head);
  const auto busy_action=busy.value("action","");
  // Edit pencil, 48 x 48, in the tile's lower right corner. Stock Montserrat edit symbol.
  button("edit-filament","\xef\x8c\x84",12+tile_w-52,tile_y+tile_h-52,48,48);
  auto edit=controls_.widgets("edit-filament");
  stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(edit.second,reinterpret_cast<void*>(lv_font_montserrat_14),0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_text_align)(edit.second,2,0);
  for(auto property:{lv_obj_set_style_bg_opa,lv_obj_set_style_border_width,lv_obj_set_style_outline_width})
   stock_function<void(*)(void*,int,unsigned)>(property)(edit.first,0,0);
  edit_allowed_=data.value("fresh",false)&&!ace_managed&&selected.is_object()&&(mode_of(data).standalone()||(!pending&&mode_of(data).filament_edit("h"+std::to_string(head)).allowed));
  visible("edit-filament",edit_allowed_);enabled("edit-filament",edit_allowed_);
  const bool queue_jog=this_head&&busy.value("queue_jog",false)&&!filament_held;
  const bool stoppable=!queue_jog&&this_head&&pending&&busy.value("can_stop_step",false);
  JogPad::feed(controls_,"retract",pending&&!queue_jog&&this_head&&busy_action=="retract"?(stoppable?"Stop retracting":"Retracting..."):JogPad::feed_caption("Retract",step),right,tile_y,true,feed_w,feed_h);
  JogPad::feed(controls_,"extrude",pending&&!queue_jog&&this_head&&busy_action=="extrude"?(stoppable?"Stop extruding":"Extruding..."):JogPad::feed_caption("Extrude",step),right,tile_y+2*feed_h+56-feed_h,false,feed_w,feed_h);
  const bool ready=!pending&&data.value("fresh",false);
  const bool can_jog=(ready||(queue_jog&&data.value("fresh",false)))&&selected.is_object()&&selected.value("can_extrude",false)&&
   data.value("capabilities",Json::object()).value("step",false);
  enabled("extrude",can_jog);
  enabled("retract",can_jog&&step_reverse_available(data,"h"+std::to_string(head)));
  if(stoppable&&(busy_action=="extrude"||busy_action=="retract"))enabled(busy_action,true);
  // While filament moves on this head, Stop takes the Load/Unload place.
  // It follows the live movement only and is always pressable.
  const auto movement=data.find("extruder_service");
  const bool live_jog=movement!=data.end()&&movement->is_object()&&movement->value("head","")=="h"+std::to_string(head)&&
   (movement->value("state","")=="running"||movement->value("state","")=="pending");
  const bool jogging=live_jog||(this_head&&pending&&(busy_action=="extrude"||busy_action=="retract"));
  button("stop-jog","Stop",12,below,tile_w,48);
  visible("stop-jog",jogging);enabled("stop-jog",true);
  if(jogging){visible("load",false);visible("unload",false);}
  const bool in_progress=pending&&this_head&&(busy_action=="load"||busy_action=="unload"||busy_action=="take"||busy_action=="dock");
  // Progress sits between Retract and Extrude.
  button("view-operation","Progress",right,tile_y+feed_h+4,feed_w,48);visible("view-operation",in_progress||busy.value("reviewable",false));
  const auto mounting=mounting_for(data,head);
  button("take-dock",mounting=="Mounted"?"Dock":mounting=="Not mounted"||mounting=="No head mounted"?"Mount":"Mount state unknown",12,below+56,tile_w,48);
  const auto tool_state=data.value("toolhead_operation",Json::object()).value("state","");
  enabled("take-dock",take_allowed_=mode_of(data).toolhead_action(pending)&&mounting!="Attachment unknown"&&tool_state!="running"&&(data.value("job",Json::object()).value("state","")=="idle"||data.value("job",Json::object()).value("state","")=="complete"||(mode_of(data).openace()&&data.value("job",Json::object()).value("state","")=="paused"&&data.value("toolhead_paused_available",false))||paused_toolhead_action_available(data,"h"+std::to_string(head),mounting=="Mounted"?"dock":"take")));
  const auto nozzle=selected.is_object()?selected.value("nozzle",Json::object()):Json::object();
  button("nozzle",nozzle.value("diameter","Unknown")+" / "+nozzle.value("material","Unknown")+(nozzle.value("apply_pending",false)?"\nApplies when idle":nozzle.value("restart_required",false)?"\nRestart required":""),208,tile_y+160,middle,48);
  enabled("nozzle",nozzle_allowed_=mode_of(data).nozzle_edit(pending));
 }
private:
 ControlSet controls_;KeyedTree tile_tree_;void*tile_=nullptr;unsigned head_count_=4;std::string ace_refusal_;
 bool edit_allowed_=false,take_allowed_=false,nozzle_allowed_=false;
 // The selected head's filament as a Filament-tab tile: an ACE-fed head
 // shows its slot ("A1") left and the circled head number right; a hand-fed
 // head shows the circled number as its title. Brand and material below,
 // then the state when the fill does not say it ("Empty", "Inserted",
 // "State unknown", "In the tube"). A tap on the tile edits the
 // filament, as the pencil does.
 void filament_tile(const Json&data,unsigned head,const Json&loaded){
  const auto state=loaded.value("state","");
  const bool is_loaded=state=="loaded",is_empty=state=="empty",in_transit=state=="in_transit";
  const auto identity=is_loaded?identity_for(data,head):in_transit?loaded.value("transit_identity",Json::object()):Json::object();
  const bool known=TileArt::known_colour(identity);
  std::string slot;
  for(const auto&source:data.value("sources",Json::array())){
   if(!ace_source(source))continue;
   if((is_loaded||in_transit)&&source.value("id","")==loaded.value("source",""))slot=slot_name(data,source,true);
  }
  slot=identity_display_text(loaded,"source_label",slot);
  std::string status=is_empty?(loaded.value("sensor_present",false)?"Inserted":"Empty"):is_loaded?"":in_transit?"In the tube":"State unknown";
  if(is_loaded&&identity.empty())status="";
  const std::uint32_t fill=is_empty||(!is_loaded&&!in_transit)?TileArt::empty_fill:known?TileArt::identity_rgb(identity):TileArt::unknown_fill;
  tile_tree_.begin_frame();
  auto*t=TileArt::box(tile_tree_,controls_.content(),"tile",12,tile_y,tile_w,tile_h,fill,6,true);clip_appearance(t,6);
  if(t!=tile_){tile_=t;lv::on_event<StockToolheadView,&StockToolheadView::tile_clicked>(t,lv::event_clicked,this);}
  const auto ink=TileArt::ink_on(TileArt::mean_rgb(TileArt::tiles(tile_tree_,t,"tiles",known?identity:Json::object(),0,0,tile_w,tile_h,0),fill));
  const int icon=TileArt::head_icon_size;
  if(slot.empty())TileArt::head_icon(tile_tree_,t,"title",int(head),8,2,TileArt::light(ink));
  else{
   const bool short_id=slot.size()<=3;
   TileArt::label(tile_tree_,t,"slot",slot,8,short_id?7:10,tile_w-16-icon-4,short_id?25:20,short_id?MyriadPro_Bold_20:MyriadPro_Regular_16,ink);
   TileArt::head_icon(tile_tree_,t,"head",int(head),tile_w-8-icon,2,TileArt::light(ink));
  }
  const auto brand=identity_display_text(identity,"brand","");
  const auto material=identity_display_text(identity,"material","");
  const auto detail=is_loaded&&brand.empty()&&material.empty()?std::string("Unknown filament"):brand.empty()?material:material.empty()?brand:brand+" "+material;
  TileArt::label(tile_tree_,t,"detail",detail,8,42,tile_w-16,20,MyriadPro_Regular_16,ink);
  TileArt::label(tile_tree_,t,"state",status,8,64,tile_w-16-52,20,MyriadPro_Regular_16,ink);
  tile_tree_.retire([this](void*o){if(o==tile_)tile_=nullptr;});
 }
 // openACE's label ("A1"), else the unit's display name and slot as the
 // Filament tray names it ("ACE A / Slot 3", "ACE 1 / Slot 3"); never the
 // unit id. Unit not listed: the slot alone on the tile ("Slot 3"), nothing
 // for the hint (which then says "this slot").
 static std::string slot_name(const Json&data,const Json&source,bool tile){
  const auto label=identity_display_text(source,"label","");
  if(!label.empty())return label;
  const auto unit=ace_unit_name(data.value("units",Json::array()),source.value("unit",""));
  const auto slot=ace_slot_title(source,source.value("slot",-1));
  return !unit.empty()?unit+" / "+slot:tile?slot:"";
 }
 void tile_clicked(void*e){
  if(lv::event_target(e)!=tile_||lv::has_hidden_flag(tile_))return;
  if(!edit_allowed_&&!ace_refusal_.empty()){if(refused&&lv::on_active_screen(controls_.content()))refused(ace_refusal_);return;}
  pressed("edit-filament");
 }
 void visible(const std::string&id,bool show){controls_.visible(id,show);}
 void enabled(const std::string&id,bool enable){controls_.enabled(id,enable);}
 void button(const std::string&id,const std::string&t,int x,int y,int w,int h){controls_.button(id,t,x,y,w,h);}
 void label(const std::string&id,const std::string&t,int x,int y,int w,int h){controls_.label(id,t,x,y,w,h);}
 // Clicks on enabled, shown controls of the mounted content.
 void pressed(const std::string&id){
  if(id=="take-dock"&&!take_allowed_)return;
  if(id=="nozzle"&&!nozzle_allowed_)return;
  if(id=="edit-filament"){
   if(!edit_allowed_)return;
   if(!lv::on_active_screen(controls_.content()))return;
  }
  if(id.compare(0,5,"head:")==0){if(select_head)select_head(unsigned(std::stoul(id.substr(5))));}
  else if(action)action(id);
 }
};
}}
