// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../button_caption.hpp"
#include "../stock_api.hpp"
#include "../stock_dialog_backdrop.hpp"
#include "surface.hpp"
#include <algorithm>
#include <functional>
#include <string>
namespace wmp_ui { namespace native {
namespace notice_colour {
constexpr std::uint32_t centered_card=0xff282828U; // centred confirmation card
constexpr std::uint32_t primary=0xffff5000U;       // centred confirm action
constexpr std::uint32_t destructive=0xffb42318U;   // confirm action that removes or stops
}
// Scoped explanation, optionally with an explicit confirmation callback.
// Closing a notice never dispatches that confirmation.
class StockNotice {
 void*root_=nullptr;void*close_=nullptr;void*confirm_=nullptr;void*middle_=nullptr;
protected:
 void*title_=nullptr;void*body_=nullptr;
 // One notice or confirmation. An empty primary is a plain notice with one
 // CLOSE action; an empty secondary takes the default caption for the layout.
 // The title is shown only on a confirmation.
 struct Layout{
  std::string title,body,primary,secondary;
  std::string middle; // compact confirmation only: a third action between the two
  bool centered=false,destructive=false;
 };
 void*primary_button()const{return confirm_;}
 void*secondary_button()const{return close_;}
 void*middle_button()const{return middle_;}
public:
 std::function<void()>dismissed,confirmed;
 // Optional: a confirmation press calls attempt() first; the notice closes
 // and fires `confirmed` only when it returns true, otherwise it stays open.
 std::function<bool()>attempt;
 // The optional middle action: middle_attempt() gates it like attempt();
 // the notice then closes and fires middle_confirmed.
 std::function<bool()>middle_attempt;
 std::function<void()>middle_confirmed;
 bool active()const{return stock_object_valid(root_);}
 void close(){auto*root=root_;root_=nullptr;close_=nullptr;confirm_=nullptr;middle_=nullptr;title_=nullptr;body_=nullptr;if(stock_object_valid(root))stock_function<void(*)(void*)>(lv_obj_del)(root);}
 bool show_centered_confirmation(void*parent,const std::string&message){
  return show(parent,message,"Confirm",true);
 }
 bool show(void*parent,const std::string&message,const std::string&confirm_text="",bool centered=false){
  Layout layout;layout.body=message;layout.primary=confirm_text;layout.centered=centered;
  return present(parent,layout);
 }
 // On a surface (surface::tab_pane or surface::full_screen).
 bool show(const surface::Area&area,const std::string&message,const std::string&confirm_text="",bool centered=false){
  Layout layout;layout.body=message;layout.primary=confirm_text;layout.centered=centered;
  return present(area,layout);
 }
protected:
 // Over the parent's content area.
 bool present(void*parent,const Layout&layout){
  surface::Area area;area.parent=parent;
  if(stock_object_valid(parent)){
   area.w=stock_function<int(*)(void*)>(lv_obj_get_content_width)(parent);area.h=stock_function<int(*)(void*)>(lv_obj_get_content_height)(parent);
  }
  return present(area,layout);
 }
 bool present(const surface::Area&area,const Layout&layout){
  close();if(!stock_object_valid(area.parent))return false;
  const bool centered=layout.centered,confirming=!layout.primary.empty();
  const bool titled=confirming&&!layout.title.empty();
  const int w=area.w,h=area.h;
  if(w<(centered?320:200)||h<160)return false;
  root_=stock_function<void*(*)(void*)>(lv_obj_create)(area.parent);if(!root_)return false;
  if(!lv::on_event<StockNotice,&StockNotice::deleted>(root_,33,this)){close();return false;}
  lv::add_style(root_,0x463c8d8);stock_dialog_backdrop(root_);stock_object_place(root_,area.x,area.y,w,h);
  auto*panel=stock_function<void*(*)(void*)>(lv_obj_create)(root_);if(!panel){close();return false;}
  const int pw=centered?(titled?std::min(w-32,704):w-28):std::min(confirming?560:460,w-16);
  const int ph=centered?(titled?std::min(h-24,300):h-24):std::min(confirming?280:220,h-16);
  lv::add_style(panel,0x463c8f8);stock_dialog_backdrop(panel);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(panel,centered?notice_colour::centered_card:lv::theme::card,0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(panel,255,0);
  stock_object_place(panel,(w-pw)/2,(h-ph)/2,pw,ph);
  if(titled){
   title_=stock_function<void*(*)(void*)>(lv_label_create)(panel);if(!title_){close();return false;}
   lv::caption(title_,layout.title,centered?MyriadPro_Bold_24:MyriadPro_Regular_22);
   if(centered){
    stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_text_align)(title_,2,0);
    stock_object_place(title_,16,8,pw-32,36);
   }else stock_object_place(title_,16,16,pw-32,36);
  }
  void*body=panel;
  if(confirming&&(!centered||titled)){
   body=stock_function<void*(*)(void*)>(lv_obj_create)(panel);if(!body){close();return false;}
   stock_dialog_backdrop(body);
   if(centered)stock_object_place(body,16,72,pw-32,ph-146);
   else stock_object_place(body,16,titled?58:16,pw-32,titled?ph-146:ph-104);
   stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(body,16);
   stock_function<void(*)(void*,int)>(lv_obj_set_scroll_dir)(body,12);
  }
  auto*label=stock_function<void*(*)(void*)>(lv_label_create)(body);if(!label){close();return false;}
  body_=label;
  lv::caption(label,layout.body);
  if(centered&&titled){
   stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(label,reinterpret_cast<void*>(MyriadPro_Regular_22),0);
   stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_text_align)(label,2,0);
   stock_function<void(*)(void*,int,int)>(lv_obj_set_pos)(label,16,8);
   stock_function<void(*)(void*,int)>(lv_obj_set_width)(label,pw-64);
   stock_function<void(*)(void*,int)>(lv_label_set_long_mode)(label,0);
  }else if(centered){
   stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(label,reinterpret_cast<void*>(MyriadPro_Regular_22),0);
   stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_text_align)(label,2,0);
   const int body_top=ph/5;
   const int button_top=ph*7/10;
   stock_object_place(label,16,body_top,pw-32,button_top-body_top-8);
  }else if(confirming){
   stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(label,reinterpret_cast<void*>(MyriadPro_Regular_22),0);
   stock_function<void(*)(void*,int,int)>(lv_obj_set_pos)(label,0,0);
   stock_function<void(*)(void*,int)>(lv_obj_set_width)(label,pw-40);
   stock_function<void(*)(void*,int)>(lv_label_set_long_mode)(label,0);
  }else stock_object_place(label,16,58,pw-32,ph-74);
  // Centred actions sit side by side under the text; a titled card keeps them
  // at its bottom edge.
  const int centered_top=titled?ph-72:ph*7/10;
  // Compact with a middle action: three equal 56 px actions in one row.
  const bool three=confirming&&!centered&&!layout.middle.empty();
  const int third=(pw-48)/3;
  close_=stock_function<void*(*)(void*)>(lv_btn_create)(panel);if(!close_){close();return false;}
  lv::add_style(close_,0x463c8e8);stock_dialog_backdrop(close_);
  if(centered)centered_button(close_,pw/2-139,centered_top,lv::theme::panel);
  else if(three)stock_object_place(close_,32+2*third,ph-72,third,56);
  else stock_object_place(close_,confirming?pw/2+8:pw-132,confirming?ph-72:6,confirming?pw/2-24:116,confirming?56:44);
  auto*text=stock_function<void*(*)(void*)>(lv_label_create)(close_);if(!text){close();return false;}
  const std::string negative=!layout.secondary.empty()?layout.secondary:centered?"Cancel":confirming?"CANCEL":"CLOSE";
  lv::caption(text,negative);center_button_caption(close_,text,negative);
  if(centered)centered_caption(text,titled);
  else if(confirming)large_button(close_,text);
  if(!lv::on_event<StockNotice,&StockNotice::pressed>(close_,7,this)){close();return false;}
  if(confirming){
   confirm_=stock_function<void*(*)(void*)>(lv_btn_create)(panel);if(!confirm_){close();return false;}
   lv::add_style(confirm_,0x463c8e8);stock_dialog_backdrop(confirm_);
   if(centered)centered_button(confirm_,pw/2+4,centered_top,layout.destructive?notice_colour::destructive:notice_colour::primary);
   else{
    stock_object_place(confirm_,16,ph-72,three?third:pw/2-24,56);
    if(layout.destructive){
     stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(confirm_,notice_colour::destructive,0);
     stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(confirm_,255,0);
    }
   }
   auto*text=stock_function<void*(*)(void*)>(lv_label_create)(confirm_);if(!text){close();return false;}
   lv::caption(text,layout.primary);center_button_caption(confirm_,text,layout.primary);
   if(centered)centered_caption(text,titled);
   else large_button(confirm_,text);
   if(!lv::on_event<StockNotice,&StockNotice::pressed>(confirm_,7,this)){close();return false;}
  }
  if(three){
   middle_=stock_function<void*(*)(void*)>(lv_btn_create)(panel);if(!middle_){close();return false;}
   lv::add_style(middle_,0x463c8e8);stock_dialog_backdrop(middle_);
   stock_object_place(middle_,24+third,ph-72,third,56);
   auto*text=stock_function<void*(*)(void*)>(lv_label_create)(middle_);if(!text){close();return false;}
   lv::caption(text,layout.middle);center_button_caption(middle_,text,layout.middle);large_button(middle_,text);
   if(!lv::on_event<StockNotice,&StockNotice::pressed>(middle_,7,this)){close();return false;}
  }
  return true;
 }
private:
 static void centered_button(void*button,int x,int y,std::uint32_t bg){
  stock_object_place(button,x,y,135,46);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_radius)(button,6,0);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(button,bg,0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(button,255,0);
 }
 // A titled card uses the bold action font across the full button height.
 static void centered_caption(void*label,bool titled){
  stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(label,reinterpret_cast<void*>(titled?MyriadPro_Bold_24:MyriadPro_Regular_22),0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_text_align)(label,2,0);
  if(titled)stock_object_place(label,4,8,127,40);
  else stock_object_place(label,4,10,127,28);
 }
 static void large_button(void*button,void*label){
  stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(label,reinterpret_cast<void*>(MyriadPro_Bold_24),0);
  const int width=stock_function<int(*)(void*)>(lv_obj_get_width)(button);
  stock_object_place(label,4,8,width-8,40);
 }
 void deleted(void*e){auto*o=this;if(o&&stock_function<void*(*)(void*)>(lv_event_get_target)(e)==o->root_){o->root_=nullptr;o->close_=nullptr;o->confirm_=nullptr;o->middle_=nullptr;o->title_=nullptr;o->body_=nullptr;}}
 // A disabled or hidden confirmation ignores presses and leaves the notice open.
 void pressed(void*e){
  auto*o=this;if(!o||!o->active())return;auto*target=stock_function<void*(*)(void*)>(lv_event_get_target)(e);if(target!=o->close_&&target!=o->confirm_&&target!=o->middle_)return;
  if(!lv::on_screen(o->root_))return;
  if(target==o->middle_){
   if(stock_function<bool(*)(void*,unsigned)>(lv_obj_has_state)(target,lv::state_disabled)||lv::has_hidden_flag(target))return;
   if(o->middle_attempt){auto attempt=o->middle_attempt;if(!attempt())return;}
   auto callback=o->middle_confirmed;o->close();if(callback)callback();return;
  }
  if(target==o->confirm_&&stock_function<bool(*)(void*,unsigned)>(lv_obj_has_state)(target,lv::state_disabled))return;
  if(target==o->confirm_&&lv::has_hidden_flag(target))return;
  if(target==o->confirm_&&o->attempt){auto attempt=o->attempt;if(!attempt())return;}
  auto callback=target==o->confirm_?o->confirmed:o->dismissed;o->close();if(callback)callback();
 }
};
}}
