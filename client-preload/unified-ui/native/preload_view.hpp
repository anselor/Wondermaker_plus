// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Auto-preload view in the Settings > Filament tab pane.
//
// Pages: one per held head in head-number order, drawn by the filament
// editor (StockAceFilaments with a PreloadPage). The current page is kept by
// head id, so heads added or removed elsewhere never move the person.
// Progress: one ProcedureView with a row per head in load-queue order. All
// loaded closes silently; a failed or stopped load shows one line per head
// until DONE, then the heads still held get their pages back.
// The flow sends nothing itself: send and stop are the runtime's.
#include "preload_status.hpp"
#include "ui/procedure_view.hpp"
#include "ui/surface.hpp"
#include <map>
#include <set>
namespace wmp_ui { namespace native {

class PreloadFlow {
public:
 enum class Mode{closed,pages,progress,result};
 // STOP of the head loading now: operation is openACE's id when known;
 // now is the held stop (STOP NOW).
 std::function<bool(const std::string&head,const std::string&operation,bool now,bool openace)> stop;

 PreloadFlow(){
  view_.stop=[this](bool now){press_stop(now);};
  view_.acknowledged=[this]{result_pending_=false;mode_=status_.pages().empty()?Mode::closed:Mode::pages;
   if(mode_==Mode::pages&&!status_.held(current_))current_=status_.pages().front();};
 }
 PreloadFlow(const PreloadFlow&)=delete;PreloadFlow&operator=(const PreloadFlow&)=delete;

 Mode mode()const{return mode_;}
 bool open()const{return mode_!=Mode::closed;}
 bool progress_shown()const{return view_.active();}
 const PreloadStatus&status()const{return status_;}
 const std::string&current()const{return current_;}
 bool loading()const{return tracking_;}
 bool result_pending()const{return result_pending_;}
 // A notice for the Filament overview after the last page closed, once.
 std::string take_notice(){std::string out;out.swap(notice_);return out;}

 // A fresh status publication. Returns the heads newly held since the last.
 // Observations so far, and whether a status copy is held (tests, WM-76).
 unsigned observed()const{return observed_;}
 bool holds_status()const{return !data_.empty();}
 std::vector<std::string> observe(const Json&data){
  ++observed_;
  // The status copy feeds a load's progress, result and Stop only: copied
  // while one is under way or a page is open, before follow_load uses it.
  const bool needed=tracking_||result_pending_||open();
  if(needed)data_=data;
  auto s=preload_status(data);
  std::vector<std::string> fresh;
  if(!s.on){
   const bool was=status_.on;status_=s;held_.clear();releasing_.clear();tracking_=seen_running_=result_pending_=false;
   data_=Json::object();
   if(was&&open())close();
   return fresh;
  }
  for(const auto&id:s.pages())if(!held_.count(id))fresh.push_back(id);
  held_.clear();for(const auto&id:s.pages())held_.insert(id);
  for(auto it=releasing_.begin();it!=releasing_.end();)it=s.state(it->first)!=it->second?releasing_.erase(it):std::next(it);
  const auto previous=status_.current;
  status_=std::move(s);
  follow_load(previous);
  if(mode_==Mode::pages)keep_page();
  if(tracking_||result_pending_||open()){if(!needed)data_=data;}else data_=Json::object();
  return fresh;
 }

 // Open on a head's page, or on the load when one is out. Empty head: the
 // current page, else the first.
 bool open_at(const std::string&head){
  if(!status_.on)return false;
  if(tracking_){mode_=Mode::progress;return true;}
  if(result_pending_){mode_=Mode::result;return true;}
  const auto pages=status_.pages();if(pages.empty())return false;
  if(status_.held(head))current_=head;
  else if(!status_.held(current_))current_=pages.front();
  mode_=Mode::pages;refusal_.clear();return true;
 }
 // Leaving the tab: the pages close; a load keeps running and reporting.
 void close(){mode_=Mode::closed;view_.close();refusal_.clear();}

