// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_api.hpp"
#include "stock_preview_widgets.hpp"
#include "ui/mapping_cards.hpp"
#include "../model.hpp"
#include <functional>
#include <set>
namespace wmp_ui { namespace native {
// Mapping cards inside the vendor's existing mapping panel (draw_preview:
// 389 x 270 at (281,66) of the preview content, 387 x 268 inside). The stock
// source/destination colour widgets stay hidden; MappingCards draws one card
// per slicer tool. The surrounding preview stays stock.
class StockPreviewRows {
 MappingCards cards_;
 StockPreviewWidgets widgets_;void*panel_=nullptr;std::string signature_;bool fresh_=false;
public:
 std::function<void(const std::string&)>select;
 StockPreviewRows(){cards_.pressed=[this](const std::string&key,void*card){
  if(!fresh_||!stock_object_valid(panel_)||!lv::on_active_screen(card)||!lv::inside(card,panel_)||!select)return;
  select(key);
 };}
 bool mount(const StockPreviewWidgets&w,const std::string&white){
  if(!stock_object_valid(w.content)||!stock_object_valid(w.sources[0])||white.empty())return false;
  auto*panel=parent(w.sources[0]);if(!stock_object_valid(panel)||panel==w.content||parent(panel)!=w.content)return false;
  std::set<void*>seen;
  for(unsigned i=0;i<4;++i)for(auto*p:{w.sources[i],w.destinations[i]})if(!stock_object_valid(p)||parent(p)!=panel||!seen.insert(p).second)return false;
  if(panel_==panel)return true;
  if(!lv::on_event<StockPreviewRows,&StockPreviewRows::panel_deleted>(panel,lv::event_delete,this))return false;
  cards_.remove();widgets_=w;panel_=panel;signature_.clear();
  stock_function<void(*)(void*,int)>(lv_obj_set_scroll_dir)(panel_,12);
  stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(panel_,16);
  return true;
 }
 // The card of a row (tests and the page's own checks).
 void*card(const std::string&row)const{return cards_.card(row);}
 void update(const Json&state,int width){
  if(!stock_object_valid(panel_)||width<320)return;
  const auto rows=state.value("rows",Json::array());
  fresh_=state.value("fresh",false)&&state.value("editable",false);if(!rows.is_array()||rows.size()>32){fresh_=false;readiness();return;}
  // Admission changes must not delete the widget under an active touch:
  // an unchanged frame touches nothing; cards stay bound to their row id.
  auto key=rows.dump()+state.value("heads",Json()).dump()+std::to_string(width);if(key==signature_){readiness();return;}
  std::set<std::string>ids;
  for(const auto&row:rows){const auto id=row.value("id","");if(id.empty()||!ids.insert(id).second){fresh_=false;readiness();return;}}
  const auto scroll=stock_function<int(*)(void*)>(lv_obj_get_scroll_y)(panel_);
  signature_=key;
  const auto count=stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt)(panel_);
  for(unsigned i=0;i<count;++i){auto*p=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(panel_,int(i));
   if(!cards_.owns(p))stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(p,1);
  }
  std::vector<MappingCards::Card>cards;
  for(const auto&row:rows)cards.push_back(card_model(row,state.value("heads",Json::array())));
  try{cards_.render(panel_,cards,width);}catch(...){fresh_=false;signature_.clear();throw;}
  readiness();
  stock_function<void(*)(void*,int,int)>(lv_obj_scroll_to_y)(panel_,scroll,0);
 }
 // A preview_state() row as a card: file material, colour and usage; the
 // chosen source's name, look and material; the route's head.
 static MappingCards::Card card_model(const Json&row,const Json&heads){
  MappingCards::Card c;const auto slice=row.value("sliced",Json::object());
  c.key=row.value("id","");c.material=slice.value("material","Unknown");c.usage=TileArt::usage(slice);
  c.colour=TileArt::identity_rgb(slice);c.note=slice.value("tool_note","");
  const auto source=row.value("source",Json());const auto route=row.value("route",Json());
  c.chosen=route.is_object();c.eligible=c.chosen&&row.value("eligible",false);
  if(source.is_object()){
   const auto loaded=TileArt::loaded_identity(source,heads);
   c.source_identity=loaded.is_null()?source.value("identity",Json::object()):loaded;
   c.source_known=TileArt::known_colour(c.source_identity);
   // A hand-fed head is shown by its circled number on the head line.
   c.source=source.value("kind","")=="external"?"":TileArt::source_name(source,source.value("slot",-1));
   c.source_material=identity_display_text(c.source_identity,"material","Unknown");
  }
  const auto head=route.is_object()?route.value("head",source.is_object()?source.value("head",""):""):"";
  c.head=c.chosen?TileArt::head_index(head):-2;
  if(c.head<0)c.head=-2;
  return c;
 }
private:
 void readiness(){cards_.enabled(fresh_);}
 static void*parent(void*p){return stock_function<void*(*)(void*)>(lv_obj_get_parent)(p);}
 void panel_deleted(void*e){if(lv::event_target(e)==panel_){panel_=nullptr;cards_.clear();signature_.clear();fresh_=false;}}
};
}}
