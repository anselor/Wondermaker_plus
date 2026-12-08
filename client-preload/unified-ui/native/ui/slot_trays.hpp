// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// SlotTrays: the filament source chooser of the print preview. Its own
// scroll pane fills the preview content:
//   header - "Choose filament" (183 px in Bold_24), the file filament being matched (plain
//            colour chip), CANCEL (ActionBar, 128 x 48)
//   reason - one line, empty until an unusable tile is tapped
//   trays  - one rounded tray of four slot tiles per ACE unit, then
//            "External" for hand-fed heads, two trays per row, the name
//            under each tray
// A tile shows the slot ("A1") and the head it feeds as one line: the
// circled head number, or the struck ring when detached ("A1" 26 px +
// 2 + 35 px icon); its material below. A hand-fed head's tile shows its
// circled number. The
// row's current source has an accent ring. One tap on a usable tile emits
// "choose:<route>" (or "route-source:<source>" when several routes use it);
// a tap on an unusable tile shows why. With "picker_route_source" set, the
// routes of that source are listed instead ("Choose tool route").
// Emitted actions: "picker-close", "picker-back", "choose:...", "route-source:...".
#include "filament_tile.hpp"
#include "keyed_controls.hpp"
#include "action_bar.hpp"
#include <functional>
#include <map>
namespace wmp_ui { namespace native {

class SlotTrays {
public:
 static constexpr int tile_h=70,tile_gap=8,pad=8,label_h=22,tray_gap_x=16,tray_gap_y=10,reason_y=50,top=76,max_tray_w=320;
 // Tray width for a pane: two trays per row.
 static int tray_width(int width){return std::min(int(max_tray_w),(width-24-tray_gap_x)/2);}
 static int tile_width(int width){return (tray_width(width)-2*pad-3*tile_gap)/4;}
 static int tray_height(){return pad+tile_h+4+label_h+6;}
 std::function<void(const std::string&)>action;
 // An unusable tile was tapped: render again to show its reason.
 std::function<void()>redraw;

