// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_dialog_backdrop.hpp"
#include "stock_header_action.hpp"
#include "../model.hpp"
#include <cstring>
#include <string>

namespace wmp_ui { namespace native {

class OpenAcePrintNotice {
public:
 void navigation(const char* name){
  home_=name&&std::strcmp(name,"main_page")==0;
  if(!home_)close();
 }
 void update(const Json& data,bool allowed){
  const auto&message=data.value("openace_print_notice","");
  if(message.empty()){
   if(data.value("fresh",false))dismissed_.clear();
   close();
   return;
  }
  if(!allowed||!home_||!data.value("fresh",false)){close();return;}
  const auto key=data.value("session","")+"\n"+data.value("openace_print_notice_head","")+"\n"+message;
  if(key==dismissed_){close();return;}
  auto*screen=stock_function<void*(*)(void*)>(lv_disp_get_scr_act)(nullptr);
  if(screen!=screen_)close();
  if(!stock_object_valid(screen))return;
  if(!stock_object_valid(root_)||!stock_object_valid(label_)){
   close();
   root_=stock_function<void*(*)(void*)>(lv_obj_create)(screen);
   if(!root_)return;
   screen_=screen;
   stock_dialog_backdrop(root_);
   // Use the print preview area. Keep the title, progress, temperatures
   // and print actions outside the notice.
   place(root_,116,172,248,198);
   stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(root_,lv::theme::card,0);
   stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(root_,255,0);

   title_=stock_function<void*(*)(void*)>(lv_label_create)(root_);
   auto*button=stock_header_action(root_,"DISMISS",142,160,100,36,36);
   auto*body=stock_function<void*(*)(void*)>(lv_obj_create)(root_);
   if(!title_||!button||!body||
      !lv::on_event<OpenAcePrintNotice,&OpenAcePrintNotice::dismiss_pressed>(button,7,this)){
    close();return;
   }
   place(title_,10,8,228,25);
   format(title_,MyriadPro_Regular_16,0xfff4ba67U);
   stock_dialog_backdrop(body);
   place(body,10,40,228,120);
   stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(body,16);
   stock_function<void(*)(void*,int)>(lv_obj_set_scroll_dir)(body,12);
   label_=stock_function<void*(*)(void*)>(lv_label_create)(body);
   if(!label_){close();return;}
   stock_function<void(*)(void*,int,int)>(lv_obj_set_pos)(label_,0,0);
   stock_function<void(*)(void*,int)>(lv_obj_set_width)(label_,218);
   stock_function<void(*)(void*,int)>(lv_label_set_long_mode)(label_,0);
   format(label_,MyriadPro_Regular_16,lv::theme::text);
  }
  if(key==shown_)return;
  auto heading=std::string("Filament running out");
  const auto head=data.value("openace_print_notice_head","");
  if(head.size()==2&&head[0]=='h'&&head[1]>='0'&&head[1]<='3')
   heading+=" · "+head_label(head);
  stock_function<void(*)(void*,const char*)>(lv_label_set_text)(title_,heading.c_str());
  stock_function<void(*)(void*,const char*)>(lv_label_set_text)(label_,message.c_str());
  shown_=key;
 }
private:
 static void place(void* object,int x,int y,int width,int height){
  stock_function<void(*)(void*,int,int)>(lv_obj_set_pos)(object,x,y);
  stock_function<void(*)(void*,int,int)>(lv_obj_set_size)(object,width,height);
 }
 static void format(void*object,std::uintptr_t font,std::uint32_t color){
  stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(object,reinterpret_cast<void*>(font),0);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(object,color,0);
 }
 void dismiss_pressed(void*){
  auto*self=this;
  if(!self)return;
  self->dismissed_=self->shown_;
  self->close();
 }
 void close(){
  if(stock_object_valid(root_))stock_function<void(*)(void*)>(lv_obj_del)(root_);
  root_=title_=label_=screen_=nullptr;
  shown_.clear();
 }
 bool home_=false;
 void*root_=nullptr,*title_=nullptr,*label_=nullptr,*screen_=nullptr;
 std::string shown_,dismissed_;
};
}}
