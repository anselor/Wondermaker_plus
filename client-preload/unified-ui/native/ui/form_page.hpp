// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// FormPage and FieldRow (phase 6 stage 3).
//
// FormPage: a full page for editing a few values: a title, an optional rule,
// header actions (BACK, NEXT, SAVE, ...) on an ActionBar, rows of fields and
// a notice line for the reason an action is unavailable or an outcome.
// Field kinds:
//   note     - a label; a paragraph is a note of fixed width whose text
//              wraps and whose height follows the text
//   dropdown - a stock dropdown; a committed choice calls changed(id)
//   value    - a button showing a value; a tap calls field(id), and the owner
//              opens its keypad or keyboard and writes the result back
//   swatch   - a coloured button, optionally captioned; a tap calls field(id)
//   option   - a full-row StockOptionRow; a tap calls field(id)
// Dropdown and value fields take a caption label to their left and take part
// in dirty tracking: dirty() is true while any of them differs from its
// baseline (the value it was added with, or the one set by baseline()).
// Taps count only on a usable control while the page is shown.
#include "procedure_view.hpp"
#include "option_row.hpp"
#include "surface.hpp"
#include <functional>
#include <string>
#include <vector>
namespace wmp_ui { namespace native {

struct FieldRow {
 enum class Kind{note,dropdown,value,swatch,option};
 Kind kind=Kind::note;
 std::string id,text,detail;   // text: note text, dropdown options, value or swatch caption, option title
 std::string label;int label_x=0,label_y=0,label_w=0,label_h=0;
 int x=0,y=0,w=0,h=0;
 unsigned selected=0;
 std::uintptr_t font=lv::theme::font_body;
 std::uint32_t colour=0,border_colour=0;int border=0,radius=-1;
 std::uint32_t text_rgb=0;bool wrap=false; // note: text colour (0: theme text); wrap: width only, height follows the text
 static FieldRow note(const std::string&id,const std::string&text,int x,int y,int w,int h,std::uintptr_t font=lv::theme::font_body){
  FieldRow r=make(Kind::note,id,x,y,w,h);r.text=text;r.font=font;return r;
 }
 static FieldRow paragraph(const std::string&id,const std::string&text,int x,int y,int w,std::uintptr_t font=lv::theme::font_body){
  FieldRow r=note(id,text,x,y,w,0,font);r.wrap=true;return r;
 }
 static FieldRow dropdown(const std::string&id,const std::string&options,unsigned selected,int x,int y,int w,int h=48){
  FieldRow r=make(Kind::dropdown,id,x,y,w,h);r.text=options;r.selected=selected;return r;
 }
 static FieldRow value(const std::string&id,const std::string&value,int x,int y,int w,int h=48){
  FieldRow r=make(Kind::value,id,x,y,w,h);r.text=value;return r;
 }
 static FieldRow swatch(const std::string&id,std::uint32_t colour,int x,int y,int w,int h){
  FieldRow r=make(Kind::swatch,id,x,y,w,h);r.colour=colour;return r;
 }
 static FieldRow option(const std::string&id,const std::string&title,const std::string&detail,int x,int y,int w,int h=StockOptionRow::min_height){
  FieldRow r=make(Kind::option,id,x,y,w,h);r.text=title;r.detail=detail;return r;
 }
 // A caption to the left of a dropdown or value field.
 FieldRow&labelled(const std::string&caption,int lx,int ly,int lw,int lh){label=caption;label_x=lx;label_y=ly;label_w=lw;label_h=lh;return *this;}
 // Swatch border (width 0: none) and corner radius (-1: square).
 FieldRow&bordered(int width,std::uint32_t rgb,int corner=-1){border=width;border_colour=rgb;radius=corner;return *this;}
 // Note text colour.
 FieldRow&text_colour(std::uint32_t rgb){text_rgb=rgb;return *this;}
 // Note wrapped to its width; its height follows the text (h is ignored).
 FieldRow&wrapping(){wrap=true;return *this;}
 // Swatch caption, centred in the bar font.
 FieldRow&captioned(const std::string&caption){text=caption;return *this;}
private:
 static FieldRow make(Kind kind,const std::string&id,int x,int y,int w,int h){FieldRow r;r.kind=kind;r.id=id;r.x=x;r.y=y;r.w=w;r.h=h;return r;}
};

// Page geometry. Defaults are the nozzle editor's.
struct FormLayout {
 std::uint32_t background=lv::theme::panel;
 std::uintptr_t style=0;                 // stock style added before the backdrop
 int title_x=20,title_y=10,title_reserve=256,title_h=32; // title width: w-title_x-title_reserve
 // The page title font of every page with header actions (PageShell's);
 // header action captions take the ActionBar default (font_action).
 std::uintptr_t title_font=lv::theme::font_title;
 bool rule=true;int rule_x=20,rule_y=44;std::uint32_t rule_colour=0xff55575aU; // width: w-2*rule_x
 int bar_inset=20,bar_y=8,action_w=104,action_h=34,action_gap=16,action_caption_h=0; // right edge: w-bar_inset
 int notice_x=20,notice_y=0,notice_h=0;   // notice_h 0: no notice line; width: w-2*notice_x
 bool body=false;int body_x=8,body_y=40,body_bottom=8,body_scroll=12; // rows in a body below the header
 bool top_layers=false;                   // also usable on the top and system layers
 int rule_w=0;                            // 0: w-2*rule_x
 bool opaque=true;                        // background drawn; otherwise transparent over the parent
 bool title=true;std::uint32_t title_colour=lv::theme::text;
 bool body_scrollable=false;              // the body scrolls (body_scroll is its direction)
};

class FormPage {
public:
 std::function<void(const std::string&)> action;  // header action id
 std::function<void(const std::string&)> field;   // value, swatch or option id
 std::function<void(const std::string&)> changed; // dropdown id, after a committed choice
 std::function<void()> deleted;                   // the page was deleted by its parent
 bool active()const{return lv::valid(root_);}
 void*root()const{return root_;}
 void*rows_parent()const{return body_?body_:root_;}
 void*title_label()const{return title_;}
 void*rule()const{return rule_;}
 // The header bar, for its caption style.
 ActionBar&action_bar(){return bar_;}
 bool open(void*parent,int x,int y,int w,int h,const FormLayout&layout){
  close();if(!lv::valid(parent))return false;layout_=layout;
  root_=lv::fn<void*(*)(void*)>(lv_obj_create)(parent);if(!root_)return false;
  if(!lv::on_event<FormPage,&FormPage::root_deleted>(root_,lv::event_delete,this)){close();return false;}
  if(layout.style)lv::add_style(root_,layout.style);
  stock_dialog_backdrop(root_);lv::place(root_,x,y,w,h);if(layout.opaque)lv::background(root_,layout.background);
  if(layout.title){
   title_=lv::fn<void*(*)(void*)>(lv_label_create)(root_);if(!title_){close();return false;}
   lv::place(title_,layout.title_x,layout.title_y,w-layout.title_x-layout.title_reserve,layout.title_h);lv::style_label(title_,layout.title_font,layout.title_colour);
  }
  if(layout.rule){
   rule_=lv::fn<void*(*)(void*)>(lv_obj_create)(root_);if(!rule_){close();return false;}
   stock_dialog_backdrop(rule_);lv::place(rule_,layout.rule_x,layout.rule_y,layout.rule_w>0?layout.rule_w:w-2*layout.rule_x,1);lv::background(rule_,layout.rule_colour);
  }
  if(layout.body){
   body_=lv::fn<void*(*)(void*)>(lv_obj_create)(root_);if(!body_){close();return false;}
   stock_dialog_backdrop(body_);lv::place(body_,layout.body_x,layout.body_y,w-2*layout.body_x,h-layout.body_y-layout.body_bottom);
   if(layout.body_scrollable)lv::fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(body_,16); // SCROLLABLE
   lv::fn<void(*)(void*,int)>(lv_obj_set_scroll_dir)(body_,layout.body_scroll);
  }
  if(layout.notice_h>0){
   notice_=lv::fn<void*(*)(void*)>(lv_label_create)(root_);if(!notice_){close();return false;}
   lv::place(notice_,layout.notice_x,layout.notice_y,w-2*layout.notice_x,layout.notice_h);lv::caption(notice_,"");
  }
  bar_.attach(root_,w-layout.bar_inset,layout.bar_y,layout.action_w,layout.action_h,layout.action_gap,layout.action_caption_h);
  bar_.pressed=[this](const std::string&id){if(shown(root_)&&action)action(id);};
  return true;
 }
 // On a surface (surface::tab_pane or surface::full_screen).
 bool open(const surface::Area&area,const FormLayout&layout){
  if(!area.valid()){close();return false;}
  return open(area.parent,area.x,area.y,area.w,area.h,layout);
 }
 void close(){auto*p=root_;forget();if(lv::valid(p))lv::fn<void(*)(void*)>(lv_obj_del)(p);}
 void title(const std::string&text){if(lv::valid(title_))lv::text(title_,text);}
 void notice(const std::string&text){if(lv::valid(notice_))lv::text(notice_,text);}
 // Header actions, rightmost first.
 void actions(const std::vector<ActionBar::Action>&list){if(active())bar_.set(list);}
 void*action_button(const std::string&id)const{return bar_.button(id);}