 // The view's pane in `content`; null on allocation failure.
 void*mount(void*content){
  clear();
  pane_=KeyedControls::scroll_pane(content);if(!pane_)return nullptr;
  stock_dialog_backdrop(pane_);lv::fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(pane_,16);
  cancel_.pressed=[this](const std::string&id){if(action)action(id);};
  return pane_;
 }
 void*pane()const{return pane_;}
 // Forget the pane and its widgets (the caller deleted it).
 void clear(){tree_.clear();bound_.clear();pane_=nullptr;tapped_.clear();row_.clear();}
 // `chooser`: App::source_picker_state(); `row`: the preview_state() row
 // being mapped; `editable`: choices may be made now.
 void update(const Json&chooser,const Json&row,int width,int height,bool editable){
  if(!lv::valid(pane_))return;
  if(row.value("id","")!=row_){row_=row.value("id","");tapped_.clear();}
  editable_=editable;choice_.clear();
  lv::place_aligned(pane_,0,0,width,height);
  tree_.begin_frame();std::map<void*,std::string>shown;
  const auto slice=row.value("sliced",Json::object());
  const auto route_source=chooser.value("picker_route_source","");
  TileArt::label(tree_,pane_,"title",route_source.empty()?"Choose filament":"Choose tool route",12,10,route_source.empty()?190:210,29,MyriadPro_Bold_24,lv::theme::text);
  const auto fill=TileArt::identity_rgb(slice);
  auto*chip=TileArt::box(tree_,pane_,"matching",route_source.empty()?212:232,8,84,32,fill,6);
  const auto material=slice.value("material","Unknown");
  const auto font=TileArt::material_font(material,MyriadPro_Bold_20);
  TileArt::label(tree_,chip,"material",material,4,font==MyriadPro_Bold_20?4:6,76,font==MyriadPro_Bold_20?25:20,font,TileArt::ink_on(fill),2);
  if(!cancel_attached_||cancel_parent_!=pane_){cancel_.attach(pane_,width-12,0);cancel_parent_=pane_;cancel_attached_=true;}
  cancel_.set({ActionBar::Action("picker-close","CANCEL")});
  const auto choices=chooser.value("picker_choices",Json::object());
  if(!route_source.empty()){
   auto*back=KeyedControls::button(tree_,pane_,"picker-back","Back to slots",12,top-24,width-24,48);shown[back]="picker-back";
   int y=top+32;
   for(const auto&route:choices.value(route_source,Json::array())){
    const auto id="choose:"+route.value("id","");
    auto*b=KeyedControls::button(tree_,pane_,id,route.value("label",route.value("id","")),12,y,width-24,48);
    lv::enabled(b,editable);shown[b]=id;y+=56;
   }
  }else{
   TileArt::label(tree_,pane_,"reason",tapped_.empty()?"":reason(chooser,tapped_),12,reason_y,width-24,22,MyriadPro_Regular_16,lv::theme::accent);
   const auto chosen=row.value("source",Json()).is_object()?row.at("source").value("id",""):"";
   const auto sources=chooser.value("sources",Json::array());const auto heads=chooser.value("heads",Json::array());
   struct Tray{std::string key,title;std::vector<Json>slots;bool external;};
   std::vector<Tray>trays;
   for(const auto&unit:chooser.value("units",Json::array())){
    Tray t{"unit:"+unit.value("id",""),ace_unit_name(chooser.value("units",Json::array()),unit.value("id","")),std::vector<Json>(4),false};
    for(const auto&s:sources)if(s.value("kind","")=="ace"&&s.value("unit","")==unit.value("id","")){const int i=s.value("slot",-1);if(i>=0&&i<4)t.slots[std::size_t(i)]=s;}
    trays.push_back(t);
   }
   // Hand-fed heads: heads no ACE slot feeds, in head order.
   Tray external{"external","External",{},true};
   for(unsigned index=0;index<4;++index){
    const auto head="h"+std::to_string(index);bool fed=false;
    for(const auto&o:sources)if(o.value("kind","")=="ace"&&o.value("head","")==head)fed=true;
    if(fed)continue;
    for(const auto&s:sources)if(s.value("kind","")=="external"&&s.value("head","")==head){external.slots.push_back(s);break;}
   }
   if(!external.slots.empty())trays.push_back(external);
   const int tw=tray_width(width),x0=std::max(12,(width-2*tw-tray_gap_x)/2);
   for(std::size_t i=0;i<trays.size();++i){
    const int x=x0+int(i%2)*(tw+tray_gap_x),y=top+int(i/2)*(tray_height()+tray_gap_y);
    auto*tray=TileArt::box(tree_,pane_,"tray:"+trays[i].key,x,y,tw,tray_height(),TileArt::tray_bg,12);
    TileArt::label(tree_,tray,"name",trays[i].title,pad,pad+tile_h+4,tw-2*pad,label_h,MyriadPro_Regular_16,lv::theme::text,2);
    for(std::size_t s=0;s<trays[i].slots.size()&&s<4;++s)
     tile(tray,trays[i].slots[s],heads,trays[i].external,int(s),tile_width(width),choices,chosen,shown);
   }
  }
  for(const auto&b:shown)if(!bound_.count(b.first)&&!lv::on_event<SlotTrays,&SlotTrays::clicked>(b.first,lv::event_clicked,this))throw std::runtime_error("Chooser binding failed");
  bound_=shown;
  tree_.retire();
 }
 // One plain line for an unusable source: the backend's route reason when
 // it gives one, otherwise empty slot, disconnected unit, or not available.
 static std::string reason(const Json&chooser,const std::string&id){
  for(const auto&s:chooser.value("sources",Json::array()))if(s.value("id","")==id){
   // Hand-fed heads are shown by their icon: "That head", not "Head N".
   const auto name=s.value("kind","")=="external"?std::string("That head"):TileArt::source_name(s,s.value("slot",-1));
   for(const auto&r:chooser.value("routes",Json::array()))if(r.value("source","")==id&&!r.value("reason","").empty())return name+": "+r.value("reason","");
   if(s.value("present",true)==false)return name+" is empty.";
   for(const auto&u:chooser.value("units",Json::array()))if(u.value("id","")==s.value("unit","")&&u.value("connected",true)==false)return ace_unit_name(chooser.value("units",Json::array()),u.value("id",""))+" is not connected.";
   return name+" is not available for this filament.";
  }
  return "";
 }
 // The tile object of a source (tests).
 void*tile_of(const std::string&source)const{for(const auto&b:bound_)if(b.second=="tile:"+source)return b.first;return nullptr;}
private:
 KeyedTree tree_;std::map<void*,std::string>bound_;void*pane_=nullptr;
 ActionBar cancel_;void*cancel_parent_=nullptr;bool cancel_attached_=false;
 std::string tapped_,row_;bool editable_=false;std::map<std::string,std::string>choice_;
 void clicked(void*event){
  const auto it=bound_.find(lv::event_target(event));if(it==bound_.end())return;
  const auto id=it->second;
  if(id.compare(0,5,"tile:")==0){
   const auto source=id.substr(5);const auto c=choice_.find(source);
   if(c==choice_.end()||c->second.empty()){tapped_=source;if(redraw)redraw();return;}
   if(!editable_)return;
   tapped_.clear();if(action)action(c->second);return;
  }
  if(id!="picker-back"&&!editable_)return;
  if(action)action(id);
 }
 void tile(void*tray,const Json&s,const Json&heads,bool external,int index,int w,const Json&choices,const std::string&chosen,std::map<void*,std::string>&shown){
  const int x=pad+index*(w+tile_gap),y=pad;
  // A slot openACE does not report is an empty, untappable tile.
  const auto id=s.is_object()?s.value("id",""):"";
  const auto routes=choices.value(id,Json::array());
  const auto loaded=s.is_object()?TileArt::loaded_identity(s,heads):Json();
  const auto shown_identity=!s.is_object()?Json::object():external?(loaded.is_null()?Json::object():loaded):s.value("identity",Json::object());
  const bool present=s.is_object()&&s.value("present",true)!=false&&identity_display_text(shown_identity,"material","Unknown")!="Unknown";
  const bool usable=present&&!routes.empty();
  if(!id.empty()&&id==chosen){
   // A 4 px accent ring with a 2 px gap, visible on any filament colour.
   TileArt::box(tree_,tray,"ring:"+id,x-6,y-6,w+12,tile_h+12,lv::theme::accent,11);
   TileArt::box(tree_,tray,"gap:"+id,x-2,y-2,w+4,tile_h+4,TileArt::tray_bg,8);
  }
  const auto identity=present?shown_identity:Json::object();
  const std::uint32_t fill=present?TileArt::identity_rgb(identity):TileArt::empty_fill;
  auto*t=TileArt::box(tree_,tray,"tile:"+std::to_string(index),x,y,w,tile_h,fill,6,s.is_object());
  clip_appearance(t,6);
  const auto ink=TileArt::ink_on(TileArt::mean_rgb(TileArt::tiles(tree_,t,"tiles",identity,0,0,w,tile_h,0),fill));
  // Top line: slot id and head icon, centred together; a hand-fed head
  // shows its circled number alone.
  const int icon=TileArt::head_icon_size;
  if(s.is_object()){
   if(external)TileArt::head_icon(tree_,t,"head",TileArt::head_index(s.value("head","")),(w-icon)/2,2,TileArt::light(ink));
   else{
    // Slot ids ("A1") are up to 27 px in Bold_20. A slot without an openACE
    // label is "S1".."S4" here: "Slot 1" (41 px) and the icon do not fit.
    auto name=identity_display_text(s,"label","");
    if(name.empty()||name.size()>3)name="S"+std::to_string(s.value("slot",index)+1);
    const int name_w=27,x0=std::max(2,(w-name_w-2-icon)/2);
    TileArt::label(tree_,t,"name",name,x0,7,name_w,25,MyriadPro_Bold_20,ink,3);
    TileArt::head_icon(tree_,t,"head",TileArt::head_index(s.value("head","")),x0+name_w+2,2,TileArt::light(ink));
   }
  }
  TileArt::label(tree_,t,"material",present?identity_display_text(identity,"material","Unknown"):"/",2,42,w-4,20,MyriadPro_Regular_16,ink,2);
  lv::style_value(t,lv_obj_set_style_opa,present&&!usable?90:255);
  lv::enabled(t,editable_||!usable);
  if(s.is_object()){
   choice_[id]=usable?(routes.size()==1?"choose:"+routes[0].value("id",""):"route-source:"+id):"";
   shown[t]="tile:"+id;
  }
 }
};

}}
