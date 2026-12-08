// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Surfaces a WM+ view opens on.
//
// Rule: a view covers the whole screen only when it is an alert the user
// must not be able to ignore (power-loss Continue at boot, the dock-fault
// rehome prompt, the bed-lowering fault and Raise bed prompt, the pause
// prompt). Every other view covers only the current tab's content pane, like
// stock Maintenance, so the sidebar tab icons and the status bar stay usable.
//
// Stock 1.1.13 layout (live object trees, analysis/unified-ui-native/
// activation-run/layers.json and activation-stockwidgets-r63/about-tree.json):
//   active screen (display size): status bar (0,0,800,55) and the page
//   container (0,55,800,425); a page holds its full-width sidebar wrapper and
//   its content panel, 695x357 at screen (90,110).
// tab_pane() uses the page's content panel when it has one; otherwise the
// panel's rectangle below, from the display size.
#include "lv.hpp"
namespace wmp_ui { namespace native { namespace surface {

// A parent and a rectangle in its coordinates.
struct Area {
 void*parent=nullptr;int x=0,y=0,w=0,h=0;
 bool valid()const{return parent&&w>0&&h>0;}
 // A rectangle inside this one (x, y from its top-left corner).
 Area inner(int left,int top,int width,int height)const{Area a=*this;a.x+=left;a.y+=top;a.w=width;a.h=height;return a;}
};

// Stock content panel in screen coordinates, for pages without the panel
// object: left of it the sidebar, above it the status bar and Settings tabs.
constexpr int pane_left=90,pane_top=110,pane_right_margin=15,pane_bottom_margin=13;
// A content panel: narrower than the display, at least this large, and on
// screen right of the sidebar and below the status bar.
constexpr int panel_min_width=640,panel_min_height=300,panel_min_left=64,panel_min_top=55;

namespace detail {
struct Box{short left,top,right,bottom;};
inline Box box(void*object){Box b{};lv::fn<void(*)(void*,Box*)>(lv_obj_get_coords)(object,&b);return b;}
inline int width(void*object){return lv::fn<int(*)(void*)>(lv_obj_get_width)(object);}
inline int height(void*object){return lv::fn<int(*)(void*)>(lv_obj_get_height)(object);}
inline void*display(){return lv::fn<void*(*)()>(lv_disp_get_default)();}
inline void*screen(){return lv::fn<void*(*)(void*)>(lv_disp_get_scr_act)(display());}
inline bool layer(void*object){
 return object==screen()||object==lv::fn<void*(*)(void*)>(lv_disp_get_layer_top)(display())
  ||object==lv::fn<void*(*)(void*)>(lv_disp_get_layer_sys)(display());
}
inline bool panel(void*object,int display_w,int display_h){
 if(!lv::valid(object)||lv::has_hidden_flag(object))return false;
 const int w=width(object),h=height(object);
 return w>=panel_min_width&&w<display_w&&h>=panel_min_height&&h<display_h;
}
// The first shown content panel below root, breadth first, at most `depth`
// levels down; hidden subtrees are skipped.
inline void*find_panel(void*root,unsigned depth,int display_w,int display_h){
 const auto count=lv::fn<unsigned(*)(void*)>(lv_obj_get_child_cnt);
 const auto child=lv::fn<void*(*)(void*,int)>(lv_obj_get_child);
 struct Item{void*node;unsigned depth;};Item items[128];unsigned head=0,tail=0;items[tail++]={root,0};
 while(head<tail){
  const auto item=items[head++];
  if(item.depth>=depth)continue;
  const auto n=count(item.node);
  for(unsigned i=0;i<n;++i){
   auto*c=child(item.node,int(i));
   if(!lv::valid(c)||lv::has_hidden_flag(c))continue;
   if(panel(c,display_w,display_h)){
    const auto b=box(c);
    if(b.left>=panel_min_left&&b.top>=panel_min_top)return c;
   }
   if(tail<128)items[tail++]={c,item.depth+1};
  }
 }
 return nullptr;
}
}

// The whole of parent from its origin. The
// screen and the display layers are display sized (empty until LVGL has
// sized them); a stock full-screen frame such as the setup guide's page
// gives its own size.
// A null parent gives no surface; full_screen() is the active screen's.
inline Area full_screen(void*parent){
 if(!lv::valid(parent))return Area();
 Area a;a.parent=parent;a.w=detail::width(parent);a.h=detail::height(parent);return a;
}

// The current tab's content pane on page: the active screen, the top or
// system layer, a stock page, or the content panel itself. A null page gives
// no surface; tab_pane() is the active screen's.
//   content panel     -> the panel's content area
//   stock page        -> the rectangle of its content panel, on the page
//   screen or layer   -> the content panel of the active page, in screen
//                        coordinates
// Without a panel object, the stock panel rectangle (pane_* constants).
// Empty while LVGL has not sized the screen or layer.
inline Area tab_pane(void*page){
 auto*screen=detail::screen();
 if(!lv::valid(page)||!lv::valid(screen))return Area();
 const int dw=detail::width(screen),dh=detail::height(screen);
 const bool on_layer=detail::layer(page);
 if(on_layer&&(detail::width(page)<=0||detail::height(page)<=0))return Area();
 Area a;a.parent=page;
 if(!on_layer&&detail::panel(page,dw,dh)){
  a.w=lv::fn<int(*)(void*)>(lv_obj_get_content_width)(page);a.h=lv::fn<int(*)(void*)>(lv_obj_get_content_height)(page);
  return a;
 }
 const auto origin=on_layer?detail::Box{}:detail::box(page);
 if(auto*p=detail::find_panel(on_layer?screen:page,on_layer?3:2,dw,dh)){
  const auto b=detail::box(p);
  a.x=b.left-origin.left;a.y=b.top-origin.top;a.w=detail::width(p);a.h=detail::height(p);
  return a;
 }
 a.x=pane_left-origin.left;a.y=pane_top-origin.top;
 a.w=dw-pane_left-pane_right_margin;a.h=dh-pane_top-pane_bottom_margin;
 return a;
}
inline Area full_screen(){return full_screen(detail::screen());}
inline Area tab_pane(){return tab_pane(detail::screen());}

// The print page's preview area, a card inside the tab pane: the stock print
// title, progress, temperatures and print actions stay uncovered. The print
// page gives the area no object of its own.
constexpr int print_card_left=26,print_card_top=62,print_card_width=248,print_card_height=198;
inline Area print_card(void*screen){
 const auto pane=tab_pane(screen);if(!pane.valid())return pane;
 return pane.inner(print_card_left,print_card_top,print_card_width,print_card_height);
}
}}}
