// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_api.hpp"
#include "stock_dialog_backdrop.hpp"
#include "stock_header_action.hpp"
#include "stock_progress_panel.hpp"
#include "ui/procedure_view.hpp"
#include "filament_progress_view.hpp"
#include "filament_procedure_review.hpp"
#include "wmp_openace_labels.hpp"
#include "../model.hpp"
#include <functional>
#include <string>
namespace wmp_ui { namespace native {
// openACE activity whoever started it: the console, a print's tool change,
// or the screen. Built from openace_progress.operation only.
inline std::string openace_activity_head(const std::string&head){
 return head_label(head);
}
// The operation to show: a Load (select) or Unload that openACE reports for
// the current session. A RESUME heat-wait and openACE's own runout reload
// have their own progress views.
inline Json openace_activity(const Json&data){
 if(!data.is_object()||!mode_of(data).openace()||!data.value("fresh",false))return Json();
 const auto progress=data.find("openace_progress");
 if(progress==data.end()||!progress->is_object())return Json();
 if(data.contains("session")&&progress->value("session",Json())!=data.at("session"))return Json();
 const auto operation=progress->find("operation");
 if(operation==progress->end()||!operation->is_object())return Json();
 const auto&op=*operation;
 const auto id=op.value("id",Json()),kind=op.value("kind",Json()),head=op.value("head",Json());
 if(!id.is_string()||id.get<std::string>().empty()||!kind.is_string()||!head.is_string())return Json();
 if(kind!="select"&&kind!="unload")return Json();
 if(openace_activity_head(head.get<std::string>()).empty())return Json();
 if(op.contains("origin"))return Json();
 const auto result=op.value("result",Json());
 Json activity={{"id",id},{"kind",kind},{"head",head},{"source",op.value("source",Json(""))},
  {"result",result.is_string()?result:Json()},{"stopping",result.is_null()&&op.value("stopping",Json())==true},
  {"message",operation_display_text(op,"message","")},{"view",openace_operation_progress_view(op)}};
 // The current phase in words, e.g. "Feed filament" or "Feed attempt 2 of 5".
 std::string phase=activity["view"].value("heading","");
 if(phase.empty())for(const auto&step:activity["view"].value("steps",Json::array()))
  if(step.value("state","")=="running"){phase=step.value("label","");break;}
 const auto attempt=op.value("attempt",0),of=op.value("of",0);
 if(result.is_null()&&attempt>1&&of>=attempt)phase+=(phase.empty()?"":" - ")+std::string("attempt ")+std::to_string(attempt)+" of "+std::to_string(of);
 activity["phase"]=phase;
 return activity;
}
// "Loading B1 into Head 4…", "Swapping Head 4 to B1…", "Unloading Head 2…".
inline std::string openace_activity_title(const Json&data,const Json&activity){
 const auto head=activity.value("head","");const auto label=openace_activity_head(head);
 if(activity.value("kind","")=="unload")return "Unloading "+label+"…";
 const auto source=activity.value("source","");
 std::string slot;
 for(const auto&row:data.value("sources",Json::array()))
  if(row.value("id","")==source)slot=ace_slot_title(row,row.value("slot",-1));
 if(slot.empty())slot="filament";
 for(const auto&row:data.value("heads",Json::array()))
  if(row.value("id","")==head&&ModePolicy::swap(row.value("loaded",Json::object()),source))
   return "Swapping "+label+" to "+slot+"…";
 return "Loading "+slot+" into "+label+"…";
}
inline std::string openace_activity_result_text(const Json&activity){
 const auto result=activity.value("result","");
 const auto message=activity.value("message","");
 if(result=="stopped")return message.empty()?"Stopped.":message;
 if(!message.empty())return message;
 return activity.value("kind","")=="unload"?"The unload did not finish.":"The load did not finish.";
}

// Shows a running openACE Load/Unload the screen did not start. On an idle
// printer it is the full progress view; during a print it is a compact card
// in the print preview area of the print page. Success closes silently; a
// failure or stop shows openACE's message until DONE.
class OpenAceActivity {
public:
 // Stop the operation: held=false asks openACE to finish a pull-back first,
 // held=true stops at once (STOP NOW).
 std::function<bool(const std::string&,bool)> stop;

