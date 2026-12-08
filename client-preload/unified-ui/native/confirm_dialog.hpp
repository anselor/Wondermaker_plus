// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui/notice.hpp"
namespace wmp_ui { namespace native {
// A confirmation pop-up: optional title, body text, a primary action that
// fires `confirmed` and a secondary action that fires `dismissed`. Either
// press closes the dialog first; closing never fires `confirmed`.
// Layouts: centred (side-by-side 135 x 46 actions on a dark card) or compact
// (two half-width 56 px actions at the bottom of a scrolling body).
class ConfirmDialog : public StockNotice {
public:
 struct Options{
  std::string title,body;
  std::string primary="Confirm";
  std::string secondary;      // empty: "Cancel" centred, "CANCEL" compact
  bool centered=true;
  bool destructive=false;     // primary drawn in the stop/remove red
  std::string middle;         // compact only: a third action between them
 };
 // Over the parent's content area.
 bool show(void*parent,const Options&options){enabled_=middle_enabled_=true;return present(parent,layout(options));}
 // On a surface (surface::tab_pane or surface::full_screen).
 bool show(const surface::Area&area,const Options&options){enabled_=middle_enabled_=true;return present(area,layout(options));}
 void set_title(const std::string&text){if(stock_object_valid(title_))set_text(title_,text);}
 void set_body(const std::string&text){if(stock_object_valid(body_))set_text(body_,text);}
 // A hidden primary leaves its place empty and ignores presses.
 void set_primary_shown(bool shown){
  auto*button=primary_button();
  if(stock_object_valid(button)&&lv::has_hidden_flag(button)==shown)lv::hidden(button,!shown);
 }
 bool primary_shown()const{auto*button=primary_button();return stock_object_valid(button)&&!lv::has_hidden_flag(button);}
 // The middle action, when present: a disabled one shows a muted caption.
 void set_middle_enabled(bool enabled){
  auto*button=middle_button();
  if(!stock_object_valid(button)||enabled==middle_enabled_)return;
  middle_enabled_=enabled;
  lv::enabled(button,enabled);
  lv::colour(stock_function<void*(*)(void*,int)>(lv_obj_get_child)(button,0),enabled?lv::theme::text:lv::theme::muted);
 }
 // A disabled primary shows a muted caption and ignores presses.
 void set_primary_enabled(bool enabled){
  auto*button=primary_button();
  if(!stock_object_valid(button)||enabled==enabled_)return;
  enabled_=enabled;
  lv::enabled(button,enabled);
  lv::colour(stock_function<void*(*)(void*,int)>(lv_obj_get_child)(button,0),enabled?lv::theme::text:lv::theme::muted);
 }
private:
 static Layout layout(const Options&options){
  Layout layout;
  layout.title=options.title;layout.body=options.body;
  layout.primary=options.primary.empty()?std::string("Confirm"):options.primary;
  layout.secondary=options.secondary;layout.middle=options.middle;
  layout.centered=options.centered;layout.destructive=options.destructive;
  return layout;
 }
 bool enabled_=true,middle_enabled_=true;
 static void set_text(void*label,const std::string&text){
  const char*current=stock_function<const char*(*)(void*)>(lv_label_get_text)(label);
  if(!current||text!=current)lv::text(label,text);
 }
};
}}
