// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui/form_page.hpp"
#include "../model.hpp"
#include <cstring>
#include <string>

namespace wmp_ui { namespace native {

class OpenAcePrintNotice {
public:
 OpenAcePrintNotice(){
  form_.action=[this](const std::string&id){if(id=="dismiss"){dismissed_=shown_;close();}};
  form_.deleted=[this]{screen_=nullptr;shown_.clear();};
 }
 OpenAcePrintNotice(const OpenAcePrintNotice&)=delete;
 OpenAcePrintNotice&operator=(const OpenAcePrintNotice&)=delete;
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
  auto*screen=lv::active_screen();
  if(screen!=screen_)close();
  if(!stock_object_valid(screen))return;
  if(!form_.active()||!form_.has("message")){
   close();
   // Use the print preview area. Keep the title, progress, temperatures
   // and print actions outside the notice.
   FormLayout layout;layout.background=lv::theme::card;
   // A notice heading, not a page header: body font in the notice colour.
   layout.title_x=10;layout.title_y=8;layout.title_h=25;layout.title_reserve=10;layout.title_font=lv::theme::font_body;
   layout.title_colour=0xfff4ba67U;
   layout.rule=false;
   layout.bar_inset=6;layout.bar_y=160;layout.action_w=100;layout.action_h=36;
   layout.body=true;layout.body_x=10;layout.body_y=40;layout.body_bottom=38;layout.body_scrollable=true;
   if(!form_.open(surface::print_card(screen),layout))return;
   screen_=screen;
   form_.actions({ActionBar::Action("dismiss","DISMISS")});
   if(!form_.action_button("dismiss")||!form_.add(FieldRow::paragraph("message","",0,0,218))){close();return;}
  }
  if(key==shown_)return;
  auto heading=std::string("Filament running out");
  const auto head=data.value("openace_print_notice_head","");
  if(head.size()==2&&head[0]=='h'&&head[1]>='0'&&head[1]<='3')
   heading+=" · "+head_label(head);
  form_.title(heading);
  form_.set_text("message",message);
  shown_=key;
 }
private:
 void close(){
  form_.close();
  screen_=nullptr;
  shown_.clear();
 }
 FormPage form_;
 bool home_=false;
 void*screen_=nullptr;
 std::string shown_,dismissed_;
};
}}