 OpenAceActivity(){
  full_.stop=[this](bool now){send_stop(now);};
  full_.acknowledged=[this]{dismissed_=true;procedure_done();};
 }
 OpenAceActivity(const OpenAceActivity&)=delete;OpenAceActivity&operator=(const OpenAceActivity&)=delete;
 void navigation(const char*name){print_page_=name&&std::string(name)=="main_page";}
 // tracked: the id of an operation a screen dialog already shows.
 void update(const Json&data,bool allowed,const std::string&tracked){
  const auto activity=openace_activity(data);
  if(!activity.is_object()){
   // Status went stale or the row was replaced: keep a shown result.
   if(!showing_result_&&data.value("fresh",false))close();
   return;
  }
  const auto id=activity.value("id","");
  const bool running=activity.at("result").is_null();
  if(id!=id_){
   close();
   if(!running||id==tracked||!allowed)return; // Only ever open a running operation.
   id_=id;title_text_=openace_activity_title(data,activity);stop_sent_=held_sent_=false;
  }
  if(id==tracked&&running){close();return;}
  if(dismissed_){return;}
  if(!running&&activity.value("result","")=="complete"){finish();return;}
  if(!allowed&&running){remove();return;}
  const auto state=data.value("job",Json::object()).value("state","");
  const bool printing=state=="printing"||state=="paused";
  if(printing&&!print_page_){remove();return;}
  const bool banner=printing;
  auto*screen=stock_function<void*(*)(void*)>(lv_disp_get_scr_act)(nullptr);
  if(active()&&(screen!=screen_||banner!=banner_))remove();
  if(!active()&&!(banner?build_banner(screen):build_full(screen)))return;
  showing_result_=!running;
  render(data,activity);
 }
 bool active()const{return stock_object_valid(root_)||full_.active();}
 const std::string&operation()const{return id_;}
 bool banner()const{return stock_object_valid(root_)&&banner_;}
 // Klipper stopped: the operation can no longer report; drop the view.
 void yield(){close();}
 // The operation whose finished result is on screen, or empty.
 std::string shown_result()const{return active()&&showing_result_?id_:std::string();}
 // The full page's procedure, for RunningNow (report_procedure).
 const Procedure&procedure()const{return full_.procedure();}

private:
 // The print page card (banner); the full page is a ProcedureView.
 void*root_=nullptr,*screen_=nullptr,*title_=nullptr,*phase_=nullptr,*action_=nullptr;
 ProcedureView full_;
 std::string id_,title_text_,rendered_;bool banner_=false,print_page_=false,stop_sent_=false,held_sent_=false,
  showing_result_=false,dismissed_=false,stoppable_=false,held_=false;

