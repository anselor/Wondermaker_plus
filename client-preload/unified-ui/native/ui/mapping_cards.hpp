// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// MappingCards: one card per file filament (slicer tool) of a print, four
// per row, 90 px wide. Each card is one tap target:
//   header  - the file filament's plain colour with its material and ">"
//   usage   - "49 g" (small, muted)
//   source  - spool in the source's look, its name ("A1", "Head 2") and
//             material; "Choose" when none is chosen, or the openACE
//             tool's note ("No slot", "Empty", "Offline", "Busy", "No tool")
//   head    - nozzle and the circled head number (35 px stock icon)
// Up to 8 cards are 128 tall (two rows in 266 px); with more they are 120
// tall so the third row's header shows 12 px below two rows (the parent
// scrolls).
// A card without a source has an accent outline; one whose route cannot be
// used a red outline and a muted head. Cards are kept by key: a re-render
// updates them in place, and reordering never moves a binding to another key.
#include "filament_tile.hpp"
#include <functional>
#include <map>
namespace wmp_ui { namespace native {

class MappingCards {
public:
 struct Card {
  std::string key;               // row id
  std::string material,usage;    // file filament
  std::uint32_t colour=0xff888888U;
  bool chosen=false,eligible=false;
  std::string source,source_material;
  int head=-2;                   // 0..3: the circled number; -2: none
  std::string note;              // openACE: why the tool has no usable slot
  Json source_identity=Json::object();bool source_known=false;
 };
 struct Geometry{int h,header_h,usage_y,spool_y,spool_h,slot_y,slot_h,material_y,rule_y,head_y;std::uintptr_t slot_font;};
 static Geometry geometry(bool compact){
  // h, header, usage, spool y/h, slot y/h, material, rule, head row (35)
  return compact?Geometry{120,26,26,46,34,44,20,63,84,85,MyriadPro_Regular_16}
                :Geometry{128,30,30,52,36,48,26,72,92,93,MyriadPro_Regular_20};
 }
 static constexpr int card_w=90,gap=6,margin=4,compact_from=9;
 static int columns(int width){return std::max(1,(width-2*margin+gap)/(card_w+gap));}
 // (key, card object) of a click; the owner applies its own gates.
 std::function<void(const std::string&,void*)>pressed;

