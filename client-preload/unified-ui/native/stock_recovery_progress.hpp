// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_api.hpp"
#include "button_caption.hpp"
#include "stock_progress_panel.hpp"
#include "plr_progress_steps.hpp"
#include "stock_dialog_backdrop.hpp"
#include "ui/procedure_view.hpp"
#include "ui/temp_field.hpp"
#include "../model.hpp"
#include <cmath>
#include <functional>
#include <map>
#include <string>
#include <vector>
namespace wmp_ui { namespace native {
// GUI-thread only. Status updates retain every widget and the scroll position.
// Closing this view never stops or repeats an operation.
// The full page puts CLOSE, REVIEW and STOP (left to right) on a header
// ActionBar; the compact dialog keeps its larger buttons at the card bottom.
// Both show the same three slots; captions change with the state.
class StockRecoveryProgress {
 struct Slot{std::string caption;bool shown,enabled;Slot(std::string c="",bool s=true,bool e=true):caption(std::move(c)),shown(s),enabled(e){}};
 enum{close_slot,review_slot,stop_slot};
 Slot slots_[3];
 StockProgressPanel progress_;ActionBar actions_;
 void*root_=nullptr,*screen_=nullptr,*stop_=nullptr,*review_=nullptr,*summary_=nullptr,*close_=nullptr,*title_=nullptr;
 bool compact_=false;int dialog_x_=0,dialog_y_=0,dialog_h_=0;
 Json result_=Json::object();std::string id_;bool cancel_mode_=false,externally_deleted_=false,rendered_=false;
 static void colour(void*p,std::uint32_t c){stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(p,c,0);}
 void*label(void*parent,const std::string&s,int x,int y,int w,int h){
  auto*l=stock_function<void*(*)(void*)>(lv_label_create)(parent);lv::text(l,s);
  // Negative height requests wrapping with the label's native content height,
  // not a literal negative LVGL size (which collapses the status summary).
  if(h<0){stock_function<void(*)(void*,int)>(lv_obj_set_width)(l,w);stock_function<void(*)(void*,int,int,int)>(lv_obj_align)(l,1,x,y);}
  else lv::place_aligned(l,x,y,w,h);
  // Overlay parents can inherit the stock theme's dark foreground. Give all
  // captions/status text a readable default; stage states override it below.
  colour(l,lv::theme::text);
  stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(l,reinterpret_cast<void*>(compact_?MyriadPro_Regular_22:MyriadPro_Regular_16),0);return l;
 }
 void center_caption(void*button,void*label,const std::string&value){
  center_button_caption(button,label,value);
  stock_function<void(*)(void*,int,int)>(lv_obj_set_size)(label,148,40);
  stock_function<void(*)(void*,int,int,int)>(lv_obj_align)(label,1,6,8);
 }
 // A compact dialog button at the bottom of the card.
 void*button(const char*s,int x){auto*b=stock_function<void*(*)(void*)>(lv_obj_create)(root_);stock_dialog_backdrop(b);lv::place_aligned(b,dialog_x_+x,dialog_y_+dialog_h_-72,160,56);
  auto*l=label(b,s,0,0,160,56);center_caption(b,l,s);
  stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(l,reinterpret_cast<void*>(MyriadPro_Bold_24),0);
  lv::on_event<StockRecoveryProgress,&StockRecoveryProgress::compact_pressed>(b,7,this);return b;
 }
 void render(){
  if(!compact_){
   std::vector<ActionBar::Action> actions;
   const char*ids[]={"stop","review","close"};const int order[]={stop_slot,review_slot,close_slot};
   for(int i=0;i<3;++i){const auto&s=slots_[order[i]];actions.push_back(ActionBar::Action(ids[i],s.caption,s.enabled,s.shown));}
   actions_.set(actions);return;
  }
  void*buttons[]={close_,review_,stop_};
  for(int i=0;i<3;++i){
   auto*b=buttons[i];if(!stock_object_valid(b))continue;const auto&s=slots_[i];
   auto*caption=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(b,0);
   lv::text(caption,s.caption);center_caption(b,caption,s.caption);
   colour(caption,s.enabled?lv::theme::text:lv::theme::muted);
   lv::hidden(b,!s.shown);
   stock_function<void(*)(void*,unsigned)>(s.enabled?lv_obj_clear_state:lv_obj_add_state)(b,128);
  }
 }
 bool can_stop()const{const auto state=result_.value("receipt",Json::object()).value("state","");
  if(cancel_mode_)return result_.value("stop_pullback_now",false)&&!result_.contains("stop");
  return result_.value("fresh",false)&&!result_.contains("stop")
   &&result_.value("can_stop",state=="pending"||state=="running");}
 bool can_review()const{
  const auto state=result_.value("receipt",Json::object()).value("state","");
  const auto resolution=result_.value("resolution",Json::object());const auto phase=resolution.value("state","");
  return result_.value("fresh",false)&&result_.value("resolution_available",false)
   &&(state=="unknown"||state=="stopped")&&!resolution.value("delivery_pending",false)
   &&phase!="pending"&&(phase!="unknown"||resolution.value("recorded",false))&&phase!="reviewing";
 }
 bool can_confirm()const{const auto resolution=result_.value("resolution",Json::object());
  return can_review()&&resolution.value("fresh",false)&&resolution.value("state","")=="reviewed";}
 bool can_reconcile()const{return can_review()&&result_.value("receipt",Json::object()).value("continuation",Json::object()).value("state","")=="interrupted";}
 Json resolution_choice(const char*action)const{
  // A delayed snapshot must not restore actions on a retained terminal result.
  const auto state=result_.value("state","");
  if(state!="stopped"&&state!="unknown"&&state!="failed"&&state!="refused")return Json::object();
  const auto r=result_.value("resolution",Json::object());
  if(!result_.value("fresh",false)||!result_.value("resolution_available",false)||r.value("delivery_pending",false))return Json::object();
  const auto choice=r.value("choices",Json::object()).value(action,Json::object());
  return choice.value("fresh",false)&&choice.value("state","")=="reviewed"?choice:Json::object();
 }
 std::string retirement_action()const{
  const auto r=result_.value("retirement",Json::object());
  if(!result_.value("retirement_mode",false)||!r.value("available",false)||r.value("delivery_pending",false))return "";
  const auto state=r.value("state","");
  if(state=="reviewed")return r.value("fresh",false)?"DISCARD":"REVIEW";
  if(state=="unknown")return "REFRESH";
  if(state=="complete"&&r.value("restored",false))return "REFRESH";
  if(state.empty()||state=="refused"||state=="superseded")return "REVIEW";
  return "";
 }
 bool cancel_verified()const{
  const auto resolution=result_.value("resolution",Json::object());
  return result_.value("state","")=="complete"||(can_confirm()&&
   resolution.value("request",Json::object()).value("action","")=="acknowledge_complete");
 }
 void update_cancel(){
  const auto resolution=result_.value("resolution",Json::object());
  const auto state=result_.value("state","unknown");
  const auto action=resolution.value("request",Json::object()).value("action","");
  const bool verified=cancel_verified(), actionable=can_confirm()&&!verified;
  const bool stop_now=can_stop();
  lv::text(title_,"Cancel print");
  slots_[close_slot]=Slot(verified?"DONE":"CLOSE",true,!result_.value("clear_pending",false));
  slots_[review_slot]=Slot("",false);
  slots_[stop_slot]=Slot(stop_now?"STOP NOW":action=="discard_saved_job"?"DISCARD":"FINISH",actionable||stop_now,actionable||stop_now);
  render();
  std::string summary;
  if(verified)summary=result_.value("clear_message","").empty()?"Print cancelled.":result_.at("clear_message").get<std::string>();
  else if(!result_.value("fresh",false))summary="Waiting for printer status...";
  else if(result_.value("waiting_for_pullback",false))summary=result_.value("message","");
  else if(state=="pending"||state=="running")summary="Cancelling...";
  else {
   summary=state=="refused"?"Could not cancel the print.":"Cancellation could not be confirmed.";
  }
  if(!verified&&result_.value("fresh",false)&&(result_.value("restored",false)||(state!="pending"&&state!="running"))){
   const auto message=result_.value("message","");
   if(!message.empty())summary+="\n"+message;
  }
  // Stop point recorded by the backend. Appended to the existing summary label
  // so it wraps with the other lines; a malformed or oversized label is ignored.
  const auto stop_point=result_.value("receipt",Json::object()).value("stop_point",Json::object());
  if(stop_point.is_object()){
   const auto label=stop_point.value("label",Json());
   if(label.is_string()&&!label.get<std::string>().empty()&&label.get<std::string>().size()<=160)
    summary+="\nStopped at: "+label.get<std::string>();
  }
  if(actionable){
   if(action=="discard_saved_job")summary+="\nPress DISCARD to remove the saved resume point.";
   else summary+="\nPress FINISH to turn heaters off and clear the paused state.";
  }
  lv::text(summary_,summary);
  if(progress_.attached()){progress_.update({{"instruction",summary},{"steps",Json::array()}});stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(summary_,1);}
 }
public:
 std::function<bool()>stop,clear_cancelled;
 std::function<bool(const std::string&)>continue_saved, discard_saved;
 std::function<bool()>allow_close;
 std::function<bool()>review_retirement,refresh_retirement;
 std::function<void()>cancel_retirement;
 std::function<void()>show_retirement_result;
 std::function<bool(const std::string&)>confirm_retirement;
 std::function<bool(const std::string&)>review_resolution,confirm_resolution;
 bool active()const{return stock_object_valid(root_);}
 bool take_external_deletion(){const bool deleted=externally_deleted_;externally_deleted_=false;return deleted;}
 bool tracks(const std::string&id)const{return active()&&id_==id;}
 void close(){progress_.close();rendered_=false;externally_deleted_=false;actions_.clear();auto*p=root_;root_=screen_=stop_=review_=summary_=close_=title_=nullptr;id_.clear();if(stock_object_valid(p))stock_function<void(*)(void*)>(lv_obj_del)(p);}
 bool open(void*parent,const Json&result){
  close();if(!stock_object_valid(parent)||result.value("id","").empty())return false;
  const int full_w=stock_function<int(*)(void*)>(lv_obj_get_content_width)(parent),full_h=stock_function<int(*)(void*)>(lv_obj_get_content_height)(parent);
  if(full_w<400||full_h<280)return false;
  compact_=result.value("retirement_mode",false);
  const int w=compact_?std::min(full_w-48,704):full_w,h=compact_?260:full_h;
  dialog_x_=compact_?(full_w-w)/2:0;dialog_y_=compact_?(full_h-h)/2:0;dialog_h_=h;
  cancel_mode_=result.value("kind","")=="print_cancel";
  screen_=stock_function<void*(*)(void*)>(lv_disp_get_scr_act)(nullptr);id_=result.at("id");
  root_=stock_function<void*(*)(void*)>(lv_obj_create)(parent);stock_dialog_backdrop(root_);lv::place_aligned(root_,0,0,full_w,full_h);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(root_,lv::theme::card,0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(root_,compact_?0:255,0);
  if(compact_){auto*card=stock_function<void*(*)(void*)>(lv_obj_create)(root_);stock_dialog_backdrop(card);
   lv::place_aligned(card,dialog_x_,dialog_y_,w,h);
   stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(card,lv::theme::card,0);
   stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(card,255,0);
  }
  if(!stock_function<void*(*)(void*,void(*)(void*),int,void*)>(lv_obj_add_event_cb)(root_,&deleted,33,this)){close();return false;}
  title_=label(root_,"",dialog_x_+(compact_?16:12),dialog_y_+8,compact_?w-32:w-430,compact_?36:32);
  if(compact_){close_=button("CLOSE",w-360);review_=button("REVIEW",result.value("saved_print_offer",false)?std::max(0,w-540):w-232);stop_=button("STOP",w-180);}
  else {actions_.attach(root_,w-6,dialog_y_);actions_.pressed=[this](const std::string&id){press(id);};}
  auto*rule=stock_function<void*(*)(void*)>(lv_obj_create)(root_);stock_dialog_backdrop(rule);lv::place_aligned(rule,dialog_x_+12,dialog_y_+48,w-24,1);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(rule,0xff606060U,0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(rule,255,0);
  auto*body=stock_function<void*(*)(void*)>(lv_obj_create)(root_);stock_dialog_backdrop(body);lv::place_aligned(body,dialog_x_+(compact_?16:8),dialog_y_+(compact_?64:56),w-(compact_?32:16),compact_?h-144:h-64);
  stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(body,16);stock_function<void(*)(void*,int)>(lv_obj_set_scroll_dir)(body,12);
  summary_=label(body,"",8,0,w-(compact_?64:48),-1);stock_function<void(*)(void*,int)>(lv_label_set_long_mode)(summary_,0);
  // Stock popup dismissal hides this shared overlay before handing off.
  // Reveal it only after our opaque managed panel has been constructed.
  stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag)(parent,1);
  if(!compact_)progress_.attach(body,0,0,w-16,h-64);
  update(result);return true;
 }
 void update(const Json&result){
  if(!active())return;
  if(screen_!=stock_function<void*(*)(void*)>(lv_disp_get_scr_act)(nullptr)){close();return;}
  if(result.value("id","")!=id_)return;
  if(cancel_mode_&&result.value("clear_complete",false)){close();return;}
  // Identical syncs must not invalidate text/layout or compete with input.
  // Check screen lifetime first; a new screen still closes this panel.
  if(rendered_&&result==result_)return;
  rendered_=true;result_=result;const auto resolution=result.value("resolution",Json::object());
  if(result.value("saved_print_offer",false)){
   lv::text(title_,"Saved print");
   lv::text(summary_,result.value("message",""));
   const auto fresh=result.value("fresh",false);
   const auto can_continue=fresh&&result.value("can_continue",false);
   slots_[close_slot]=Slot("CLOSE");
   slots_[review_slot]=Slot("DISCARD",true,fresh);
   slots_[stop_slot]=Slot("CONTINUE",can_continue,can_continue);
   render();return;
  }
  if(cancel_mode_){update_cancel();return;}
  const bool confirm=can_confirm();const bool discard=can_review()&&!confirm;
  const bool retiring=result.value("retirement_mode",false);const auto retire_action=retirement_action();
  const bool recovery_refused=retiring&&result.value("state","")=="refused"
   &&result.value("retirement",Json::object()).value("state","")!="complete";
  lv::text(title_,retiring&&!recovery_refused?"Discard PLR":cancel_mode_?"Cancel print":"Power Loss Recovery (PLR)");
  const bool refused_selection=!retiring&&result.value("state","")=="refused"&&result.value("receipt",Json::object()).empty();
  const bool cancelled_early=!retiring&&result.value("state","")=="cancelled"&&result.value("before_execution",false);
  const char*close_text=cancelled_early?"DONE":refused_selection?"BACK":retiring&&!recovery_refused&&retire_action=="DISCARD"?"CANCEL":"CLOSE";
  slots_[close_slot]=Slot(close_text);
  const bool ready=retiring?retire_action=="DISCARD":confirm||discard||can_stop();
  const char*action=retiring?(retire_action.empty()?"DISCARD":retire_action.c_str()):confirm?"CONFIRM":discard?"DISCARD":"STOP";
  slots_[stop_slot]=Slot(action,!retiring||retire_action=="DISCARD",ready);
  // Read-only resolution runs automatically; expose only actionable choices below.
  slots_[review_slot]=Slot("REVIEW",false);
  if(!retiring&&(resolution.contains("choices")||!confirm)){
   const bool use=!resolution_choice("reconcile").empty(),discard_ready=!resolution_choice("abandon").empty();
   slots_[review_slot]=Slot("USE SAVED",use);
   slots_[stop_slot]=Slot(discard_ready?"DISCARD":"STOP",discard_ready||can_stop(),discard_ready||can_stop());
  }
  render();
  const auto retirement=result.value("retirement",Json::object());
  const auto phase=retiring?retirement.value("state",result.value("state","unknown")):result.value("state","unknown");
  const bool failed=phase=="failed"||phase=="refused"||phase=="unknown"||phase=="stopped";
  std::string summary;
  // A recorded terminal outcome is history, not a grant to act on stale status.
  // Keep it visible while live observations recover; action gates above stay fresh.
  if(cancelled_early)summary="Recovery cancelled before preparation; nothing moved or heated.";
  else if(retiring&&phase=="complete")summary="Saved print discarded.";
  else if(!retiring&&phase=="complete")summary="PLR complete.";
  else if(!retiring&&phase=="abandoned")summary="Saved PLR discarded.";
  else if(!result.value("fresh",false))summary="Waiting for printer status...";
  else if(retiring){
   if(phase=="complete")summary="Saved print discarded.";
   else if(phase=="reviewed")summary="Discard the saved print? It will no longer be resumable.";
   else if(failed)summary="Could not confirm the saved print was discarded.";
   else summary="Checking saved print...";
  }else{
   if(phase=="complete")summary="PLR complete.";
   else if(phase=="abandoned")summary="Saved PLR discarded.";
   else if(phase=="printing")summary="Print resumed.";
   else if(phase=="paused")summary="Print paused.";
   else if(refused_selection)summary="PLR could not start.";
   else if(failed)summary="PLR stopped.";
   else summary="Power Loss Recovery in progress...";
  }
  if(recovery_refused){
   summary="PLR could not start.";
   const auto reason=result.value("message","");if(!reason.empty())summary+="\n"+reason;
   if(phase=="reviewed")summary+="\nDISCARD removes this saved PLR; CLOSE keeps it.";
  }
  if(failed&&result.value("fresh",false)&&!recovery_refused){
   const auto message=retiring?retirement.value("message",result.value("message","")):result.value("message","");
   if(!message.empty())summary+="\n"+message;
  }
  // Informational fallback from the automatic review after Continue. It does
  // not add an acknowledgment step or alter the operation's available actions.
  const auto fan_warnings=result.value("review",Json::object()).value("fan_warnings",Json::array());
  if(!retiring&&fan_warnings.is_array()&&std::any_of(fan_warnings.begin(),fan_warnings.end(),[](const Json&warning){return warning.is_string()&&!warning.get<std::string>().empty();}))
   summary+="\nOptional cooling fans unavailable; their settings will not be restored.";
  if(!retiring&&!resolution_choice("reconcile").empty())
   summary+="\nUSE SAVED keeps the newer checkpoint without resuming the print.";
  if(!retiring&&!resolution_choice("abandon").empty())
   summary+="\nDISCARD removes the saved PLR.";
  const auto receipt=result.value("receipt",Json::object());auto stages=Json::array();
  if(retiring){
   const auto phase=retirement.value("state","");
   const bool reviewed=retirement.contains("request")||retirement.contains("receipt"),done=phase=="complete";
   stages.push_back({{"name","Checking saved print..."},{"state",reviewed?"complete":phase=="reviewing"?"running":"future"}});
   stages.push_back({{"name","Discard saved PLR"},{"state",done?"complete":phase=="pending"?"running":"future"}});
   stages.push_back({{"name","Verify archived result"},{"state",done?"complete":phase=="unknown"?"running":"future"}});
  }else if(!cancel_mode_&&!cancelled_early){
   const bool reviewed=!receipt.empty()||result.contains("review");
   const bool refused=result.value("state","")=="refused";
   stages.push_back({{"name",!reviewed&&refused?"review_blocked":"review"},
                     {"state",reviewed?"complete":refused?"failed":"running"}});
   if(reviewed&&receipt.empty())stages.push_back({{"name","await_preparation"},
                     {"state",refused?"failed":"running"}});
  }
  // Resolution verifies the terminal outcome; it does not claim the interrupted
  // execution stages ran. Replace that historical queue with the completed review.
  bool unfinished=false;for(const auto&stage:receipt.value("stages",Json::array()))
   if(stage.value("state","")!="complete")unfinished=true;
  if(cancel_mode_&&result.value("state","")=="complete"&&(resolution.value("state","")=="complete"||unfinished)){
   stages=Json::array({{{"name","Review interrupted cancellation"},{"state","complete"}},
                       {{"name","Verify cancellation resolved"},{"state","complete"}}});
  }else for(const auto&stage:receipt.value("stages",Json::array()))stages.push_back(stage);
  std::string temperature_text;
  const auto temperatures=result.value("temperatures",Json::object());
  for(const auto&stage:stages){
   const auto name=stage.value("name","");const auto state=stage.value("state","");
   if(name=="heating"&&state=="running")for(const auto&heater:temperatures.items()){
    const auto v=heater.value();if(!v.contains("temperature")||!v.contains("target")||!v["temperature"].is_number()||!v["target"].is_number())continue;
    const double current=v["temperature"],target=v["target"];
    std::string label;
    if(heater.key()=="heater_bed")label="Bed";
    else if(heater.key()=="extruder")label="Head 1";
    else if(heater.key().size()==9&&heater.key().compare(0,8,"extruder")==0&&heater.key()[8]>='1'&&heater.key()[8]<='3')label="Head "+std::to_string(heater.key()[8]-'0'+1);
    if(!label.empty()&&std::isfinite(current)&&std::isfinite(target)&&current>=-100&&current<=1000&&target>0&&target<=1000)
     TempField::append(temperature_text,label,int(std::round(current)),int(std::round(target)));
   }
  }
  lv::text(summary_,summary+(temperature_text.empty()?"":"\n"+temperature_text));
  if(progress_.attached()){
   const bool terminal=failed||phase=="complete"||phase=="abandoned"||phase=="printing"||phase=="paused";
   std::string details=summary;
   const std::string generic="Power Loss Recovery in progress...";
   if(!terminal&&details.compare(0,generic.size(),generic)==0){
    details.erase(0,generic.size());if(!details.empty()&&details[0]=='\n')details.erase(0,1);
   }
   progress_.update({{"heading",!terminal&&!cancel_mode_&&!retiring?plr_progress_detail(stages):std::string()},{"instruction",details},{"value",temperature_text},{"steps",terminal?Json::array():plr_progress_steps(stages)}});
   stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(summary_,1);
    return;
  }

 }
private:
 static void deleted(void*e)noexcept{auto*o=static_cast<StockRecoveryProgress*>(stock_function<void*(*)(void*)>(lv_event_get_user_data)(e));
  if(o&&stock_function<void*(*)(void*)>(lv_event_get_target)(e)==o->root_){o->externally_deleted_=true;o->root_=o->screen_=o->stop_=o->review_=o->summary_=o->close_=o->title_=nullptr;o->id_.clear();}}
 void compact_pressed(void*e){
  auto*target=stock_function<void*(*)(void*)>(lv_event_get_target)(e);
  press(target==stop_?"stop":target==review_?"review":"close");
 }
 void press(const std::string&id){
  if(!active())return;
  if(screen_!=stock_function<void*(*)(void*)>(lv_disp_get_scr_act)(nullptr)){close();return;}
  if(id=="close"){
   if(allow_close&&!allow_close())return;
   if(cancel_mode_){
    auto next=result_;
    if(next.value("clear_pending",false))return;
    if(cancel_verified()&&next.value("clearable",false)&&clear_cancelled&&clear_cancelled()){
     next["clearable"]=false;next["clear_pending"]=true;next["clear_message"]="Clearing cancelled job…";update(next);return;
    }
   }
   if(result_.value("retirement_mode",false)&&retirement_action()=="DISCARD"&&cancel_retirement)cancel_retirement();
   close();return;}
  auto next=result_;
  if(next.value("saved_print_offer",false)){
   if(!next.value("fresh",false))return;
   const auto file=next.value("file","");
   if(id=="stop"&&next.value("can_continue",false)&&continue_saved&&continue_saved(file))close();
   else if(id=="review"&&discard_saved&&discard_saved(file))close();
   return;
  }
  if(next.value("retirement_mode",false)){
   if(id=="review"&&next.value("retirement_previous",false)&&show_retirement_result){show_retirement_result();return;}
   if(id!="stop")return;
   const auto action=retirement_action();bool queued=false;
   if(action=="REVIEW"&&review_retirement)queued=review_retirement();
   else if(action=="DISCARD"&&confirm_retirement)queued=confirm_retirement(next.value("retirement",Json::object()).value("id",""));
   else if(action=="REFRESH"&&refresh_retirement)queued=refresh_retirement();
   if(queued){next["retirement"]["delivery_pending"]=true;update(next);}return;
  }
  if(!cancel_mode_&&next.value("resolution",Json::object()).contains("choices")){
   const auto choice=resolution_choice(id=="review"?"reconcile":"abandon");
   if(!choice.empty()&&confirm_resolution&&confirm_resolution(choice.value("id",""))){
    next["resolution"]["delivery_pending"]=true;update(next);
   }else if(id=="stop"&&can_stop()&&stop&&stop()){
    next["stop"]="queued";update(next);
   }
   return;
  }
  if(cancel_mode_&&id=="review")return;
  if(id=="review"){
   if(can_reconcile()&&review_resolution&&review_resolution("reconcile")){next["resolution"]={{"state","reviewing"},{"message","Checking PLR checkpoint"}};update(next);}return;
  }
  if(id=="stop"&&cancel_mode_&&can_stop()&&stop&&stop()){
   next["stop"]="queued";update(next);return;
  }
  if(cancel_mode_&&(!can_confirm()||cancel_verified()))return;
  if(can_confirm()){
   if(confirm_resolution&&confirm_resolution(next["resolution"].value("id",""))){next["resolution"]["state"]="pending";update(next);}return;
  }
  if(can_review()){
   if(review_resolution&&review_resolution(cancel_mode_?"resolve":"abandon")){next["resolution"]={{"state","reviewing"},{"message",cancel_mode_?"Reviewing cancellation cleanup":"Discarding saved PLR"}};update(next);}return;
  }
  if(can_stop()&&stop&&stop()){next["stop"]="queued";update(next);}
 }
};
}}
