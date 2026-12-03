// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Filament slot cards: a full-width stock button with a colour swatch
// (appearance tiles included), the source title, brand and material, the
// assigned head and, when the slot cannot be chosen, the reason.
//
// appearance_swatch() is the shared drawing of appearance tiles into a
// rounded clip mask; callers own the mask and tile objects.
#include "keyed_tree.hpp"
#include "../filament_appearance.hpp"
#include "../stock_dialog_backdrop.hpp"
#include "../stock_palette.hpp"
#include "../../head_label.hpp"
#include <functional>
#include <map>
#include <string>
#include <vector>
namespace wmp_ui { namespace native {

// Draws the appearance tiles of `identity` into a mask at (x,y,width,height)
// of its parent, clipped to a circle/rounded rectangle. `mask()` returns the
// mask object; `tile(mask,index)` returns the object for tile `index`. Both
// are called only when there is at least one tile. Returns the tile count.
template<class MaskFn,class TileFn>
inline std::size_t appearance_swatch(const Json&identity,int x,int y,int width,int height,MaskFn mask,TileFn tile){
 const auto tiles=filament_appearance_tiles(identity,width,height);
 if(tiles.empty())return 0;
 auto*m=mask();
 stock_dialog_backdrop(m);lv::place_aligned(m,x,y,width,height);clip_appearance(m,32767);
 lv::hidden(m,false);lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(m,2);
 for(std::size_t i=0;i<tiles.size();++i){
  auto*p=tile(m,i);const auto&t=tiles[i];
  stock_dialog_backdrop(p);lv::place_aligned(p,t.x,t.y,t.w,t.h);
  lv::hidden(p,false);lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(p,2);
  lv::background(p,t.colour);
 }
 return tiles.size();
}

struct SlotCard {
 struct Model {
  std::string key;          // stable identity of the slot (source id)
  std::string title;        // first line, e.g. "ACE 1 - Slot 2"
  std::string detail;       // brand and material; empty for no line
  std::string head;         // assigned head id "h0".."h3"; empty for no line
  std::string reason;       // shown when disabled
  Json identity=Json::object();
  bool enabled=true;
 };
 static constexpr int max_swatch=40,text_gap=12;
 static constexpr std::uintptr_t button_style=0x463c8e8;

 // Caption lines joined by newlines.
 static std::string caption(const Model&m){
  std::string text=m.title;
  auto line=[&](const std::string&s){if(!s.empty())text+=(text.empty()?"":"\n")+s;};
  line(m.detail);
  if(!m.head.empty())line(head_label(m.head,"Unassigned"));
  if(!m.enabled)line(m.reason);
  return text;
 }

 // Renders the card for `m` in `tree` under `parent` and returns the button.
 // The caption label is the button's first child.
 static void*render(KeyedTree&tree,void*parent,const Model&m,int x,int y,int width,int height){
  auto*card=tree.widget(parent,lv_btn_create,"slot:"+m.key);
  tree.style(card,button_style);lv::place(card,x,y,width,height);
  auto*text=tree.widget(card,lv_label_create,"text");
  auto*swatch=tree.widget(card,lv_obj_create,"swatch");
  lv::fn<void(*)(void*)>(lv_obj_update_layout)(card);
  const int cw=lv::fn<int(*)(void*)>(lv_obj_get_content_width)(card);
  const int ch=lv::fn<int(*)(void*)>(lv_obj_get_content_height)(card);
  const int side=std::max(1,std::min(int(max_swatch),ch));

  stock_dialog_backdrop(swatch);lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(swatch,2);
  lv::place_aligned(swatch,0,(ch-side)/2,side,side);
  lv::style_value(swatch,lv_obj_set_style_radius,side/2);
  std::uint32_t rgb=0;
  if(stock_rgb(identity_display_text(m.identity,"color",""),rgb)){
   lv::background(swatch,rgb);lv::style_value(swatch,lv_obj_set_style_border_width,0);
  }else{
   // Unknown colour: an outline, as on the ACE page.
   lv::style_value(swatch,lv_obj_set_style_bg_opa,0);lv::style_value(swatch,lv_obj_set_style_border_width,2);
   lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_border_color)(swatch,0xff999999U,0);
  }
  lv::style_value(swatch,lv_obj_set_style_opa,m.enabled?255:128);
  appearance_swatch(m.identity,0,0,side,side,
   [&]{return tree.widget(swatch,lv_obj_create,"mask");},
   [&](void*mask,std::size_t i){return tree.widget(mask,lv_obj_create,"tile:"+std::to_string(i));});

  const auto value=caption(m);
  const int lines=1+int(std::count(value.begin(),value.end(),'\n'));
  const int left=side+text_gap,th=std::max(1,std::min(ch,MyriadPro_Regular_16_line_height*lines));
  lv::style_label(text,lv::theme::font_body,m.enabled?lv::theme::text:lv::theme::muted);
  lv::style_value(text,lv_obj_set_style_text_align,1);
  tree.text(text,value);lv::place_aligned(text,left,(ch-th)/2,std::max(1,cw-left),th);
  lv::enabled(card,m.enabled);
  return card;
 }
};

// Vertical list of slot cards reconciled by key: cards are created once per
// key, updated in place and deleted when their key is no longer rendered.
class SlotList {
public:
 static constexpr int default_height=66,default_gap=6;
 // Runs once for each newly created card (bind its events here).
 std::function<void(const std::string&key,void*card)>created;

 // Renders `cards` top to bottom from y; returns the y below the last gap.
 int render(void*parent,const std::vector<SlotCard::Model>&cards,int x,int y,int width,int height=default_height,int gap=default_gap){
  tree_.begin_frame();std::map<std::string,void*>shown;
  for(const auto&m:cards){
   auto*card=SlotCard::render(tree_,parent,m,x,y,width,height);
   const auto old=objects_.find(m.key);
   if(old==objects_.end()||old->second!=card){shown[m.key]=card;objects_[m.key]=card;if(created)created(m.key,card);}
   else shown[m.key]=card;
   y+=height+gap;
  }
  objects_=shown;tree_.retire();
  return y;
 }
 void*card(const std::string&key)const{const auto it=objects_.find(key);return it==objects_.end()?nullptr:it->second;}
 std::vector<void*>cards()const{std::vector<void*>out;for(const auto&e:objects_)out.push_back(e.second);return out;}
 // Forget all cards without deleting them (the caller deleted the parent).
 void clear(){tree_.clear();objects_.clear();}
private:
 KeyedTree tree_;std::map<std::string,void*>objects_;
};

}}
