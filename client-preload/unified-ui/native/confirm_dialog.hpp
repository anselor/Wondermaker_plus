// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_notice.hpp"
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
 };
 bool show(void*parent,const Options&options){
  Layout layout;
  layout.title=options.title;layout.body=options.body;
  layout.primary=options.primary.empty()?std::string("Confirm"):options.primary;
  layout.secondary=options.secondary;
  layout.centered=options.centered;layout.destructive=options.destructive;
  enabled_=true;
  return present(parent,layout);
 }
 void set_title(const std::string&text){if(stock_object_valid(title_))set_text(title_,text);}
 void set_body(const std::string&text){if(stock_object_valid(body_))set_text(body_,text);}
 // A disabled primary shows a muted caption and ignores presses.
 void set_primary_enabled(bool enabled){
  auto*button=primary_button();
  if(!stock_object_valid(button)||enabled==enabled_)return;
  enabled_=enabled;
  lv::enabled(button,enabled);
  lv::colour(stock_function<void*(*)(void*,int)>(lv_obj_get_child)(button,0),enabled?lv::theme::text:lv::theme::muted);
 }
private:
 bool enabled_=true;
 static void set_text(void*label,const std::string&text){
  const char*current=stock_function<const char*(*)(void*)>(lv_label_get_text)(label);
  if(!current||text!=current)lv::text(label,text);
 }
};
}}
