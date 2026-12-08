// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_api.hpp"
#include "ui/form_page.hpp"
#include "ui/progress_panel.hpp"
#include "ui/procedure_view.hpp"
#include "filament_progress_view.hpp"
#include "filament_procedure_review.hpp"
#include "wmp_openace_labels.hpp"
#include "../model.hpp"
#include <algorithm>
#include <deque>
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
  {"step",op.value("step",Json("")).is_string()?op.value("step",Json("")):Json("")},
  {"message",operation_display_text(op,"message","")},{"view",openace_operation_progress_view(op,data.value("openace_step_message",false))}};
 // The current phase in words, e.g. "Feed filament" or "Feed attempt 2 of 5".
 std::string phase=activity["view"].value("heading","");
 if(phase.empty())for(const auto&step:activity["view"].value("steps",Json::array()))
  if(step.value("state","")=="running"){phase=step.value("label","");break;}
 const auto attempt=op.value("attempt",0),of=op.value("of",0);
 if(result.is_null()&&attempt>1&&of>=attempt&&!activity["view"].value("step_message",false))phase+=(phase.empty()?"":" - ")+std::string("attempt ")+std::to_string(attempt)+" of "+std::to_string(of);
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

// DONE on a failed idle Load/Unload clears the attention openACE keeps for
// that head: "OPENACE_RECOVER HEAD=hN CLEAR_PAUSE=1". Empty (DONE only
// closes) unless openace_ui.attention names the activity's head, no openACE
// job is active and no print is running or paused.
inline std::string openace_done_recover(const Json&data,const Json&activity){
 if(!data.is_object()||!activity.is_object())return "";
 const auto result=activity.value("result",Json());
 if(!result.is_string()||result=="complete")return "";
 const auto head=activity.value("head",Json());
 if(!head.is_string())return "";
 const auto&id=head.get_ref<const std::string&>();
 if(id.size()!=2||id[0]!='h'||id[1]<'0'||id[1]>'3')return "";
 const auto attention=data.find("openace_ui_attention");
 if(attention==data.end()||!attention->is_object()||attention->value("head",Json())!=head)return "";
 const auto job=data.find("ace_job");
 if(job!=data.end()&&job->is_object()&&job->value("active",Json())!=Json(false))return "";
 const auto print=data.find("job");
 const auto state=print!=data.end()&&print->is_object()?print->value("state",Json()):Json();
 if(state=="printing"||state=="paused")return "";
 return "OPENACE_RECOVER HEAD="+id+" CLEAR_PAUSE=1";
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
 // Send a gcode script (DONE's OPENACE_RECOVER, see openace_done_recover).
 std::function<bool(const std::string&)> recover;

 OpenAceActivity(){
  full_.stop=[this](bool now){send_stop(now);};
  full_.acknowledged=[this]{send_recover();dismissed_=true;procedure_done();};
  card_.action=[this](const std::string&){pressed();};
  card_.deleted=[this]{forget();};
  refusal_.acknowledged=[this]{refusal_text_.clear();};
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
  if(!id.empty()&&id==tracked)screen_started(id);
  // During an openACE resume redo the print header's STOP ends the print;
  // the card shows the operation without a second STOP. An operation
  // started from Tools or Filament keeps its own.
  header_stop_=!data.value("openace_resuming","").empty()&&!started_here(id);
  if(id!=id_){
   close();
   if(!running||id==tracked||!allowed)return; // Only ever open a running operation.
   id_=id;title_text_=openace_activity_title(data,activity);stop_sent_=held_sent_=false;
   close_refusal(); // A new operation replaces an earlier refusal.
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
 bool active()const{return card_.active()||full_.active();}
 const std::string&operation()const{return id_;}
 bool banner()const{return card_.active()&&banner_;}
 // Klipper stopped: the operation can no longer report; drop the view.
 void yield(){close();close_refusal();}
 // A refused openACE command: its message with DONE on the tab pane, in
 // place of the stock WARNING popup. Text already shown as this view's
 // result, or as the open refusal, is not shown a second time.
 bool refusal(const surface::Area&area,const std::string&message){
  if(message.empty())return false;
  if(active()&&showing_result_&&shown_detail_==message)return true;
  if(refusal_.active()&&refusal_text_==message)return true;
  if(!refusal_.open(area)){close_refusal();return false;}
  Procedure p;p.title="openACE";p.message=message;p.acknowledge="DONE";p.state=ProcedureState::failed;
  refusal_text_=message;refusal_.update(p);
  return true;
 }
 bool refusal_active()const{return refusal_.active();}
 // The operation whose finished result is on screen, or empty.
 std::string shown_result()const{return active()&&showing_result_?id_:std::string();}
 // The full page's procedure, for RunningNow (report_procedure).
 const Procedure&procedure()const{return full_.procedure();}

private:
 // The print page card (banner) is a FormPage with the title and phase as
 // wrapping notes and one action; the full page is a ProcedureView.
 static constexpr int kCardX=10,kCardW=228,kActionY=142,kActionH=48;
 static constexpr std::uint32_t kTitleColour=0xfff4ba67U;
 void*screen_=nullptr,*title_=nullptr,*phase_=nullptr;
 FormPage card_;ProcedureView full_,refusal_;
 std::string id_,title_text_,rendered_,shown_detail_,refusal_text_;bool banner_=false,print_page_=false,stop_sent_=false,held_sent_=false,
  showing_result_=false,dismissed_=false,stoppable_=false,held_=false,header_stop_=false,recover_sent_=false;
 std::string recover_script_; // From the latest status; empty: DONE only closes.
 std::deque<std::string> started_; // Recent operations a screen dialog followed.
 void screen_started(const std::string&id){if(started_here(id))return;started_.push_back(id);if(started_.size()>8)started_.pop_front();}
 bool started_here(const std::string&id)const{return std::find(started_.begin(),started_.end(),id)!=started_.end();}

 bool send_stop(bool now){
  if(now){if(held_&&!held_sent_&&stop&&stop(id_,true)){held_sent_=true;return true;}return false;}
  if(stoppable_&&!stop_sent_&&stop&&stop(id_,false)){stop_sent_=true;return true;}
  return false;
 }
 // The card's action: DONE, STOP NOW or STOP.
 void pressed(){
  if(!card_.active())return;
  if(showing_result_){send_recover();dismissed_=true;remove();return;}
  if(header_stop_)return;
  if(held_&&!held_sent_){if(send_stop(true))stopping_shown();return;}
  if(send_stop(false))stopping_shown();
 }
 // Until the next status, the press itself shows: Stop is not offered again.
 void stopping_shown(){
  rendered_.clear();action("STOPPING",false);
  lv::text(phase_,"Stopping...");
 }
 void forget(){screen_=title_=phase_=nullptr;rendered_.clear();shown_detail_.clear();}
 void close_refusal(){refusal_.close();refusal_text_.clear();}
 void action(const std::string&caption,bool enabled,bool shown=true){card_.actions({ActionBar::Action("action",caption,enabled,shown)});}
 // Delete the widgets but keep following the operation.
 void remove(){forget();full_.close();card_.close();}
 // Stop following the operation.
 void close(){remove();procedure_done();id_.clear();title_text_.clear();showing_result_=dismissed_=stop_sent_=held_sent_=recover_sent_=false;recover_script_.clear();}
 // Once per operation, whatever the number of DONE presses.
 void send_recover(){
  if(recover_sent_||recover_script_.empty()||!recover)return;
  recover_sent_=true;recover(recover_script_);
 }
 // A finished operation that succeeded closes without a message; the id is
 // kept so the finished row does not open it again.
 void finish(){remove();dismissed_=true;procedure_done();}
 // The procedure is over for RunningNow (a success, or a failure seen).
 void procedure_done(){auto p=full_.procedure();p.state=ProcedureState::done;full_.update(p);}
 // The same layout as a screen-started Load/Unload: title, rule, STOP at the
 // right of the header and the step list below, in the tab pane.
 bool build_full(void*screen){
  if(!stock_object_valid(screen))return false;
  if(!full_.open(surface::tab_pane(screen))){remove();return false;}
  screen_=screen;banner_=false;rendered_.clear();
  return true;
 }
 // A card in the print preview area, as the openACE print notice: the print
 // title, progress, temperatures and print actions stay uncovered.
 bool build_banner(void*screen){
  if(!stock_object_valid(screen))return false;
  const auto card=surface::print_card(screen);if(!card.valid())return false;
  FormLayout layout;
  layout.background=lv::theme::card;layout.title=false;layout.rule=false;
  layout.bar_inset=card.w-kCardX-kCardW;layout.bar_y=kActionY;layout.action_w=kCardW;layout.action_h=kActionH;layout.action_caption_h=kActionH;
  if(!card_.open(card,layout))return false;
  screen_=screen;banner_=true;
  title_=card_.add(FieldRow::paragraph("title","",kCardX,8,kCardW,lv::theme::font_body).text_colour(kTitleColour));
  phase_=card_.add(FieldRow::paragraph("phase","",kCardX,58,kCardW,lv::theme::font_body));
  action("STOP",true);
  if(!title_||!phase_||!card_.action_button("action")){remove();return false;}
  return true;
 }
 void render(const Json&data,const Json&activity){
  const bool running=activity.at("result").is_null();
  recover_script_=running?std::string():openace_done_recover(data,activity);
  held_=running&&activity.value("stopping",false);
  stoppable_=running&&!stop_sent_&&!held_;
  std::string detail;
  if(!running)detail=openace_activity_result_text(activity);
  else if(held_&&!held_sent_)detail=openace_held_stop_text(activity.value("step",""));
  else if(stop_sent_||held_sent_||held_)detail="Stopping...";
  else{detail=activity.value("phase","");if(!activity.value("message","").empty())detail=activity.value("message","");}
  shown_detail_=detail;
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
  const std::string caption=!running?"DONE":(held_&&!held_sent_)?"STOP NOW":(stop_sent_||held_sent_||held_)?"STOPPING":"STOP";
  const bool enabled=!(running&&(stop_sent_||held_sent_||held_)&&!(held_&&!held_sent_));
  const bool shown=!running||!header_stop_;
  const auto key=Json{{"title",title},{"caption",caption},{"enabled",enabled},{"shown",shown},{"detail",detail}}.dump();
  if(key==rendered_)return;
  rendered_=key;
  lv::text(title_,title);
  action(caption,enabled,shown);
  lv::text(phase_,detail);
 }
};
}}
