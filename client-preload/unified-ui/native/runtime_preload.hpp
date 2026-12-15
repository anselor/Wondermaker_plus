// SPDX-License-Identifier: GPL-3.0-or-later
// Runtime auto-preload: opening the pages, saving each page on leaving it,
// RELEASE and LOAD G-code, Stop per path and the progress surface.
#pragma once
#include "runtime.hpp"
#include "klipper_error_text.hpp"
namespace wmp_ui { namespace native {
// The screen is free for the preload pages to open by themselves: nothing
// else of WM+ or the stock client is open, nothing is saving, and no print
// runs (a pause only for its own head; checked by the caller).
inline bool Runtime::preload_idle(const Json&data,bool requested){
 if(requested||active()||onboarding_||!stock_edit_receipt_.empty()||!preload_move_.empty()||stock_identity_.active()||
    solid_colour_.modal()||home_active_||stock_calibration_reserved()||calibration_run_open()||
    running_now_view_.dialog_shown()||running_now_view_.list_shown()||pause_prompt_.active()||
    openace_activity_.active()||print_preparation_.owns()||!data.value("fresh",false))return false;
 if(stock_filament_.visible()&&(stock_filament_.ace_controls().modal_active()||stock_filament_.import_active()))return false;
 // A stock popup or picker on the top layer.
 auto*top=stock_function<void*(*)(void*)>(lv_disp_get_layer_top)(nullptr);
 if(lv::valid(top)){
  const auto count=stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt)(top);
  for(unsigned i=0;i<count;++i){auto*child=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(top,int(i));if(lv::valid(child)&&!lv::has_hidden_flag(child))return false;}
 }
 return true;
}
inline bool Runtime::open_preload(const std::string&head){
 if(!preload_.open_at(head))return false;
 if(!(stock_filament_.visible()&&ace_mode_active_&&!tool_mode_active_)){preload_navigate_=true;preload_wait_=0;request(7);}
 return true;
}
inline void Runtime::update_preload(const Json&data,bool requested){
 auto&view=stock_filament_.ace_controls();
 if(data.value("fresh",false)){
  // Only a new status publication can change the preload heads; observing
  // copies the status, so an unchanged tick skips it (WM-76: 4.5 ms a tick).
  const auto fresh=gui_status_.changed()?preload_.observe(data):std::vector<std::string>();
  std::deque<std::pair<std::string,std::string>>replies;
  {std::lock_guard<std::mutex>lock(mutex_);replies.swap(preload_replies_);}
  for(const auto&reply:replies)preload_.refused(reply.first,reply.second);
  // A page saved on leaving: move on once the save was accepted; a refused
  // or unconfirmed save keeps the page, which shows why.
  if(!preload_move_.empty()&&stock_edit_receipt_.empty()){
   const auto move=preload_move_;preload_move_.clear();
   if(!preload_save_receipt_.empty()&&preload_saved_==preload_save_receipt_)preload_move(move);
   preload_save_receipt_.clear();preload_saved_.clear();
  }
  if(!fresh.empty()&&!preload_.open()&&preload_idle(data,requested)){
   const auto job=data.value("job",Json::object()).value("state","");
   auto paused=data.value("paused_filament",Json::object()).value("head","");
   if(paused.empty())paused=data.value("openace_pause_attention",Json::object()).value("head","");
   for(const auto&head:fresh){
    if(job=="printing"||(job=="paused"&&head!=paused))continue;
    open_preload(head);break;
   }
  }
 }
 const bool on_page=stock_filament_.visible()&&ace_mode_active_&&!tool_mode_active_;
 if(preload_.open()){
  if(preload_navigate_){
   if(on_page)preload_navigate_=false;
   else if(++preload_wait_>40){preload_navigate_=false;preload_.close();}
  }else if(!on_page)preload_.close(); // the person switched tabs
 }
 const auto page=on_page?preload_.page():PreloadPage();
 if(page.on){
  const auto source="external:"+page.head;
  if(!view.loading()||view.selected_source().value("id","")!=source){view.discard_drafts();view.open_load(source);}
  view.preload(view.selected_source().value("id","")==source?page:PreloadPage());
 }else if(view.preload_page().on){
  view.preload(PreloadPage());
  if(on_page&&view.loading())view.discard_drafts();
 }
 const auto notice=preload_.take_notice();
 if(!notice.empty()&&on_page)stock_filament_.message(notice);
 preload_.render(on_page?surface::tab_pane(stock_filament_.content()):surface::Area());
 if(preload_.signature()!=running_preload_)update_running_now(data);
}
inline void Runtime::preload_action(const std::string&id){
 const auto page=preload_.page();
 if(!page.on)return;
 if(id=="preload-release"){
  if(page.releasing||page.fed)return;
  if(preload_send("release:"+page.head,"WMP_PRELOAD_RELEASE HEAD="+std::string(1,page.head[1])))preload_.releasing(page.head);
  return;
 }
 if(id=="preload-next")preload_leave("next");
 else if(id=="preload-previous")preload_leave("previous");
 else if(id=="preload-load")preload_leave("load");
}
// Leaving a page saves its identity through the editor's save; an unchanged
// page moves on at once. A page whose edit cannot be saved stays, with its
// draft and the reason on the page.
inline void Runtime::preload_leave(const std::string&move){
 if(!preload_move_.empty())return;
 auto&view=stock_filament_.ace_controls();
 const auto refuse=[&](const std::string&why){preload_.refused("",why);reject_action("preload",why);};
 if(!stock_edit_receipt_.empty()){refuse("Wait for the filament settings to finish saving.");return;}
 if(view.draft_changed()){
  if(!view.identity_ready()){refuse(view.identity_reason());return;}
  save_ace_identity();
  if(stock_edit_receipt_.empty()){preload_.refused("",stock_filament_.message_text());return;} // refused at once
  preload_move_=move;preload_save_receipt_=stock_edit_receipt_;preload_saved_.clear();
  return;
 }
 if(move!="previous"&&!view.preload_ready(move=="load")){refuse(view.identity_reason());return;}
 preload_move(move);
}
inline void Runtime::preload_move(const std::string&move){
 if(move!="load"){preload_.move(move);return;}
 const auto heads=preload_.load_heads();if(heads.empty())return;
 std::string list;for(const auto&head:heads)list+=(list.empty()?"":",")+head;
 if(!preload_send("load","WMP_PRELOAD_LOAD HEADS="+list))return;
 preload_.load_sent(heads);
 auto&view=stock_filament_.ace_controls();view.preload(PreloadPage());view.discard_drafts();
}
// One script at a time on the command transport, in the order pressed.
// Klipper's refusal comes back as written.
inline bool Runtime::preload_send(const std::string&kind,const std::string&script){
 if(!command_worker_||!command_http_){reject_action("preload","The printer did not take the command. Try again.");return false;}
 {std::lock_guard<std::mutex>lock(mutex_);preload_scripts_.push_back({kind,script});}
 return command_worker_->submit(2,[this]{
  for(;;){
   std::pair<std::string,std::string> next;
   {std::lock_guard<std::mutex>lock(mutex_);if(preload_scripts_.empty())return;next=preload_scripts_.front();preload_scripts_.pop_front();}
   std::string why;
   try{
    const auto reply=Json::parse(command_http_->post("/printer/gcode/script",Json{{"script",next.second}}.dump()));
    if(reply.contains("error"))why=reply.at("error").is_object()?klipper_error_text(reply.at("error").value("message","")):std::string("The printer refused the command.");
    if(reply.contains("error")&&why.empty())why="The printer refused the command.";
   }catch(...){why="The printer did not confirm the command. Check the head.";}
   if(!why.empty()){std::lock_guard<std::mutex>lock(mutex_);preload_replies_.push_back({next.first,why});}
  }
 });
}
}}
