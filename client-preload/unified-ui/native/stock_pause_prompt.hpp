// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_api.hpp"
#include "confirm_dialog.hpp"
#include "../model.hpp"
namespace wmp_ui { namespace native {
inline bool openace_resume_disconnected(const Json&attention){
 return attention.is_object()&&attention.value("code",Json())==Json("unit_disconnected")
  &&attention.value("resume",Json())==Json(false);
}
// One invitation per captured pause. LOAD opens the Load page and UNLOAD the
// Unload page for the paused head, never a command. A hand-fed M600 offers
// LOAD or UNLOAD from the head's live loaded state beside RESUME and CANCEL.
class StockPausePrompt {
 ConfirmDialog dialog_;void*screen_=nullptr;bool retry_=false,unload_=false;
 std::string shown_,dismissed_;int ready_=-1,review_head_=-1;
 static bool openace_retry(const Json&d){
  return mode_of(d).openace()&&d.value("openace_pause_attention",Json()).is_object();
 }
 static std::string key(const Json&d){
  if(openace_retry(d)){
   const auto&row=d.at("openace_pause_attention");
   std::string request;
   const auto progress=d.find("openace_progress");
   if(progress!=d.end()&&progress->value("session",Json())==d.value("session",Json())){
    const auto operation=progress->find("operation");
    if(operation!=progress->end()&&operation->is_object()&&
       operation->value("head",Json())==row.value("head",Json())&&operation->value("tool",Json())==row.value("tool",Json()))
     request=operation->value("id","");
   }
   return d.value("session","")+":"+Json::array({row.at("code"),row.value("head",Json()),row.value("source",Json()),row.value("tool",Json()),
                                                 request}).dump();
  }
  const auto origin=d.value("session","")+":"+d.value("paused_filament",Json::object()).value("origin",Json::object()).dump();
  return filament_change(d)?origin+":"+loaded_state(d):origin;
 }
 static std::string loaded_state(const Json&d){
  const auto head=d.value("paused_filament",Json::object()).value("head","");
  for(const auto&h:d.value("heads",Json::array()))if(h.value("id","")==head)
   return h.value("loaded",Json::object()).value("state","");
  return "";
 }
public:
 std::function<void(unsigned)> review,unload;
 std::function<bool()> resume;
 StockPausePrompt(){
  // LOAD needs a ready status; RESUME also needs resume() to accept the request.
  dialog_.attempt=[this]{return ready_==1&&(retry_?dialog_.primary_shown()&&resume&&resume():review_head_>=0);};
  dialog_.confirmed=[this]{
   const bool retry=retry_,unloading=unload_;const int head=review_head_;dismissed();
   if(retry)return;
   const auto&callback=unloading?unload:review;if(callback)callback(unsigned(head));
  };
  dialog_.dismissed=[this]{dismissed();};
  // M600 RESUME: closes only once resume() accepts the request.
  dialog_.middle_attempt=[this]{return ready_==1&&resume&&resume();};
  dialog_.middle_confirmed=[this]{dismissed();};
 }
 StockPausePrompt(const StockPausePrompt&)=delete;
 StockPausePrompt&operator=(const StockPausePrompt&)=delete;
 static bool eligible(const Json&d){
  if(openace_retry(d))return true;
  if(!paused_filament_for(d))return false;
  if(!filament_change(d)&&d["paused_filament"].value("serviced",false))return false;
  for(const auto*k:{"filament_operation","toolhead_operation"}){
   const auto op=d.value(k,Json::object());const auto state=op.value("state","");
   if(state=="pending"||state=="running"||(!mode_of(d).standalone()&&(state=="unknown"||(state=="failed"&&!op.value("recovered",false)))))return false;
  }
  const auto state=loaded_state(d);
  if(filament_change(d))return state=="empty"||(state=="loaded"&&!d["paused_filament"].value("serviced",false));
  return state=="empty";
 }
 // A hand-fed M600 pause (standalone only).
 static bool filament_change(const Json&d){
  return !openace_retry(d)&&d.value("paused_filament",Json::object()).value("filament_change",false);
 }
 bool active()const{return dialog_.active();}
 void close(){dialog_.close();reset();}
 void dismiss(){if(!shown_.empty())dismissed_=shown_;close();}
 void update(const Json&d,bool allow=true){
  auto*screen=lv::active_screen();
  if(!allow||!stock_object_valid(screen)||(dialog_.active()&&screen_!=screen)){close();return;}
  if(!d.value("fresh",false)){if(dialog_.active())readiness(false,"Waiting for printer status...",false);return;}
  if(!eligible(d)){
   if(mode_of(d).openace()&&d.value("job",Json::object()).value("state","")!="paused")dismissed_.clear();
   close();return;
  }
  const auto id=key(d);if(id==dismissed_){close();return;}
  const bool can_resume=openace_retry(d)&&!openace_resume_disconnected(d.at("openace_pause_attention"));
  if(dialog_.active()&&screen_==screen&&shown_==id){readiness(true,guidance(d),can_resume);return;}
  close();
  screen_=screen;shown_=id;retry_=openace_retry(d);
  const auto head=retry_?d.at("openace_pause_attention").value("head",Json()):d["paused_filament"].value("head",Json());
  ConfirmDialog::Options options;options.centered=false;options.body=guidance(d);
  const bool change=filament_change(d);
  unload_=change&&loaded_state(d)=="loaded";
  options.title=retry_?"Print paused":"Filament needed";
  if(head.is_string()){
   const auto id=head.get<std::string>();
   if(id.size()==2&&id[0]=='h'&&id[1]>='0'&&id[1]<='3')options.title=change?"Filament change for "+head_label(id):options.title+" - "+head_label(id);
  }
  options.primary=retry_?"RESUME":unload_?"UNLOAD":"LOAD";options.secondary=retry_?"CLOSE":"CANCEL";
  if(change)options.middle="RESUME";
  if(!retry_)review_head_=head.get_ref<const std::string&>()[1]-'0';
  if(!dialog_.show(surface::full_screen(screen),options)){reset();return;} // An alert: the whole screen.
  readiness(true,options.body,can_resume);
 }
private:
 static std::string guidance(const Json&d){
  if(openace_retry(d)){
   const auto&notice=d.at("openace_pause_attention");
   const auto message=notice.value("message","");
   if(!message.empty())return message;
   return notice.value("resume",false)?"Check the filament path, then use Resume.":"Check the filament path.";
  }
  const bool change=filament_change(d),unloading=change&&loaded_state(d)=="loaded";
  std::string text;
  for(const auto*key:{"filament_operation","toolhead_operation"}){
   const auto op=d.value(key,Json::object());const auto state=op.value("state","");
   if(text.empty()&&mode_of(d).standalone()&&(state=="unknown"||(state=="failed"&&!op.value("recovered",false))))
    text=std::string("Check the filament in the head, then press ")+(unloading?"Unload":"Load")+". The print stays paused.";
  }
  if(!change)return text.empty()?"The print is paused. Load filament into this head, then use Resume when ready.":text;
  if(text.empty())text=unloading?"Unload this head, then load the new filament. Use Resume when ready.":
   "Load the new filament into this head, then use Resume when ready.";
  const auto&pause=d["paused_filament"];
  const auto note=pause.value("declaration_note",Json());
  if(note.is_string()&&!note.get<std::string>().empty())text=note.get<std::string>()+"\n"+text;
  const auto declared=declared_filament_line(d);
  if(!declared.empty())text=declared+"\n"+text;
  return text;
 }
 void reset(){screen_=nullptr;shown_.clear();ready_=review_head_=-1;retry_=unload_=false;}
 // The dialog closed itself on CANCEL, CLOSE, LOAD or an accepted RESUME.
 void dismissed(){if(!shown_.empty())dismissed_=shown_;reset();}
 void readiness(bool ready,const std::string&text,bool can_resume){
  if(retry_)dialog_.set_primary_shown(can_resume);
  else if(ready_!=int(ready)){dialog_.set_primary_enabled(ready);dialog_.set_middle_enabled(ready);}
  ready_=int(ready);
  dialog_.set_body(text);
 }
};
}}