 PreloadPage page()const{
  PreloadPage p;
  const auto pages=status_.pages();
  const auto at=std::find(pages.begin(),pages.end(),current_);
  if(mode_!=Mode::pages||at==pages.end())return p;
  const auto index=unsigned(at-pages.begin()),count=unsigned(pages.size());
  const auto label=head_label(current_);
  p.on=true;p.head=current_;p.single=count==1;p.first=index==0;p.last=index+1==count;
  p.title=label+" \xc2\xb7 "+(p.single?std::string("Load filament"):std::to_string(index+1)+" of "+std::to_string(count));
  p.retry=status_.state(current_)=="failed";
  p.releasing=releasing_.count(current_)>0;
  const auto*row=status_.find(current_);p.fed=row&&row->fed;
  p.notice="Filament held in "+label+".";
  const auto error=status_.error(current_);
  if(!error.empty())p.notice+="\n"+error;
  if(!refusal_.empty())p.notice+="\n"+refusal_;
  return p;
 }
 // NEXT or PREVIOUS once the page is saved.
 bool move(const std::string&action){
  const auto pages=status_.pages();
  const auto at=std::find(pages.begin(),pages.end(),current_);
  if(mode_!=Mode::pages||at==pages.end())return false;
  if(action=="next"&&at+1!=pages.end())current_=*(at+1);
  else if(action=="previous"&&at!=pages.begin())current_=*(at-1);
  else return false;
  refusal_.clear();return true;
 }
 // The heads LOAD sends from the current page: a failed head's own page
 // retries that head; the last page loads every head on the pages.
 std::vector<std::string> load_heads()const{
  const auto p=page();if(!p.on)return {};
  if(p.retry&&!p.last)return {current_};
  return status_.pages();
 }
 void releasing(const std::string&head){releasing_[head]=status_.state(head);refusal_.clear();}
 void load_sent(const std::vector<std::string>&heads){
  tracking_=true;seen_running_=false;sent_revision_=status_.revision;sent_heads_=heads;
  stop_sent_=held_sent_=stop_wanted_=false;result_pending_=false;mode_=Mode::progress;refusal_.clear();
 }
 // A command Klipper refused, as written: kind "load" or "release:<head>".
 void refused(const std::string&kind,const std::string&message){
  if(kind=="load"&&tracking_&&!seen_running_){tracking_=false;if(mode_==Mode::progress){view_.close();mode_=Mode::pages;keep_page();}}
  if(kind.compare(0,8,"release:")==0)releasing_.erase(kind.substr(8));
  refusal_=message;
 }

