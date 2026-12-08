// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// ProcedureView (phase 6 stage 3): a full-page procedure progress view built
// from the shared step panel inside a PageShell (title, rule, ActionBar), with
// one state map:
//   running  -> STOP (when the procedure can be stopped)
//   stopping -> STOPPING (disabled), or STOP NOW while the stop is held
//   failed   -> RECOVER (when there is a recovery) and the acknowledge
//               action (CLOSE by default)
//   done     -> closes silently
// Callers describe the procedure; they never build their own bar.
#include "lv.hpp"
#include "action_bar.hpp"
#include "page_shell.hpp"
#include "progress_panel.hpp"
#include "../running_now.hpp"
#include <functional>
#include <string>
#include <vector>
namespace wmp_ui { namespace native {

enum class ProcedureState{running,stopping,held,failed,done};
struct Procedure {
 std::string title;
 ProcedureState state=ProcedureState::running;
 Json view=Json::object();      // StockProgressPanel view (steps, heading, ...)
 std::string message;           // shown in place of the steps when there are none
 bool stoppable=true,recoverable=false;
 std::string acknowledge="CLOSE"; // the failed state's closing action
 // RunningNow registration: the status-bar entry for this procedure while it
 // runs or waits to be seen (empty key: not registered).
 std::string running_key,running_label,running_icon=RunningNow::busy;
};
// Reports a procedure to RunningNow during a publication pass: running,
// stopping and held are running; a failure stays until its view was seen
// (shown is true while the failure is on screen); done reports nothing, so
// the entry clears.
inline void report_procedure(RunningNow&registry,const Procedure&p,bool shown){
 if(p.running_key.empty())return;
 switch(p.state){
  case ProcedureState::running:case ProcedureState::stopping:case ProcedureState::held:
   registry.running(p.running_key,p.running_label.empty()?p.title:p.running_label,p.running_icon);break;
  case ProcedureState::failed:
   registry.failed(p.running_key,p.running_label.empty()?p.title:p.running_label,p.running_icon,shown);break;
  case ProcedureState::done:break;
 }
}

class ProcedureView {
public:
 std::function<void(bool now)> stop;     // now: the held stop (STOP NOW)
 std::function<void()> recover,acknowledged;
 bool active()const{return shell_.active();}
 void*root()const{return shell_.root();}
 // A full page over parent (the active screen or a page's content area).
 bool open(void*parent,int x,int y,int w,int h){
  close();if(!lv::valid(parent)||w<400||h<280)return false;
  PageShell::Layout layout;layout.scroll=false; // The step panel scrolls itself.
  if(!shell_.open(parent,x,y,w,h,layout))return false;
  message_=lv::fn<void*(*)(void*)>(lv_label_create)(shell_.body());
  if(!message_){close();return false;}
  lv::place(message_,8,8,w-48,h-80);lv::style_label(message_,lv::theme::font_large);
  lv::fn<void(*)(void*,int)>(lv_label_set_long_mode)(message_,0);
  if(!panel_.attach(shell_.body(),0,0,w-16,h-64)){close();return false;}
  shell_.pressed=[this](const std::string&id){press(id);};
  rendered_.clear();
  return true;
 }
 // On a surface (normally surface::tab_pane).
 bool open(const surface::Area&area){
  if(!area.valid()){close();return false;}
  return open(area.parent,area.x,area.y,area.w,area.h);
 }
 void close(){panel_.close();shell_.close();message_=nullptr;rendered_.clear();}
 // Draws the procedure; done closes the view. Returns false once closed.
 // The procedure last described, kept after the view closes so RunningNow
 // can still offer it.
 const Procedure&procedure()const{return procedure_;}
 bool update(const Procedure&p){
  procedure_=p;
  if(!active())return false;
  if(p.state==ProcedureState::done){close();return false;}
  std::vector<ActionBar::Action> actions;
  switch(p.state){
   case ProcedureState::running:if(p.stoppable)actions.push_back({"stop","STOP",true});break;
   case ProcedureState::stopping:actions.push_back({"stopping","STOPPING",false});break;
   case ProcedureState::held:actions.push_back({"stop-now","STOP NOW",true});break;
   case ProcedureState::failed:
    actions.push_back({"acknowledge",p.acknowledge,true});
    if(p.recoverable)actions.push_back({"recover","RECOVER",true});
    break;
   case ProcedureState::done:break;
  }
  shell_.actions(actions);
  const bool steps=(p.state==ProcedureState::running||p.state==ProcedureState::stopping||p.state==ProcedureState::held)
   &&p.view.value("steps",Json::array()).size()>0;
  const auto key=Json{{"title",p.title},{"view",p.view},{"message",p.message},{"steps",steps}}.dump();
  if(key==rendered_)return true;
  rendered_=key;
  shell_.title(p.title);
  panel_.show(steps);
  if(steps)panel_.update(p.view);
  lv::text(message_,steps?"":p.message);
  lv::hidden(message_,steps);
  return true;
 }
 // While a stop is being delivered: STOPPING until the next update.
 void stopping_shown(){shell_.actions({ActionBar::Action("stopping","STOPPING",false)});}
 void*action(const std::string&id)const{return shell_.action(id);}
private:
 void*message_=nullptr;
 StockProgressPanel panel_;Procedure procedure_;PageShell shell_;std::string rendered_;
 void press(const std::string&id){
  if(id=="stop"){stopping_shown();if(stop)stop(false);}
  else if(id=="stop-now"){stopping_shown();if(stop)stop(true);}
  else if(id=="recover"){if(recover)recover();}
  else if(id=="acknowledge"){close();if(acknowledged)acknowledged();}
 }
};
}}
