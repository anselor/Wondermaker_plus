// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui/lv.hpp"
#include "ui/stock_header_action.hpp"
#include <functional>
#include <string>
#include <vector>
namespace wmp_ui { namespace native {
// "Raise bed 25 mm" in the free space of the XYZ page: left of the XY down
// arrow, under the left arrow, in the row of the down arrow. Shown only
// while the printer offers a guarded raise (idle, Z not homed, a head
// mounted). The stock 1.1.13 page (800 x 480) places Home Z at x 542..620,
// y 252..330, the XY down arrow at x 322..402, y 348..428 and the step
// column at x 123..183, so the space x 200..314, y 348..428 is empty.
class StockRaiseBed {
 void*button_=nullptr,*parent_=nullptr,*anchor_=nullptr;
 struct Rect{short left,top,right,bottom;};
 static constexpr unsigned ignore_layout=1u<<17; // LV_OBJ_FLAG_IGNORE_LAYOUT
 static constexpr int width=114,height=80;
 static constexpr int from_home_z_left=-342,from_home_z_bottom=18;
 // The XYZ page's Home Z button: the stock XYZ handler with click id 13.
 static void*home_z(void*screen){
  const auto children=lv::fn<unsigned(*)(void*)>(lv_obj_get_child_cnt);
  const auto child=lv::fn<void*(*)(void*,int)>(lv_obj_get_child);
  const auto handler=lv::fn<void*(*)(void*,void(*)(void*))>(lv_obj_get_event_user_data);
  std::vector<void*>nodes{screen};
  for(std::size_t i=0;i<nodes.size()&&nodes.size()<512;++i){
   auto*node=nodes[i];if(!lv::valid(node))continue;
   if(handler(node,reinterpret_cast<void(*)(void*)>(home_event))==reinterpret_cast<void*>(13))return node;
   const auto count=children(node);
   for(unsigned j=0;j<count&&nodes.size()<512;++j)nodes.push_back(child(node,int(j)));
  }
  return nullptr;
 }
 void pressed(void*event){
  if(lv::event_target(event)!=button_||!lv::shown_under(button_,lv::active_screen()))return;
  if(press)press();
 }
 void deleted(void*event){if(lv::event_target(event)==button_)button_=parent_=anchor_=nullptr;}
public:
 std::function<void()> press;
 bool installed()const{return lv::valid(button_);}
 bool shown()const{return installed()&&!lv::has_hidden_flag(button_);}
 // Called after the XYZ page is built on the active screen. The button
 // belongs to the XYZ page's own content (the nearest ancestor of Home Z
 // that holds the free space), so another Settings tab never shows it.
 bool install(void*screen){
  if(!lv::valid(screen))return false;
  auto*anchor=home_z(screen);if(!anchor){remove();return false;}
  Rect box{};
  lv::fn<void(*)(void*)>(lv_obj_update_layout)(anchor);
  lv::fn<void(*)(void*,Rect*)>(lv_obj_get_coords)(anchor,&box);
  const int sw=lv::fn<int(*)(void*)>(lv_obj_get_width)(screen),sh=lv::fn<int(*)(void*)>(lv_obj_get_height)(screen);
  // Placed from Home Z, in screen coordinates; kept inside the screen.
  const int x=std::max(8,std::min(int(box.left)+from_home_z_left,sw-width-8));
  const int y=std::max(62,std::min(int(box.bottom)+from_home_z_bottom,sh-height-8));
  void*page=nullptr;
  for(auto*p=lv::parent(anchor);p&&p!=screen&&lv::valid(p);p=lv::parent(p)){
   Rect area{};lv::fn<void(*)(void*,Rect*)>(lv_obj_get_coords)(p,&area);
   if(area.left<=x&&area.top<=y&&area.right>=x+width-1&&area.bottom>=y+height-1){page=p;break;}
  }
  if(!page){remove();return false;} // Never float over another tab.
  if(installed()&&parent_==page){anchor_=anchor;return true;}
  remove();
  Rect origin{};lv::fn<void(*)(void*,Rect*)>(lv_obj_get_coords)(page,&origin);
  button_=stock_header_action(page,"Raise bed\n25 mm",x-origin.left,y-origin.top,width,height,height);
  if(!button_)return false;
  parent_=page;anchor_=anchor;
  lv::fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(button_,ignore_layout);
  // Correct for the page's padding and scroll: land on (x, y) on screen.
  Rect placed{};lv::fn<void(*)(void*)>(lv_obj_update_layout)(button_);
  lv::fn<void(*)(void*,Rect*)>(lv_obj_get_coords)(button_,&placed);
  if(placed.left!=x||placed.top!=y)
   lv::fn<void(*)(void*,int,int)>(lv_obj_set_pos)(button_,x-origin.left+(x-placed.left),y-origin.top+(y-placed.top));
  lv::background(button_,lv::theme::panel);
  if(!lv::on_event<StockRaiseBed,&StockRaiseBed::pressed>(button_,lv::event_clicked,this)||
     !lv::on_event<StockRaiseBed,&StockRaiseBed::deleted>(button_,lv::event_delete,this)){remove();return false;}
  lv::hidden(button_,true);
  return true;
 }
 void*parent()const{return installed()?parent_:nullptr;}
 // Shown only while its Home Z is on screen: a tab that keeps the shared
 // panel but replaces or hides the XYZ controls hides it as well.
 void show(bool visible){if(installed())lv::hidden(button_,!(visible&&lv::on_active_screen(anchor_)));}
 void remove(){auto*b=button_;button_=parent_=anchor_=nullptr;if(lv::valid(b))lv::fn<void(*)(void*)>(lv_obj_del)(b);}
};
}}