 // Draws the progress or result on area (surface::tab_pane of the Filament
 // content); any other mode, or no area, closes it.
 void render(const surface::Area&area){
  if((mode_!=Mode::progress&&mode_!=Mode::result)||!area.valid()){view_.close();return;}
  if(!view_.active()&&!view_.open(area))return;
  view_.update(procedure());
 }
 Procedure procedure()const{
  Procedure p;
  const auto&heads=sent_heads_.empty()?status_.queue:sent_heads_;
  p.title=preload_load_title(status_.queue.empty()?heads:status_.queue);
  p.running_key="preload";p.running_label=p.title;p.running_icon="filament";p.acknowledge="DONE";
  if(mode_==Mode::result||(!tracking_&&result_pending_)){
   p.title=p.running_label="Load "+preload_heads_text(status_.queue.empty()?heads:status_.queue);
   p.state=ProcedureState::failed;p.message=result_text_;return p;
  }
  if(!tracking_){p.state=ProcedureState::done;return p;}
  p.view=preload_progress_view(data_,status_,heads);
  const auto step=preload_step(data_,status_,status_.current);
  p.stoppable=seen_running_;
  p.state=step.held&&!held_sent_?ProcedureState::held:
   stop_sent_||held_sent_||stop_wanted_?ProcedureState::stopping:ProcedureState::running;
  if(p.state==ProcedureState::held)p.view["instruction"]=openace_held_stop_text(step.step);
  else if(p.state==ProcedureState::stopping)p.view["instruction"]="Stopping...";
  return p;
 }
 // RunningNow: the load while it runs, its failure until seen, and the
 // held heads while nothing loads them.
 void report(RunningNow&r)const{
  if(!status_.on)return;
  const auto p=procedure();
  if(tracking_)r.running("preload",p.title,"filament");
  else if(result_pending_)r.failed("preload",p.title,"filament",view_.active()&&mode_==Mode::result);
  const auto pages=status_.pages();
  if(pages.empty())return;
  if(tracking_)r.covered("preload-heads");
  else r.attention("preload-heads","Filament in "+preload_heads_text(pages),"filament");
 }
 // Changes when what report() says changes.
 std::string signature()const{
  return std::to_string(int(mode_))+(tracking_?"t":"")+(result_pending_?"r":"")+(view_.active()?"v":"")+preload_heads_text(status_.pages());
 }
 void*action(const std::string&id)const{return view_.action(id);}

private:
 PreloadStatus status_;Json data_=Json::object();unsigned observed_=0;
 Mode mode_=Mode::closed;std::string current_,refusal_,notice_,result_text_;
 std::set<std::string> held_;std::map<std::string,std::string> releasing_;
 bool tracking_=false,seen_running_=false,result_pending_=false,stop_sent_=false,held_sent_=false,stop_wanted_=false;
 long long sent_revision_=-1;std::vector<std::string> sent_heads_;
 ProcedureView view_;

 void follow_load(const std::string&previous){
  if(status_.running()){
   if(!tracking_){tracking_=true;sent_heads_=status_.queue;stop_sent_=held_sent_=stop_wanted_=false;result_pending_=false;}
   if(previous!=status_.current&&!previous.empty()){stop_sent_=held_sent_=false;}
   seen_running_=true;
   if(mode_==Mode::pages||mode_==Mode::result)mode_=Mode::progress;
   // A Stop pressed before openACE named its operation goes out now.
   if(stop_wanted_&&!stop_sent_)send_stop(false);
   return;
  }
  if(!tracking_||(!seen_running_&&status_.revision<=sent_revision_))return;
  tracking_=seen_running_=false;
  if((status_.load_state=="complete"&&status_.skipped.empty())||status_.load_state=="idle"){
   if(mode_==Mode::progress){view_.close();mode_=status_.pages().empty()?Mode::closed:Mode::pages;if(open())keep_page(true);}
   return;
  }
  result_pending_=true;result_text_=preload_result_text(status_,sent_heads_.empty()?status_.queue:sent_heads_);
  if(mode_==Mode::progress)mode_=Mode::result;
 }
 // The current head left the pages: the next one, else the previous one;
 // none left closes to the Filament overview.
 void keep_page(bool silent=false){
  const auto pages=status_.pages();
  if(std::find(pages.begin(),pages.end(),current_)!=pages.end())return;
  if(pages.empty()){
   if(!silent&&!current_.empty()&&(status_.state(current_)=="released"||status_.state(current_).empty()))notice_=head_label(current_)+" released.";
   mode_=Mode::closed;refusal_.clear();return;
  }
  std::string next;for(const auto&id:pages)if(id>current_){next=id;break;}
  current_=next.empty()?pages.back():next;refusal_.clear();
 }
 void press_stop(bool now){
  if(!tracking_)return;
  if(now){
   const auto step=preload_step(data_,status_,status_.current);
   if(step.held&&!held_sent_&&stop&&stop(status_.current,step.operation,true,status_.openace))held_sent_=true;
   return;
  }
  stop_wanted_=true;
  send_stop(false);
 }
 void send_stop(bool now){
  if(stop_sent_||!stop||status_.current.empty())return;
  const auto step=preload_step(data_,status_,status_.current);
  if(status_.openace&&step.operation.empty())return; // sent once openACE names it
  if(stop(status_.current,step.operation,now,status_.openace))stop_sent_=true;
 }
};
}}