 // Returns the content height.
 int render(void*parent,const std::vector<Card>&cards,int width){
  tree_.begin_frame();
  const int cols=columns(width);const auto g=geometry(cards.size()>=std::size_t(compact_from));
  const int x0=std::max(0,(width-cols*card_w-(cols-1)*gap)/2);
  std::map<void*,std::string>shown;
  for(std::size_t i=0;i<cards.size();++i){
   const int x=x0+int(i%cols)*(card_w+gap),y=margin+int(i/cols)*(g.h+gap);
   auto*c=card(parent,cards[i],x,y,g);
   shown[c]=cards[i].key;
   if(!bound_.count(c)){if(!lv::on_event<MappingCards,&MappingCards::clicked>(c,lv::event_clicked,this))throw std::runtime_error("Mapping card binding failed");}
  }
  bound_=shown;
  tree_.retire();
  const int rows=(int(cards.size())+cols-1)/cols;
  return margin+rows*(g.h+gap);
 }
 void enabled(bool enable){for(const auto&c:bound_)if(lv::valid(c.first))lv::enabled(c.first,enable);}
 bool owns(void*object)const{return bound_.count(object)!=0;}
 void*card(const std::string&key)const{for(const auto&c:bound_)if(c.second==key)return c.first;return nullptr;}
 std::vector<void*>cards()const{std::vector<void*>out;for(const auto&c:bound_)out.push_back(c.first);return out;}
 // Forget every card without deleting (the parent was deleted).
 void clear(){tree_.clear();bound_.clear();}
 // Delete every card.
 void remove(){tree_.begin_frame();tree_.retire();bound_.clear();}
private:
 KeyedTree tree_;std::map<void*,std::string>bound_;
 void clicked(void*event){
  auto*target=lv::event_target(event);const auto it=bound_.find(target);
  if(it!=bound_.end()&&pressed){const auto key=it->second;pressed(key,target);}
 }
 void*card(void*parent,const Card&m,int x,int y,const Geometry&g){
  auto*c=tree_.widget(parent,lv_btn_create,"card:"+m.key);
  tree_.style(c,0x463c8e8); // stock btn_style
  for(auto pad:{lv_obj_set_style_pad_top,lv_obj_set_style_pad_bottom,lv_obj_set_style_pad_left,lv_obj_set_style_pad_right})lv::style_value(c,pad,0);
  lv::place_aligned(c,x,y,card_w,g.h);clip_appearance(c,8);
  if(!m.chosen)TileArt::border(c,2,lv::theme::accent);
  else if(!m.eligible)TileArt::border(c,2,TileArt::unusable);
  else lv::style_value(c,lv_obj_set_style_border_width,0);
  const auto ink=TileArt::ink_on(m.colour);
  auto*bar=TileArt::box(tree_,c,"header",0,0,card_w,g.header_h,m.colour);
  // Material in 68 px ("Unknown" is 68 in Regular_16), ">" in the last 14.
  const int text_w=card_w-6-16;
  const auto font=TileArt::material_font(m.material,MyriadPro_Bold_20);
  const int th=font==MyriadPro_Bold_20?25:20;
  TileArt::label(tree_,bar,"material",m.material,6,(g.header_h-th)/2,text_w,th,font,ink);
  TileArt::label(tree_,bar,"more",">",card_w-14,(g.header_h-26)/2,12,26,MyriadPro_Regular_20,ink,2);
  TileArt::label(tree_,c,"usage",m.usage,8,g.usage_y,card_w-16,20,MyriadPro_Regular_16,lv::theme::muted);
  const int tx=30,tw=card_w-tx-4;
  if(m.chosen){
   TileArt::spool(tree_,c,"spool",6,g.spool_y,g.spool_h,m.source_identity,m.source_known);
   // "A1" in the larger font; longer names ("Slot 1") in Regular_16. A
   // hand-fed head has no name here (its number is on the head line): the
   // material moves up.
   const auto first=m.source.empty()?m.source_material:m.source;
   const auto slot_font=first.size()<=3?g.slot_font:std::uintptr_t(MyriadPro_Regular_16);
   TileArt::label(tree_,c,"slot",first,tx,g.slot_y,tw,g.slot_h,slot_font,lv::theme::text);
   TileArt::label(tree_,c,"slot-material",m.source.empty()?"":m.source_material,tx,g.material_y,tw,20,MyriadPro_Regular_16,lv::theme::text);
  }else{
   TileArt::spool(tree_,c,"spool",6,g.spool_y,g.spool_h,Json::object(),false);
   TileArt::label(tree_,c,"slot",m.note.empty()?"Choose":m.note,tx,g.slot_y+12,tw,20,MyriadPro_Regular_16,m.note.empty()?lv::theme::accent:TileArt::unusable);
   TileArt::label(tree_,c,"slot-material","",tx,g.material_y,tw,20,MyriadPro_Regular_16,lv::theme::text);
  }
  TileArt::box(tree_,c,"rule",6,g.rule_y,card_w-12,1,lv::theme::rule);
  TileArt::nozzle(tree_,c,"nozzle",8,g.head_y+(TileArt::head_icon_size-24)/2,m.head<0?lv::theme::muted:lv::theme::text);
  if(m.head>=0){
   auto*icon=TileArt::head_icon(tree_,c,"head",m.head,tx,g.head_y,false);
   lv::style_value(icon,lv_obj_set_style_opa,m.chosen&&!m.eligible?128:255);
  }
  return c;
 }
};

}}
