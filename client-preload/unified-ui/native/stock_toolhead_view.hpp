// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "wmp_openace_labels.hpp"
#include "button_caption.hpp"
#include "ui/temp_field.hpp"
#include "ui/head_tabs.hpp"
#include "ui/jog_pad.hpp"
#include "stock_api.hpp"
#include "filament_appearance.hpp"
#include "stock_dialog_backdrop.hpp"
#include "../model.hpp"
#include <list>
#include <map>
namespace wmp_ui { namespace native {
// Missing Toolhead controls live directly inside the stock content object.
// The stock page/card objects, navigation and refresh lifecycle remain owners.
class StockToolheadView {
public:
 std::function<void(const std::string&)> action;
 std::function<void(unsigned)> select_head;
 bool edit_allowed()const{return edit_allowed_;}
 void head_count(unsigned count){head_count_=count;}
 void mount(void*content){if(content_!=content){content_=content;objects_.clear();}}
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
 void update(const Json&data,unsigned head,int step,int /*target*/,int width,int height){
  if(!content_)return;
  HeadTabs::build(*this,head_count_,head,width,[&data](unsigned i){return mounting_for(data,i)=="Mounted";});
  const int right=width-146;
  const int middle=right-220;
  const bool filament_held=filament_service_blocked(data);
  JogPad::step_row(*this,step,208,80,middle,filament_held,filament_service_summary(data));
  Json selected;
  for(const auto&h:data.value("heads",Json::array()))if(h.value("id","")=="h"+std::to_string(head))selected=h;
  auto loaded=selected.is_object()?selected.value("loaded",Json::object()):Json::object();
  auto identity=identity_for(data,head);
  bool is_loaded=loaded.value("state","")=="loaded";
  const bool is_empty=loaded.value("state","")=="empty";
  const auto colour=identity_display_text(identity,"color","");
  const bool colour_known=colour.size()==7&&colour[0]=='#'&&colour.substr(1).find_first_not_of("0123456789abcdefABCDEF")==std::string::npos;
  label("empty-colour","",36,94,64,64);
  auto*circle=objects_.at("empty-colour").first;
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_radius)(circle,32,0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_border_width)(circle,2,0);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_border_color)(circle,0xff999999U,0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(circle,0,0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_text_align)(circle,1,0);
  // Filament part-way in the tube shows its slot's colour in the swatch.
  const bool in_transit=loaded.value("state","")=="in_transit";
  const auto transit_colour=identity_display_text(loaded.value("transit_identity",Json::object()),"color","");
  std::uint32_t transit_rgb=0;
  const bool transit_known=in_transit&&transit_colour.size()==7&&transit_colour[0]=='#'&&
   transit_colour.substr(1).find_first_not_of("0123456789abcdefABCDEF")==std::string::npos;
  if(transit_known)transit_rgb=0xff000000U|std::uint32_t(std::stoul(transit_colour.substr(1),nullptr,16));
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(circle,transit_rgb,0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(circle,transit_known?255:0,0);
  visible("empty-colour",is_empty||(is_loaded&&!colour_known)||in_transit);
  appearance_swatch(is_loaded&&colour_known?identity:Json::object());
  label("unknown-colour","?",62,115,16,24);
  visible("unknown-colour",is_loaded&&!colour_known);
  // The original stock colour/material widgets display identity. Add only
  // the missing brand and observed loaded state, without a covering button.
  const auto brand=identity_display_text(identity,"brand","");
  label("brand",is_loaded&&brand.empty()?"Unknown brand":brand,20,height-174,164,22);
  std::string provenance=is_loaded?"Loaded":is_empty?(loaded.value("sensor_present",false)?"Inserted":"Empty"):"Filament unknown";
  bool ace_managed=false;
  for(const auto&source:data.value("sources",Json::array())){
   if(source.value("head","")=="h"+std::to_string(head)&&ace_source(source))ace_managed=true;
   if(is_loaded&&source.value("id","")==loaded.value("source","")&&ace_source(source)){
    std::string unit=source.value("unit","");
    for(const auto&u:data.value("units",Json::array()))if(u.value("id","")==unit)unit=u.value("name",unit);
    provenance=identity_display_text(source,"label",unit+" / "+ace_slot_title(source,source.value("slot",-1)));
   }
  }
  if(is_loaded)provenance=identity_display_text(loaded,"source_label",provenance);
  const auto transit_slot=identity_display_text(loaded,"source_label","");
  if(in_transit)provenance=transit_slot.empty()?"Filament part-way in the tube":transit_slot+" - part-way in the tube";
  // Two lines fit between the brand line and Load/Unload.
  if(in_transit)label("loaded-state",provenance,20,height-144,164,44);
  else label("loaded-state",provenance,20,height-128,164,22);
  button("load","Load",12,height-94,180,38);button("unload","Unload",12,height-94,180,38);
  // One of Load or Unload: Unload when filament is loaded or stuck in the
  // feed path, otherwise Load (a hand-inserted strand is loaded with Load).
  const bool corrective=loaded.value("state","")=="in_transit"&&!loaded.value("unload_review_source","").empty();
  const bool has_filament=is_loaded||corrective;
  visible("load",!has_filament&&!ace_managed);
  visible("unload",has_filament);
  TempField::control(*this,selected,208,height-178,middle);
  const auto busy=data.value("tool_ui_busy",Json::object());
  const auto operation=data.value("filament_operation",Json::object()).value("state","");
  const auto tool_operation=data.value("toolhead_operation",Json::object()).value("state","");
  const bool pending=busy.value("pending",false)||filament_held||operation=="running"||operation=="pending"||tool_operation=="running"||tool_operation=="pending";
  enabled("load",!pending&&data.value("fresh",false));enabled("unload",!pending&&data.value("fresh",false));
  const bool this_head=busy.value("head","")=="h"+std::to_string(head);
  const auto busy_action=busy.value("action","");
  button("edit-filament","\xef\x8c\x84",152,80,40,32); // Stock Montserrat edit symbol.
  auto edit=objects_.at("edit-filament");
  stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(edit.second,reinterpret_cast<void*>(lv_font_montserrat_14),0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_text_align)(edit.second,2,0);
  for(auto property:{lv_obj_set_style_bg_opa,lv_obj_set_style_border_width,lv_obj_set_style_outline_width})
   stock_function<void(*)(void*,int,unsigned)>(property)(edit.first,0,0);
  edit_allowed_=data.value("fresh",false)&&!ace_managed&&selected.is_object()&&(mode_of(data).standalone()||(!pending&&mode_of(data).filament_edit("h"+std::to_string(head)).allowed));
  visible("edit-filament",edit_allowed_);enabled("edit-filament",edit_allowed_);
  const bool queue_jog=this_head&&busy.value("queue_jog",false)&&!filament_held;
  const bool stoppable=!queue_jog&&this_head&&pending&&busy.value("can_stop_step",false);
  JogPad::feed(*this,"retract",pending&&!queue_jog&&this_head&&busy_action=="retract"?(stoppable?"Stop retracting":"Retracting..."):JogPad::feed_caption("Retract",step),right,80,true);
  JogPad::feed(*this,"extrude",pending&&!queue_jog&&this_head&&busy_action=="extrude"?(stoppable?"Stop extruding":"Extruding..."):JogPad::feed_caption("Extrude",step),right,height-130,false);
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
  button("stop-jog","Stop",12,height-94,180,44);
  visible("stop-jog",jogging);enabled("stop-jog",true);
  if(jogging){visible("load",false);visible("unload",false);}
  const bool in_progress=pending&&this_head&&(busy_action=="load"||busy_action=="unload"||busy_action=="take"||busy_action=="dock");
  button("view-operation","Progress",336,height-44,108,38);visible("view-operation",in_progress||busy.value("reviewable",false));
  const auto mounting=mounting_for(data,head);
  button("take-dock",mounting=="Mounted"?"Dock":mounting=="Not mounted"||mounting=="No head mounted"?"Mount":"Mount state unknown",12,height-44,180,38);
  const auto tool_state=data.value("toolhead_operation",Json::object()).value("state","");
  enabled("take-dock",take_allowed_=mode_of(data).toolhead_action(pending)&&mounting!="Attachment unknown"&&tool_state!="running"&&(data.value("job",Json::object()).value("state","")=="idle"||data.value("job",Json::object()).value("state","")=="complete"||(mode_of(data).openace()&&data.value("job",Json::object()).value("state","")=="paused"&&data.value("toolhead_paused_available",false))||paused_toolhead_action_available(data,"h"+std::to_string(head),mounting=="Mounted"?"dock":"take")));
  const auto nozzle=selected.is_object()?selected.value("nozzle",Json::object()):Json::object();
  button("nozzle",nozzle.value("diameter","Unknown")+" / "+nozzle.value("material","Unknown")+(nozzle.value("apply_pending",false)?"\nApplies when idle":nozzle.value("restart_required",false)?"\nRestart required":""),208,height-104,middle,48);
  for(auto property:{lv_obj_set_style_bg_opa,lv_obj_set_style_border_width,lv_obj_set_style_outline_width})stock_function<void(*)(void*,int,unsigned)>(property)(objects_.at("nozzle").first,0,0);
  enabled("nozzle",nozzle_allowed_=mode_of(data).nozzle_edit(pending));
 }
private:
 friend struct TempField;friend struct HeadTabs;friend struct JogPad;
 struct Binding{StockToolheadView*owner;void*object;void*content;std::string id;};
 std::list<Binding>bindings_;std::map<std::string,std::pair<void*,void*>>objects_;void*content_=nullptr;unsigned head_count_=4;
 bool edit_allowed_=false,take_allowed_=false,nozzle_allowed_=false;
 std::map<std::string,bool> enabled_;
 // Use the vendor's selected/unselected styles, including its colour and
 // border treatment, rather than decorating selection with mock-only text.
 void selection(const std::string&id,bool selected){
  auto*object=objects_.at(id).first;
  for(auto style:{std::uintptr_t(0x463c908),std::uintptr_t(0x463c918)})
   stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_remove_style)(object,reinterpret_cast<void*>(style),0);
  stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_add_style)(object,reinterpret_cast<void*>(selected?0x463c918:0x463c908),0);
 }
 std::pair<void*,void*> widgets(const std::string&id)const{return objects_.at(id);}
 void text_colour(const std::string&id,std::uint32_t rgb){lv::colour(objects_.at(id).second,rgb);}
 // Gradient, co-extrusion and translucent filament: the same appearance
 // tiles as the Home and Filament cards, in a round mask over the stock
 // colour circle (64 x 64 at 36,94). Hidden for plain colours.
 void*swatch_=nullptr;std::string swatch_key_;
 void appearance_swatch(const Json&identity){
  const auto tiles=filament_appearance_tiles(identity,64,64);
  if(tiles.empty()){if(stock_object_valid(swatch_))stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(swatch_,1);return;}
  const auto key=Json{{"identity",identity}}.dump();
  if(!stock_object_valid(swatch_)||stock_function<void*(*)(void*)>(lv_obj_get_parent)(swatch_)!=content_){
   swatch_=stock_function<void*(*)(void*)>(lv_obj_create)(content_);if(!swatch_)return;
   stock_dialog_backdrop(swatch_);stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag)(swatch_,2);
   stock_object_place(swatch_,36,94,64,64);clip_appearance(swatch_,32);swatch_key_.clear();
  }
  stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag)(swatch_,1);
  if(key==swatch_key_)return;
  swatch_key_=key;stock_function<void(*)(void*)>(lv_obj_clean)(swatch_);
  for(const auto&t:tiles){
   auto*tile=stock_function<void*(*)(void*)>(lv_obj_create)(swatch_);if(!tile)return;
   stock_dialog_backdrop(tile);stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag)(tile,2);
   stock_object_place(tile,t.x,t.y,t.w,t.h);
   stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(tile,t.colour,0);
   stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(tile,255,0);
  }
 }
 void visible(const std::string&id,bool show){auto it=objects_.find(id);if(it!=objects_.end())stock_function<void(*)(void*,unsigned)>(show?lv_obj_clear_flag:lv_obj_add_flag)(it->second.first,1);}
 void enabled(const std::string&id,bool enable){enabled_[id]=enable;auto it=objects_.find(id);if(it!=objects_.end())stock_function<void(*)(void*,unsigned)>(enable?lv_obj_clear_state:lv_obj_add_state)(it->second.first,128);}
 void control(const std::string&id,const std::string&text,int x,int y,int w,int h,bool clickable){
  auto it=objects_.find(id);
  if(it==objects_.end()){
   void*object=clickable?stock_function<void*(*)(void*)>(lv_btn_create)(content_):stock_function<void*(*)(void*)>(lv_label_create)(content_);
   if(!object)return;
   void*caption=object;
   if(clickable){
    stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_add_style)(object,reinterpret_cast<void*>(0x463c8e8),0);
    stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_add_style)(object,reinterpret_cast<void*>(0x463c8f8),0x20);
    caption=stock_function<void*(*)(void*)>(lv_label_create)(object);
   }
   stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(caption,reinterpret_cast<void*>(MyriadPro_Regular_16),0);stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(caption,lv::theme::text,0);
   bindings_.push_back({this,object,content_,id});auto*b=&bindings_.back();
   stock_function<void*(*)(void*,void(*)(void*),int,void*)>(lv_obj_add_event_cb)(object,&event,0,b);
   it=objects_.emplace(id,std::make_pair(object,caption)).first;
  }
  auto*object=it->second.first;auto*caption=it->second.second;
  stock_function<void(*)(void*,int,int)>(lv_obj_set_size)(object,w,h);
  stock_function<void(*)(void*,int,int,int)>(lv_obj_align)(object,1,x,y);
  stock_function<void(*)(void*,const char*)>(lv_label_set_text)(caption,text.c_str());
  if(clickable)center_button_caption(object,caption,text);
 }
 void button(const std::string&id,const std::string&t,int x,int y,int w,int h){control(id,t,x,y,w,h,true);}
 void label(const std::string&id,const std::string&t,int x,int y,int w,int h){control(id,t,x,y,w,h,false);}
 static void event(void*e)noexcept{
  try{auto*b=static_cast<Binding*>(stock_function<void*(*)(void*)>(lv_event_get_user_data)(e));if(!b)return;auto*owner=b->owner;
   int code=stock_function<int(*)(void*)>(lv_event_get_code)(e);
   if(code==33){
    auto it=owner->objects_.find(b->id);if(it!=owner->objects_.end()&&it->second.first==b->object)owner->objects_.erase(it);
    for(auto it=owner->bindings_.begin();it!=owner->bindings_.end();++it)if(&*it==b){owner->bindings_.erase(it);break;}
   }else if(code==7&&owner->content_==b->content){

    if(owner->enabled_.count(b->id)&&!owner->enabled_.at(b->id))return;
    if(stock_function<bool(*)(void*,unsigned)>(lv_obj_has_flag)(b->object,1))return;
    if(b->id=="take-dock"&&!owner->take_allowed_)return;
    if(b->id=="nozzle"&&!owner->nozzle_allowed_)return;
    if(b->id=="edit-filament"){
     if(!owner->edit_allowed_)return;
     if(!lv::on_active_screen(b->content))return;
    }
    if(b->id.compare(0,5,"head:")==0){if(owner->select_head)owner->select_head(unsigned(std::stoul(b->id.substr(5))));}
    else if(owner->action)owner->action(b->id);
   }
  }catch(...){}
 }
};
}}