 bool send_stop(bool now){
  if(now){if(held_&&!held_sent_&&stop&&stop(id_,true)){held_sent_=true;return true;}return false;}
  if(stoppable_&&!stop_sent_&&stop&&stop(id_,false)){stop_sent_=true;return true;}
  return false;
 }
 void pressed(void*event){
  if(!lv::valid(root_)||lv::event_target(event)!=action_)return;
  if(showing_result_){dismissed_=true;remove();return;}
  if(held_&&!held_sent_){if(send_stop(true))stopping_shown();return;}
  if(send_stop(false))stopping_shown();
 }
 void deleted(void*event){if(lv::event_target(event)==root_)forget();}
 // Until the next status, the press itself shows: Stop is not offered again.
 void stopping_shown(){
  rendered_.clear();stock_header_action_caption(action_,"STOPPING...",false,48);
  stock_function<void(*)(void*,const char*)>(lv_label_set_text)(phase_,"Stopping...");
 }
 void forget(){root_=screen_=title_=phase_=action_=nullptr;rendered_.clear();}
 // Delete the widgets but keep following the operation.
 void remove(){auto*p=root_;forget();full_.close();if(stock_object_valid(p))stock_function<void(*)(void*)>(lv_obj_del)(p);}
 // Stop following the operation.
 void close(){remove();procedure_done();id_.clear();title_text_.clear();showing_result_=dismissed_=stop_sent_=held_sent_=false;}
 // A finished operation that succeeded closes without a message; the id is
 // kept so the finished row does not open it again.
 void finish(){remove();dismissed_=true;procedure_done();}
 // The procedure is over for RunningNow (a success, or a failure seen).
 void procedure_done(){auto p=full_.procedure();p.state=ProcedureState::done;full_.update(p);}
 static void*label(void*parent,int x,int y,int w,std::uintptr_t font,std::uint32_t colour){
  auto*l=stock_function<void*(*)(void*)>(lv_label_create)(parent);if(!l)return nullptr;
  stock_function<void(*)(void*,int,int)>(lv_obj_set_pos)(l,x,y);
  stock_function<void(*)(void*,int)>(lv_obj_set_width)(l,w);
  stock_function<void(*)(void*,int)>(lv_label_set_long_mode)(l,0);
  stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(l,reinterpret_cast<void*>(font),0);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(l,colour,0);
  return l;
 }
 // The same layout as a screen-started Load/Unload: title, rule, STOP at the
 // right of the header and the step list below.
 bool build_full(void*screen){
  if(!stock_object_valid(screen))return false;
  const int w=stock_function<int(*)(void*)>(lv_obj_get_width)(screen),h=stock_function<int(*)(void*)>(lv_obj_get_height)(screen);
  if(w<400||h<280||!full_.open(screen,0,0,w,h)){remove();return false;}
  screen_=screen;banner_=false;rendered_.clear();
  return true;
 }
 // A card in the print preview area, as the openACE print notice: the print
 // title, progress, temperatures and print actions stay uncovered.
 bool build_banner(void*screen){
  if(!stock_object_valid(screen))return false;
  root_=stock_function<void*(*)(void*)>(lv_obj_create)(screen);if(!root_)return false;
  screen_=screen;
  stock_dialog_backdrop(root_);stock_object_place(root_,116,172,248,198);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(root_,lv::theme::card,0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(root_,255,0);
  stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag)(root_,16);
  if(!lv::on_event<OpenAceActivity,&OpenAceActivity::deleted>(root_,lv::event_delete,this)){remove();return false;}
  banner_=true;
  title_=label(root_,10,8,228,MyriadPro_Regular_16,0xfff4ba67U);
  phase_=label(root_,10,58,228,MyriadPro_Regular_16,lv::theme::text);
  action_=stock_header_action(root_,"STOP",10,142,228,48,48);
  if(!title_||!phase_||!action_||!lv::on_event<OpenAceActivity,&OpenAceActivity::pressed>(action_,lv::event_clicked,this)){remove();return false;}
  return true;
 }
 void render(const Json&data,const Json&activity){
  const bool running=activity.at("result").is_null();
  held_=running&&activity.value("stopping",false);
  stoppable_=running&&!stop_sent_&&!held_;
  std::string detail;
  if(!running)detail=openace_activity_result_text(activity);
  else if(held_&&!held_sent_)detail="Stopping after the pull-back";
  else if(stop_sent_||held_sent_||held_)detail="Stopping...";
  else{detail=activity.value("phase","");if(!activity.value("message","").empty())detail=activity.value("message","");}
  // A finished operation is no longer "…ing".
  auto title=title_text_;
  if(!running&&title.size()>=3&&title.compare(title.size()-3,3,"…")==0)title.erase(title.size()-3);
  if(!banner_){
   Procedure p;p.title=title;p.message=detail;p.acknowledge="DONE";
   p.running_key="openace:"+id_;p.running_label=title;p.running_icon="filament";
   p.state=!running?ProcedureState::failed:(held_&&!held_sent_)?ProcedureState::held:
    (stop_sent_||held_sent_||held_)?ProcedureState::stopping:ProcedureState::running;
   p.view=activity.value("view",Json::object());
   if(!running||stop_sent_||held_sent_||held_)p.view["instruction"]=detail;
   p.view.erase("title");
   for(const auto&step:p.view.value("steps",Json::array()))
    if(step.value("state","")=="running"&&step.value("key","")=="heat"){
     const auto heat=filament_temperature_detail(data,activity.value("head",""));
     for(auto it=heat.begin();it!=heat.end();++it)p.view[it.key()]=it.value();
    }
   full_.update(p);
   return;
  }
  const std::string caption=!running?"DONE":(held_&&!held_sent_)?"STOP NOW":(stop_sent_||held_sent_||held_)?"STOPPING...":"STOP";
  const bool enabled=!(running&&(stop_sent_||held_sent_||held_)&&!(held_&&!held_sent_));
  const auto key=Json{{"title",title},{"caption",caption},{"enabled",enabled},{"detail",detail}}.dump();
  if(key==rendered_)return;
  rendered_=key;
  stock_function<void(*)(void*,const char*)>(lv_label_set_text)(title_,title.c_str());
  stock_header_action_caption(action_,caption,enabled,48);
  stock_function<void(*)(void*,const char*)>(lv_label_set_text)(phase_,detail.c_str());
 }
};
}}
