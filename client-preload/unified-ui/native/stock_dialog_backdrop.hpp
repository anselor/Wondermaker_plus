// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_api.hpp"
#include <initializer_list>
#include <vector>
namespace wmp_ui { namespace native {
// Keep the stock page visible around a scoped dialog. The transparent object
// still receives pointer input so taps cannot reach controls behind the dialog.
inline void stock_dialog_backdrop(void*root){
 stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(root,2); // CLICKABLE
 stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag)(root,16); // SCROLLABLE
 for(auto property:{lv_obj_set_style_bg_opa,lv_obj_set_style_border_width,
                    lv_obj_set_style_radius,lv_obj_set_style_pad_top,
                    lv_obj_set_style_pad_bottom,lv_obj_set_style_pad_left,
                    lv_obj_set_style_pad_right})
  stock_function<void(*)(void*,int,unsigned)>(property)(root,0,0);
}
// Suspend a card's visible children while a replacement owns its surface.
// The caller suspends the overview refresh until the replacement releases it.
class StockCardContents {
 void*card_=nullptr;
 std::vector<void*> hidden_;
public:
 bool replaces(void*card)const{return card&&card==card_;}
 void replace(void*card,void*view){
  if(!stock_object_valid(card)||replaces(card))return;
  restore();
  const auto count=stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt)(card);
  hidden_.reserve(count);card_=card;
  for(unsigned i=0;i<count;++i){
   auto*child=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(card,int(i));
   if(child==view||stock_function<bool(*)(void*,unsigned)>(lv_obj_has_flag)(child,1))continue;
   hidden_.push_back(child);
   stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(child,1);
  }
 }
 void restore(){
  for(auto*child:hidden_)
   if(stock_object_valid(child)&&stock_function<void*(*)(void*)>(lv_obj_get_parent)(child)==card_)
    stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag)(child,1);
  hidden_.clear();card_=nullptr;
 }
};
}}
