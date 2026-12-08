// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nozzle_scrub_view.hpp"
#include "nozzle_scrub_art.hpp"
#include "ui/figure.hpp"
#include "ui/page_shell.hpp"
#include "ui/option_row.hpp"
#include "ui/progress_panel.hpp"
#include <functional>
#include <string>
namespace wmp_ui { namespace native {
// The per-head rows of a ScrubView, display only, at the top of the panel's
// choices container, filled column by column in one or two 240 px columns
// (two fit the 483 px choices column of the tab pane): one 36 px row per head
// with "Head N" at x 0, the mark at x 88 and the centre span at x 120 of its
// column, all in MyriadPro_Regular_22. The
// client's fonts have no U+2713 or U+2717 glyph, so the check and the cross
// are drawn lines (Figure); the measuring mark is U+2026, which
// MyriadPro_Regular_22 has.
// GUI-thread only. Every widget is created by create(); update() only
// changes text, visibility and positions.
class StockScrubReadings {
 struct Row{void*name=nullptr,*span=nullptr,*measuring=nullptr,*check=nullptr,*cross=nullptr;};
 static constexpr int kRows=4,kNameX=0,kMarkX=88,kSpanX=120,kNameW=84,kSpanW=120,kMarkTop=2,kMarkSize=24,kMarkLine=4;
 static constexpr std::uint32_t kText=lv::theme::text,kPassed=0xff44cc66U,kFlagged=0xffff6666U,kMeasuring=lv::theme::accent;
 Figure figure_;Row rows_[kRows];std::vector<ScrubRow>rendered_;unsigned columns_=0;bool valid_=false;
 static void shown(void*p,bool show){lv::hidden(p,!show);}
 void*label(int x,int y,int w,std::uint32_t colour){return figure_.caption(x,y,w,MyriadPro_Regular_22_line_height,"",MyriadPro_Regular_22,colour);}
public:
 static constexpr int row_height=nozzle_scrub_row_height,column_width=240;
 StockScrubReadings()=default;
 StockScrubReadings(const StockScrubReadings&)=delete;
 StockScrubReadings&operator=(const StockScrubReadings&)=delete;
 // Widgets are deleted with parent; this only forgets them.
 void release(){figure_.forget();for(auto&r:rows_)r=Row();rendered_.clear();columns_=0;valid_=false;}
 // Row i of count rows in columns columns: column-major.
 void place(unsigned count,unsigned columns){
  const unsigned per_column=std::max(1U,unsigned((count+columns-1)/columns));
  stock_object_place(figure_.root(),0,0,int(columns)*column_width,std::max(1,nozzle_scrub_rows_height(count,columns)));
  for(unsigned i=0;i<unsigned(kRows);++i){
   const auto&r=rows_[i];const int x=int(i/per_column)*column_width,y=int(i%per_column)*row_height;
   stock_object_place(r.name,x+kNameX,y,kNameW,MyriadPro_Regular_22_line_height);stock_object_place(r.span,x+kSpanX,y,kSpanW,MyriadPro_Regular_22_line_height);
   stock_object_place(r.measuring,x+kMarkX,y,kSpanX-kMarkX,MyriadPro_Regular_22_line_height);
   for(auto*mark:{r.check,r.cross})stock_object_place(mark,x+kMarkX,y+kMarkTop,kMarkSize,kMarkSize);
  }
 }
 bool create(void*parent){
  release();if(!stock_object_valid(parent))return false;
  if(!figure_.open(parent,0,0,column_width,kRows*row_height))return false;
  shown(figure_.root(),false);
  // Within the 24 px mark box with the 4 px line width.
  static const Figure::Point check[]={{2,12},{9,19},{22,4}},cross[]={{4,4},{20,20},{12,12},{20,4},{4,20}};
  for(int i=0;i<kRows;++i){
   auto&r=rows_[i];const int y=i*row_height;
   r.name=label(kNameX,y,kNameW,kText);r.span=label(kSpanX,y,kSpanW,kText);
   r.measuring=label(kMarkX,y,kSpanX-kMarkX,kMeasuring);
   r.check=figure_.line(check,3,kMarkX,y+kMarkTop,kMarkSize,kMarkSize,kMarkLine,kPassed);
   r.cross=figure_.line(cross,5,kMarkX,y+kMarkTop,kMarkSize,kMarkSize,kMarkLine,kFlagged);
   if(!r.name||!r.span||!r.measuring||!r.check||!r.cross){release();return false;}
   lv::text(r.measuring,"\xe2\x80\xa6");
  }
  return true;
 }
 // Shows rows, up to four, in columns columns (1 or 2); an empty list hides them.
 void update(const std::vector<ScrubRow>&rows,unsigned columns=1){
  columns=columns==2?2:1;
  if(!stock_object_valid(figure_.root())||(valid_&&rows==rendered_&&columns==columns_))return;
  if(!valid_||columns!=columns_||rows.size()!=rendered_.size())place(unsigned(rows.size()),columns);
  shown(figure_.root(),!rows.empty());
  for(int i=0;i<kRows;++i){
   const auto&r=rows_[i];const bool used=unsigned(i)<rows.size();
   for(auto*p:{r.name,r.span})shown(p,used);
   const ScrubMark mark=used?rows[i].mark:ScrubMark::None;
   shown(r.measuring,mark==ScrubMark::Measuring);shown(r.check,mark==ScrubMark::Passed);shown(r.cross,mark==ScrubMark::Flagged);
   if(!used)continue;
   if(!valid_||unsigned(i)>=rendered_.size()||rendered_[i].name!=rows[i].name)lv::text(r.name,rows[i].name);
   if(!valid_||unsigned(i)>=rendered_.size()||rendered_[i].span!=rows[i].span)lv::text(r.span,rows[i].span);
  }
  rendered_=rows;columns_=columns;valid_=true;
 }
};
// Guided nozzle scrub screen, a Maintenance calibration in the tab pane of
// the page it is built on (in the setup guide, the guide's full frame).
// GUI-thread only. A PageShell (no title, rule or body) holds
// StockProgressPanel, which draws the title, the numbered steps, the
// heading, temperature, instruction and note of a ScrubView. This
// class adds the header actions (the shell's ActionBar: CONFIRM rightmost
// with CANCEL to its left, or in Recheck CLEAN AGAIN, SAVE ANYWAY and
// CANCEL; a second ActionBar: BACK in CONFIRM's slot), the two Prepare
// options and the per-head rows (StockScrubReadings), and reports taps; it
// sends nothing to the printer. In Recheck every action is in the header,
// so nothing to press lies in the body, which may scroll. The screen keeps
// itself the topmost child of its page, above stock and WM+ widgets the page
// adds after it.
// Every widget is created by created(); update() only changes text, colours,
// visibility and the option row width.
class StockNozzleScrub {
 // Header action: caption inside the 40 px bar; the 64 px hit area deliberately extends below the visible bar.
 static constexpr int kActionW=116,kActionH=64,kBarH=40,kRowH=104,kChoiceW=nozzle_scrub_choice_width;
 PageShell shell_;StockProgressPanel panel_;
 Figure illustration_;ActionBar back_bar_;StockOptionRow options_[2];StockScrubReadings readings_;
 ScrubView view_{};bool rendered_=false;
 static void shown(void*p,bool show){lv::hidden(p,!show);}
 bool tappable(void*p){return p&&lv::on_event<StockNozzleScrub,&StockNozzleScrub::pressed>(p,7,this);}
 void set_actions(bool cancel,bool confirm,bool enabled,bool back,bool recheck=false){
  // Recheck: each choice is a header action that selects it and confirms.
  // Other states keep a hidden third slot, so the bar never creates or
  // deletes a button when the state changes.
  if(recheck)shell_.actions({ActionBar::Action("clean","CLEAN AGAIN",enabled,confirm,kChoiceW),ActionBar::Action("save","SAVE ANYWAY",enabled,confirm,kChoiceW),
                             ActionBar::Action("cancel","CANCEL",true,cancel)});
  else shell_.actions({ActionBar::Action("confirm","CONFIRM",enabled,confirm),ActionBar::Action("cancel","CANCEL",true,cancel),ActionBar::Action("spare","",false,false)});
  back_bar_.set({ActionBar::Action("back","BACK",true,back)});
 }
 // What the panel and the actions show. Whole degrees are drawn, so a
 // temperature change below one degree is no change.
 static bool same(const ScrubView&a,const ScrubView&b){
  return a.state==b.state&&a.head==b.head&&a.heads==b.heads&&same_actions(a,b)&&a.heading==b.heading&&a.body==b.body&&a.note==b.note
   &&nozzle_scrub_degrees(a.actual)==nozzle_scrub_degrees(b.actual)&&nozzle_scrub_degrees(a.target)==nozzle_scrub_degrees(b.target)&&a.rows==b.rows;
 }
 static bool decisions(const ScrubView&v){return v.state==ScrubState::Prepare||v.state==ScrubState::Recheck;}
 static bool recheck(const ScrubView&v){return v.state==ScrubState::Recheck;}
 static bool same_options(const ScrubView&a,const ScrubView&b){
  for(unsigned i=0;i<2;++i)if(a.option_title[i]!=b.option_title[i]||a.option_detail[i]!=b.option_detail[i])return false;
  return a.first_selected==b.first_selected;
 }
 static bool same_actions(const ScrubView&a,const ScrubView&b){
  return decisions(a)==decisions(b)&&recheck(a)==recheck(b)&&(!decisions(a)||same_options(a,b))&&a.brush==b.brush&&a.confirm_visible==b.confirm_visible
   &&a.confirm_enabled==b.confirm_enabled&&a.cancel_visible==b.cancel_visible&&a.back_visible==b.back_visible;
 }
 void release(){illustration_.forget();back_bar_.forget();for(auto&o:options_)o=StockOptionRow();readings_.release();rendered_=false;}
 void close(){panel_.close();release();shell_.close();}
 void actions(){
  const auto&v=view_;
  set_actions(v.cancel_visible,v.confirm_visible,v.confirm_enabled,v.back_visible,recheck(v));
  // The option rows are Prepare's; Recheck's choices are header actions.
  // The panel sizes the choices container on update; the rows take its
  // full width.
  const bool options=v.state==ScrubState::Prepare;
  int width=0;
  if(options){auto*choices=panel_.choices_parent();
   stock_function<void(*)(void*)>(lv_obj_update_layout)(choices);width=stock_function<int(*)(void*)>(lv_obj_get_width)(choices);}
  for(unsigned i=0;i<2;++i){
   // The choices container holds the per-head rows outside Prepare.
   if(stock_object_valid(options_[i].object))shown(options_[i].object,options);
   if(options&&stock_object_valid(options_[i].object)){
    StockOptionRow::label(options_[i].title,v.option_title[i],MyriadPro_Regular_22);
    stock_function<void(*)(void*,int)>(lv_label_set_long_mode)(options_[i].title,1);
    StockOptionRow::label(options_[i].detail,v.option_detail[i],MyriadPro_Regular_22);
   }
   options_[i].select(v.first_selected==(i==0));
   if(width>=StockOptionRow::min_width)options_[i].layout(0,int(i)*(kRowH+StockOptionRow::gap),width,kRowH);
  }
 }
public:
 std::function<void()> on_confirm,on_cancel,on_back;
 std::function<void(bool first)> on_select; // The first or the second option row.
 StockNozzleScrub()=default;
 StockNozzleScrub(const StockNozzleScrub&)=delete;
 StockNozzleScrub&operator=(const StockNozzleScrub&)=delete;
 bool visible()const{
  return lv::on_active_screen(shell_.root(),20);
 }
 // Builds the screen in the tab pane of page, a stock page; setup: page is
 // the setup guide's full-screen frame, which has no tabs, and the screen
 // covers it. nullptr dismisses it.
 void created(void*page,bool setup=false){
  close();if(!stock_object_valid(page))return;
  PageShell::Layout layout;
  layout.title=layout.rule=layout.body=false;
  layout.bar_right=0;layout.bar_y=0;layout.bar_width=kActionW;layout.bar_height=kActionH;layout.bar_caption_height=kBarH;
  if(!shell_.open(setup?surface::full_screen(page):surface::tab_pane(page),layout))return;
  auto*root=shell_.root();const int w=shell_.width(),h=shell_.height();
  if(!lv::on_event<StockNozzleScrub,&StockNozzleScrub::deleted>(root,lv::event_delete,this)){close();return;}
  shown(root,false);
  if(!panel_.attach(root,0,0,w,h)){close();return;}
  // After the panel, so the actions lie above its title row.
  back_bar_.attach(root,w,0,kActionW,kActionH,kBarH);
  shell_.pressed=back_bar_.pressed=[this](const std::string&id){action(id);};
  set_actions(true,true,true,true);
  const bool actions=shell_.action("cancel")&&shell_.action("confirm")&&back_bar_.button("back");
  auto*choices=panel_.choices_parent();
  if(choices){
   options_[0]=StockOptionRow::create(choices,"Wire brush","Scrub each heated nozzle by hand. Have a wire brush ready.",0,0,400,kRowH);
   options_[1]=StockOptionRow::create(choices,"Printed blob","Every head must be loaded with filament.",0,kRowH+StockOptionRow::gap,400,kRowH);
   if(illustration_.open(choices,0,0,nozzle_scrub_art_width,nozzle_scrub_art_height)){
    if(illustration_.image(&nozzle_scrub_art,0,0,nozzle_scrub_art_width,nozzle_scrub_art_height))shown(illustration_.root(),false);
    else{lv::fn<void(*)(void*)>(lv_obj_del)(illustration_.root());illustration_.forget();}
   }
  }
  if(!actions||!tappable(options_[0].object)||!tappable(options_[1].object)||!readings_.create(choices))close();
 }
 // No widget work when the view is unchanged.
 void update(const ScrubView&view){
  if(!shell_.active()||!panel_.attached()){close();return;}
  raise();
  if(rendered_&&same(view,view_))return;
  const bool redraw=!rendered_||!same_actions(view,view_);
  view_=view;
  auto panel_view=nozzle_scrub_panel_view(view);
  const bool illustrate=illustration_.active()&&view.state==ScrubState::Scrub&&view.brush;
  if(illustrate){
   panel_view["decisions"]=true;
   panel_view["choices_height"]=nozzle_scrub_art_height;
  }
  panel_.update(panel_view);
  if(illustration_.active())shown(illustration_.root(),illustrate);
  if(redraw)actions();
  readings_.update(view.rows,nozzle_scrub_row_columns(view));
  if(!rendered_)shown(shell_.root(),true);
  rendered_=true;
 }
private:
 // The root as the last (topmost) child of its parent.
 void raise(){
  auto*root=shell_.root();auto*parent=stock_function<void*(*)(void*)>(lv_obj_get_parent)(root);if(!stock_object_valid(parent))return;
  const int count=int(stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt)(parent));
  if(count>1&&stock_function<void*(*)(void*,int)>(lv_obj_get_child)(parent,count-1)!=root)stock_function<void(*)(void*,int)>(lv_obj_move_to_index)(root,count-1);
 }
 void deleted(void*e){
  auto*o=this;
  if(o&&lv::event_target(e)==o->shell_.root())o->release();
 }
 void action(const std::string&id){
  if(!rendered_||!visible())return;
  const auto&v=view_;
  if(id=="confirm"&&v.confirm_visible&&v.confirm_enabled&&on_confirm)on_confirm();
  else if((id=="clean"||id=="save")&&recheck(v)&&v.confirm_visible&&v.confirm_enabled){
   if(on_select)on_select(id=="clean");
   if(on_confirm)on_confirm();
  }
  else if(id=="cancel"&&v.cancel_visible&&on_cancel)on_cancel();
  else if(id=="back"&&v.back_visible&&on_back)on_back();
 }
 // The Prepare option rows.
 void pressed(void*e){
  auto*o=this;
  if(!o||!o->rendered_||!o->visible())return;
  auto*target=stock_function<void*(*)(void*)>(lv_event_get_target)(e);const auto&v=o->view_;
  if(v.state==ScrubState::Prepare&&o->on_select)for(unsigned i=0;i<2;++i)if(target==o->options_[i].object)o->on_select(i==0);
 }
};
}}