 // Adds a row; returns its control, or null when allocation or binding fails.
 void*add(const FieldRow&spec){
  if(!active())return nullptr;
  auto*parent=rows_parent();Row row;row.spec=spec;
  if(!spec.label.empty()&&(spec.kind==FieldRow::Kind::dropdown||spec.kind==FieldRow::Kind::value)){
   row.label=lv::fn<void*(*)(void*)>(lv_label_create)(parent);if(!row.label)return nullptr;
   lv::place(row.label,spec.label_x,spec.label_y,spec.label_w,spec.label_h);lv::caption(row.label,spec.label);
  }
  row.control=create(parent,spec);
  if(!row.control||!bind(row.control,spec.kind)){remove_objects(row);return nullptr;}
  if(spec.kind==FieldRow::Kind::dropdown){row.baseline=std::to_string(spec.selected);if(!fields_enabled_)lv::enabled(row.control,false);}
  else if(spec.kind==FieldRow::Kind::value){row.baseline=spec.text;if(!fields_enabled_)lv::enabled(row.control,false);}
  rows_.push_back(row);return row.control;
 }
 void*control(const std::string&id)const{for(const auto&r:rows_)if(r.spec.id==id)return r.control;return nullptr;}
 bool has(const std::string&id)const{return control(id)!=nullptr;}
 void remove(const std::string&id){
  for(auto it=rows_.begin();it!=rows_.end();++it)if(it->spec.id==id){auto row=*it;rows_.erase(it);if(armed_==row.control)armed_=nullptr;remove_objects(row);return;}
 }
 // Removes every row (and anything else in the body).
 void clear_rows(){
  armed_=nullptr;auto rows=rows_;rows_.clear();
  if(body_&&lv::valid(body_))lv::fn<void(*)(void*)>(lv_obj_clean)(body_);
  else for(auto&r:rows)remove_objects(r);
 }
 // Note text, value caption or swatch caption.
 void set_text(const std::string&id,const std::string&text){
  for(auto&r:rows_)if(r.spec.id==id&&lv::valid(r.control)){
   r.spec.text=text;
   if(r.spec.kind==FieldRow::Kind::note)lv::text(r.control,text);
   else if(r.spec.kind==FieldRow::Kind::value||r.spec.kind==FieldRow::Kind::swatch)button_caption(r.control,text,r.spec.kind==FieldRow::Kind::value?MyriadPro_Regular_20:lv::theme::font_action);
   return;
  }
 }
 // Dropdown selection (0 when absent).
 unsigned selected(const std::string&id)const{auto*c=control(id);return lv::valid(c)?lv::fn<unsigned(*)(void*)>(lv_dropdown_get_selected)(c):0;}
 void select(const std::string&id,unsigned index){auto*c=control(id);if(lv::valid(c))lv::fn<void(*)(void*,unsigned)>(lv_dropdown_set_selected)(c,index);}
 std::string value(const std::string&id)const{for(const auto&r:rows_)if(r.spec.id==id)return current(r);return "";}
 // The value a dropdown (selected index as text) or value field is compared with.
 void baseline(const std::string&id,const std::string&value){for(auto&r:rows_)if(r.spec.id==id)r.baseline=value;}
 bool dirty()const{for(const auto&r:rows_)if((r.spec.kind==FieldRow::Kind::dropdown||r.spec.kind==FieldRow::Kind::value)&&current(r)!=r.baseline)return true;return false;}
 // Dropdown and value fields accept input only while enabled.
 void enable_fields(bool enable){
  fields_enabled_=enable;
  for(auto&r:rows_)if((r.spec.kind==FieldRow::Kind::dropdown||r.spec.kind==FieldRow::Kind::value)&&lv::valid(r.control))lv::enabled(r.control,enable);
 }
 // LVGL may create a dropdown's list after the open event returns.
 void style_open_lists(){for(auto&r:rows_)if(r.spec.kind==FieldRow::Kind::dropdown&&lv::valid(r.control)&&lv::fn<bool(*)(void*)>(lv_dropdown_is_open)(r.control))list_style(r.control);}
private:
 struct Row{FieldRow spec;void*control=nullptr,*label=nullptr;std::string baseline;};
 void*root_=nullptr,*title_=nullptr,*rule_=nullptr,*notice_=nullptr,*body_=nullptr,*armed_=nullptr;
 FormLayout layout_;ActionBar bar_;std::vector<Row> rows_;bool fields_enabled_=true;
 void forget(){root_=title_=rule_=notice_=body_=armed_=nullptr;rows_.clear();bar_.clear();fields_enabled_=true;}
 std::string current(const Row&r)const{
  if(r.spec.kind==FieldRow::Kind::dropdown)return lv::valid(r.control)?std::to_string(lv::fn<unsigned(*)(void*)>(lv_dropdown_get_selected)(r.control)):"";
  return r.spec.text;
 }
 static void remove_objects(const Row&r){for(auto*p:{r.control,r.label})if(lv::valid(p))lv::fn<void(*)(void*)>(lv_obj_del)(p);}
 static void button_caption(void*button,const std::string&text,std::uintptr_t font){
  auto*caption=lv::fn<void*(*)(void*,int)>(lv_obj_get_child)(button,0);if(!caption)return;
  lv::caption(caption,text,font);center_button_caption(button,caption,text);
 }
 static void*create(void*parent,const FieldRow&s){
  void*p=nullptr;
  switch(s.kind){
   case FieldRow::Kind::note:
    p=lv::fn<void*(*)(void*)>(lv_label_create)(parent);if(!p)return nullptr;
    if(s.wrap){
     lv::fn<void(*)(void*,int,int)>(lv_obj_set_pos)(p,s.x,s.y);lv::fn<void(*)(void*,int)>(lv_obj_set_width)(p,s.w);
     lv::fn<void(*)(void*,int)>(lv_label_set_long_mode)(p,0); // LV_LABEL_LONG_WRAP
    }else lv::place(p,s.x,s.y,s.w,s.h);
    lv::caption(p,s.text,s.font,s.text_rgb?s.text_rgb:lv::theme::text);return p;
   case FieldRow::Kind::dropdown:
    p=lv::fn<void*(*)(void*)>(lv_dropdown_create)(parent);if(!p)return nullptr;
    lv::place(p,s.x,s.y,s.w,s.h);lv::add_style(p,0x463c8e8);
    lv::fn<void(*)(void*,const char*)>(lv_dropdown_set_options)(p,s.text.c_str());
    lv::font(p,MyriadPro_Regular_20);lv::fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(p,reinterpret_cast<void*>(lv_font_montserrat_14),0x20000);
    lv::style_value(p,lv_obj_set_style_pad_top,10);lv::colour(p,lv::theme::text);
    lv::fn<void(*)(void*,unsigned)>(lv_dropdown_set_selected)(p,s.selected);
    return p;
   case FieldRow::Kind::value:case FieldRow::Kind::swatch:{
    p=lv::fn<void*(*)(void*)>(lv_btn_create)(parent);if(!p)return nullptr;
    if(s.kind==FieldRow::Kind::value)lv::add_style(p,0x463c8e8);
    else{
     stock_dialog_backdrop(p);
    }
    lv::place(p,s.x,s.y,s.w,s.h);
    if(s.kind==FieldRow::Kind::swatch){
     lv::background(p,s.colour);
     if(s.radius>=0)lv::style_value(p,lv_obj_set_style_radius,s.radius);
     lv::style_value(p,lv_obj_set_style_border_width,s.border);
     lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_border_color)(p,s.border_colour,0);
    }
    if(s.kind==FieldRow::Kind::value||!s.text.empty()){
     auto*caption=lv::fn<void*(*)(void*)>(lv_label_create)(p);if(!caption){lv::fn<void(*)(void*)>(lv_obj_del)(p);return nullptr;}
     lv::colour(caption,lv::theme::text);
     button_caption(p,s.text,s.kind==FieldRow::Kind::value?MyriadPro_Regular_20:lv::theme::font_action);
    }
    return p;
   }
   case FieldRow::Kind::option:{
    const auto row=StockOptionRow::create(parent,s.text,s.detail,s.x,s.y,s.w,s.h,false);return row.object;
   }
  }
  return nullptr;
 }
 bool bind(void*control,FieldRow::Kind kind){
  switch(kind){
   case FieldRow::Kind::note:return true;
   case FieldRow::Kind::dropdown:return lv::on_event<FormPage,&FormPage::row_event>(control,31,this)&&lv::on_event<FormPage,&FormPage::row_event>(control,28,this);
   default:return lv::on_event<FormPage,&FormPage::row_event>(control,lv::event_clicked,this);
  }
 }
 bool shown(void*target)const{
  if(!lv::shown_under(target,root_))return false;
  return layout_.top_layers?lv::on_screen(root_):lv::on_active_screen(root_);
 }
 static void list_style(void*dropdown){
  auto*l=lv::fn<void*(*)(void*)>(lv_dropdown_get_list)(dropdown);if(!l)return;
  lv::font(l,lv::theme::font_body);
  for(unsigned part:{0U,0x40000U,0x40001U,0x40020U,0x40021U}){
   lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(l,lv::theme::text,part);
   lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(l,part?0xffbf4900U:lv::theme::panel,part);
   lv::fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(l,255,part);
  }
 }
 void root_deleted(void*event){if(lv::event_target(event)==root_){forget();if(deleted)deleted();}}
 void row_event(void*event){
  auto*target=lv::event_target(event);const int code=lv::event_code(event);
  const Row*row=nullptr;for(const auto&r:rows_)if(r.control==target)row=&r;
  if(!row||!shown(target))return;
  const auto id=row->spec.id;
  if(code==31){if(!fields_enabled_)return;armed_=target;list_style(target);return;}
  if(code==28){if(target!=armed_)return;armed_=nullptr;if(changed)changed(id);return;}
  if(code!=lv::event_clicked)return;
  if(lv::fn<bool(*)(void*,unsigned)>(lv_obj_has_state)(target,lv::state_disabled))return;
  if(field)field(id);
 }
};
}}
