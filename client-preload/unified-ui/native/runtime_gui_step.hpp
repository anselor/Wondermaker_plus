// SPDX-License-Identifier: GPL-3.0-or-later
// Runtime per-tick GUI step.
#pragma once
#include "runtime.hpp"
namespace wmp_ui { namespace native {
inline void Runtime::gui_step()noexcept {
 // First and on its own: a held vendor worker depends on this every tick.
 PerfLaps laps; // WM-76 timing only (screen_perf.hpp)
 try{scrub_.tick(calibration_status_.result_shown());}catch(...){}
 laps.lap(Perf::scrub);
 try{stock_home_refreshed();}catch(...){}
 laps.lap(Perf::home);
 try {
  const bool filament_visible=stock_filament_.visible();
  const auto&gui_data=gui_snapshot();
  // Any touch while an alert is active acks it (attention_signal.hpp).
  try{attention_.tick(gui_data);}catch(...){}
  const bool filament_opened=filament_visible&&!filament_was_visible_;
  filament_was_visible_=filament_visible;
  filament_details_needed_.store(filament_visible||filament_procedure_.visible()||nozzle_editor_.visible());
  ace_editor_needed_.store(filament_visible&&stock_filament_.ace_controls().editor_lookup_needed());
  preview_details_needed_.store(stock_preview_.active()||usb_preview_.active()||!pending_preview_.empty());
  std::string maintenance_reason;
  {std::lock_guard<std::mutex>lock(mutex_);maintenance_reason.swap(maintenance_refusal_);}
  if(!maintenance_reason.empty()){
   auto*layer=stock_function<void*(*)(void*)>(lv_disp_get_layer_sys)(nullptr);
   maintenance_notice_.show(surface::tab_pane(layer),maintenance_reason);
  }
  {std::string refusal;{std::lock_guard<std::mutex>lock(mutex_);refusal.swap(openace_refusal_);}
   if(!refusal.empty()&&!openace_command_error_shown(gui_data,refusal,filament_visible)){
    auto*layer=stock_function<void*(*)(void*)>(lv_disp_get_layer_sys)(nullptr);
    openace_activity_.refusal(surface::tab_pane(layer),refusal);
   }}
  if(factory_reset_refused_.exchange(false)&&!factory_reset_notice_.active()){
   auto*layer=stock_function<void*(*)(void*)>(lv_disp_get_layer_sys)(nullptr);
   factory_reset_notice_.show(surface::tab_pane(layer),"To factory reset, first uninstall WM+ with the installer, then use Factory Reset. No settings or files were changed.");
  }

  if(factory_command_refused_.exchange(false)&&!factory_reset_notice_.active()){
   auto*layer=stock_function<void*(*)(void*)>(lv_disp_get_layer_sys)(nullptr);
   std::string why;{std::lock_guard<std::mutex>lock(mutex_);why.swap(factory_command_reason_);}
   factory_reset_notice_.show(surface::tab_pane(layer),why.empty()?"Factory action context changed; no trigger command was sent.":why);
  }
  laps.lap(Perf::notices);
  if(cancel_worker_){
   auto receipt=cancel_worker_->result();
   const auto resolution=cancel_resolution_worker_?cancel_resolution_worker_->result():Json::object();
   const auto record=resolution.value("cancel",Json::object());
   const bool held=record.value("state","")=="unknown"&&!record.value("id","").empty();
   (void)cancel_progress_.take_external_deletion(); // A dismissed result does not reserve the screen.
   bool show=show_cancel_.exchange(false);

   // A new explicit Stop owns its own result panel. Older saved cancellation
   // records (including stale fallbacks) cannot consume that opening request
   // or overwrite the visible newer identity while status catches up.
   const auto receipt_id=receipt.value("id","");
   const bool showing_newer=!receipt_id.empty()&&receipt_id!=record.value("id","")&&
    (show||cancel_progress_.tracks(receipt_id));
   if(!showing_newer&&resolution.value("available",false)&&(held||(record.value("id","")==cancel_hold_view_.value("id","")
      &&(receipt.value("id","").empty()||receipt.value("id","")==record.value("id",""))))&&!record.value("id","").empty()){
    const auto key=resolution.value("session","")+":"+record.value("id","");
    // Retain completed cleanup across late snapshots, but never across a new
    // backend session or a different cancellation identity.
    const bool completed=cancel_hold_session_==resolution.value("session","")
     &&cancel_hold_view_.value("state","")=="complete"
     &&cancel_hold_view_.value("id","")==record.value("id","")
     &&cancel_hold_view_.value("session","")==record.value("session","")
     &&cancel_hold_view_.value("file","")==record.value("file","");
    receipt=completed?cancel_hold_view_:record;receipt["fresh"]=true;cancel_hold_view_=receipt;
    cancel_hold_session_=resolution.value("session","");
    if(held&&key!=cancel_hold_shown_){show=true;cancel_hold_shown_=key;}
   }else if(!showing_newer&&!resolution.value("available",false)&&cancel_progress_.tracks(cancel_hold_view_.value("id",""))){
    receipt=cancel_hold_view_;receipt["fresh"]=false;
   }
   auto display=receipt;display["kind"]="print_cancel";display["receipt"]=receipt;
   display["resolution"]=resolution;
   display["resolution_available"]=resolution.value("available",false)&&record.value("id","")==receipt.value("id","");
   // A Stop the person pressed here closes silently once the print has
   // stopped, clearing the cancelled job so Home returns to idle. Failures
   // and cancels the person did not start keep their panel.
   const bool own_stop=!receipt_id.empty()&&display.value("id","")==receipt_id&&receipt_id.compare(0,5,"stop-")==0;
   if(own_stop&&display.value("state","")=="complete"){
    if(silent_stop_id_!=receipt_id&&receipt.value("clearable",false)&&cancel_worker_->request_clear())silent_stop_id_=receipt_id;
    if(cancel_progress_.tracks(receipt_id))cancel_progress_.close();
   }else{
    if(show){
     if(!cancel_progress_.tracks(display.value("id","")))
      if(!cancel_progress_.open(stock_function<void*(*)(void*)>(lv_disp_get_layer_top)(nullptr),display)&&held)cancel_hold_shown_.clear();
    }
    cancel_progress_.update(display);
   }
   if(cancel_progress_.active()&&cancel_resolution_worker_)cancel_resolution_worker_->auto_review();
  }
  if(recovery_worker_){
   auto result=recovery_worker_->result();const auto resolution=resolution_worker_->result();
   const auto attempt=resolution.value("attempt",Json::object());const auto state=attempt.value("state","");
   bool show=show_recovery_.exchange(false);
   const auto attempt_request=attempt.value("request",Json::object());
   const bool held=state=="unknown"||state=="stopped";
   // Stock warnings clean the shared top layer. That is not an operator CLOSE
   // and must not permanently dismiss an unresolved recovery notice.
   if(recovery_progress_.take_external_deletion()){
    if(held)recovery_hold_shown_.clear();
    saved_print_offer_shown_.clear();
   }
   const bool retained=!recovery_hold_view_.empty()&&attempt_request==recovery_hold_view_.value("receipt",Json::object()).value("request",Json::object());
   const auto selected_recovery=result.value("id","");
   const bool new_recovery=!selected_recovery.empty()&&
    selected_recovery!=attempt_request.value("id","")&&
    (show||recovery_progress_.tracks(selected_recovery));
   if(!new_recovery&&resolution.value("available",false)&&(held||retained)){
    const auto key=resolution.value("session","")+":"+attempt_request.value("id","");
    if(held&&key!=recovery_hold_shown_){show=true;recovery_hold_shown_=key;}
    if(!result.value("fresh",false)||result.value("id","").empty()||result.value("receipt",Json::object()).value("request",Json::object())!=attempt_request){
     // A held attempt takes precedence over new selection. After it resolves,
     // retain its final display until a genuinely new recovery is selected.
     if(held||result.value("id","").empty()||!result.value("fresh",false)){
      if(retained&&recovery_hold_view_.value("id","")==key&&recovery_display_terminal(recovery_hold_view_.value("state",""))){
       result=recovery_hold_view_;result["fresh"]=true;
      }else result={{"id",key},{"fresh",true},{"state",recovery_display_state(attempt)},{"receipt",attempt},{"message",attempt.value("error","")}};
      recovery_hold_view_=result;
     }
    }
   }else if(!new_recovery&&!resolution.value("available",false)&&recovery_progress_.tracks(recovery_hold_view_.value("id",""))){
    result=recovery_hold_view_;result["fresh"]=false;
   }
   result["resolution"]=resolution;
   result["resolution_available"]=resolution.value("available",false)&&attempt.value("request",Json::object())==result.value("receipt",Json::object()).value("request",Json::object());
   const auto retirement=retirement_worker_->result();
   const auto blocked_reason=blocked_recovery_reason_.load();
   if(blocked_reason&&!held){
    result={{"id","blocked_recovery_"+std::to_string(blocked_reason)},
     {"state",blocked_reason==3?"review":"refused"},{"fresh",retirement.value("available",false)},
     {"message",blocked_reason==3?"Review the saved print before discarding recovery. Closing this review keeps the saved print.":blocked_reason==2?"This legacy checkpoint has no managed job record. Recovery cannot continue. Original records are unchanged.":
      "The saved file or checkpoint selection is missing or changed. Recovery cannot continue. Original records are unchanged."}};
   }
   const auto invalid=retirement.value("restore_error","");
   if(!invalid.empty()&&retirement.value("available",false)){
    const auto key="invalid_recovery_"+retirement.value("session","");
    if(recovery_invalid_view_.value("id","")!=key)show=true;
    result={{"id",key},{"state","refused"},{"message",invalid},{"fresh",true}};
    recovery_invalid_view_=result;
   }else if(result.value("id","").empty()&&!recovery_invalid_view_.empty()){
    result=recovery_invalid_view_;result["fresh"]=retirement.value("available",false);
   }
   // Use this GUI tick's publication so recovery cannot consume its change flag.
   const auto&live=gui_data;
   const auto offer=live.value("saved_print_offer",Json::object());
   const auto job_state=live.value("job",Json::object()).value("state","");
   const bool offer_current=!offer.empty()&&live.value("fresh",false)&&(job_state=="idle"||job_state=="complete");
   if(offer.empty()&&live.value("fresh",false)){
    if(recovery_progress_.tracks(saved_print_offer_shown_))recovery_progress_.close();
    saved_print_offer_shown_.clear();
   }else if(!offer_current&&recovery_progress_.tracks(saved_print_offer_shown_)){
    result={{"id",saved_print_offer_shown_},{"saved_print_offer",true},{"retirement_mode",true},
     {"fresh",false},{"message","Waiting for printer status..."}};
   }
   if(offer_current&&!held&&!show&&!blocked_reason){
    const auto file=offer.value("file","");
    const auto key="saved-print:"+retirement.value("session","")+":"+file;
    const bool retry=result.value("state","")=="refused"&&!recovery_progress_.active();
    if(retirement.value("available",false)&&(recovery_progress_.tracks(key)
         ||(!recovery_progress_.active()&&(saved_print_offer_shown_!=key
            ||(retry&&saved_print_offer_retry_!=result.value("id","")))))){
     show=!recovery_progress_.tracks(key);
     if(show){
      saved_print_offer_shown_=key;
      if(retry)saved_print_offer_retry_=result.value("id","");
     }
     result={{"id",key},{"saved_print_offer",true},{"retirement_mode",true},{"fresh",true},
      {"can_continue",offer.value("continue",false)},{"file",file},
      {"message",file.empty()?"This saved print cannot be continued.":file}};
    }
   }
   recovery_display_id_=result.value("id","");
   const bool retire_candidate=blocked_reason==3&&!held&&result.value("receipt",Json::object()).empty();
   if(retire_candidate||(retirement_view_id_==recovery_display_id_&&!retirement_view_id_.empty())){
    result["retirement_mode"]=true;
    if(retirement_view_id_==recovery_display_id_)result["retirement"]=retirement;
    else {
     result["retirement"]={{"available",retirement.value("available",false)}};
     result["retirement_previous"]=retirement.value("available",false)&&retirement.value("restored",false);
    }
   }
   if(show&&!recovery_progress_.tracks(result.value("id",""))){
    auto*top=stock_function<void*(*)(void*)>(lv_disp_get_layer_top)(nullptr);
    // Startup can publish the hold before LVGL has sized its overlay. A
    // failed presentation must not consume the one-time restored-hold notice.
    if(!recovery_progress_.open(top,result)){
     if(held)recovery_hold_shown_.clear();
     if(result.value("saved_print_offer",false)){saved_print_offer_shown_.clear();saved_print_offer_retry_.clear();}
    }
   }
   const bool was_active=recovery_progress_.active();
   if(was_active&&!result.value("saved_print_offer",false)&&result.value("retirement_mode",false)&&retirement_worker_->auto_read())
    retirement_view_id_=recovery_display_id_;
   if(was_active&&!result.value("retirement_mode",false)&&result.value("resolution_available",false))
    resolution_worker_->auto_read();
   recovery_progress_.update(result);
   // Stock startup changes the active screen after initialization. The panel
   // closes on that transition; present the unresolved hold on the new screen.
   // An explicit CLOSE happened before this tick and must stay closed.
   if(was_active&&!recovery_progress_.active()){
    if(held)recovery_hold_shown_.clear();
    if(result.value("saved_print_offer",false))saved_print_offer_shown_.clear();
   }
   finish_native_continue(result,recovery_worker_->result().value("id",""));
   finish_native_discard(retirement);
  }
  laps.lap(Perf::recovery);
  {std::string message;{std::lock_guard<std::mutex>lock(mutex_);message.swap(off_message_);}if(!message.empty())stock_filament_.message(message);}
  if(gui_data.value("fresh",false)){
   const auto message=gui_data.value("recovery_tool_retry",Json::object()).value("message","");
   if(!message.empty()&&message!=recovery_tool_notice_){
    std::lock_guard<std::mutex>lock(mutex_);
    maintenance_refusal_=message;
   }
   recovery_tool_notice_=message;
  }

  if(printer_stopped(gui_data))yield_to_stopped_printer();
  if((home_active_&&(!home_terminal_||!clearance_ticket_.empty()||platform_stall_panel_||manual_raise_pending_))||gui_status_.changed())
   update_home(gui_data);
  raise_bed_.show(!home_active_&&gui_data.value("fresh",false)&&gui_data.value("bed_raise_available",false));
  laps.lap(Perf::home);
  auto snapshot=channel_.latest();int req=requested_.exchange(-1);
  const std::string service_action=req>=30&&req<=33?"nozzle":req>=20&&req<=27?(req<24?"load":"unload"):"";
  if(service_action=="nozzle"){
   nozzle_editor_.update(gui_data);
   auto*screen=stock_function<void*(*)(void*)>(lv_disp_get_scr_act)(stock_function<void*(*)()>(lv_disp_get_default)());
   nozzle_editor_.show(surface::tab_pane(screen),unsigned(req-30));
   return;
  }
  else if(!service_action.empty())req=1+(req-20)%4;
  // The shared backend publishes its latest receipt. Consume both UI owners'
  // terminal results even while their views are hidden, before another action
  // can replace that receipt.
  diagnostics_.update(gui_data);
  update_bed_level(gui_data);
  bed_temperature_.follow(gui_data);
  if(probe_editor_panel_.visible()){
   probe_editor_panel_.update(probe_editor_delivery(gui_data));
   if(probe_editor_worker_)probe_editor_worker_->auto_review();
  }
  laps.lap(Perf::controls);
  const bool awaiting_tool_result=!tool_receipt_.empty()||!stock_edit_receipt_.empty()||
   stock_filament_.ace_controls().adoption_unresolved();
  const bool refresh_controls=gui_status_.changed()||req>=0||calibration_flow_.blocked()||filament_opened;
  if(refresh_controls||awaiting_tool_result){
  const bool prepare_filament=filament_visible||req>=0;
  update_tool_view(gui_data,prepare_filament);
  if(prepare_filament||!stock_edit_receipt_.empty())update_stock_edit(gui_data);
  }
  laps.lap(Perf::filament);
  if(refresh_controls){
  update_stock_calibration(gui_data);
  update_identification(gui_data);
  const auto&calibration_data=gui_data;calibration_flow_.observe(calibration_data);
  if(calibration_flow_.needs_checkpoint(calibration_data)){
   calibration_flow_.sent(calibration_data);
   try{if(!calibration_sender_||!calibration_sender_(calibration_flow_.command()))calibration_flow_.send_failed();}
   catch(...){calibration_flow_.send_failed();}
  }
  const auto calibration_destination=calibration_flow_.complete(calibration_data);
  guide_calibration_status_.update(calibration_data,calibration_flow_.message());
  if(!calibration_destination.empty()){
   if(calibration_destination!="guide_calibrating_page")begin_onboarding();
   else if(stock_)stock_(calibration_destination.c_str());
  }
  laps.lap(Perf::calibration);
  auto*resume_popup=resume_progress_.preparation_popup(gui_data);
  const bool awaiting_resume=resume_request_waiting(gui_data);
  resume_progress_.update(gui_data,awaiting_resume);
  resume_progress_.update_automatic(gui_data,req<0&&!active()&&!onboarding_);
  laps.lap(Perf::resume);
#if defined(__aarch64__) && !defined(WMP_NATIVE_TEST)
  print_preparation_.update(gui_data,*reinterpret_cast<void*volatile*>(0x386ce30),resume_popup);
#else
  print_preparation_.update(gui_data,nullptr,resume_popup);
#endif
  laps.lap(Perf::preparation);
  openace_print_notice_.update(gui_data,req<0&&!active()&&!onboarding_);
  {
   // openACE activity the screen did not start: console, print or recovery.
   const auto activity=openace_activity(gui_data);std::string tracked;
   if(activity.is_object()&&filament_procedure_.tracks(activity.value("id",""),activity.value("head","")))tracked=activity.value("id","");
   // Not over another screen dialog or a calibration run (its own tool changes).
   // A Load/Unload dialog left open on its result does not hold it back.
   // Print preparation shows a start-up load in its own step list.
   const bool dialog=print_preparation_.owns()||cancel_progress_.active()||recovery_progress_.active()||usb_preview_.active()||stock_preview_.active()||
    text_keyboard_.active()||nozzle_editor_.active()||(filament_procedure_.active()&&!filament_procedure_.finished());
   openace_activity_.update(gui_data,req<0&&!onboarding_&&!dialog&&!stock_calibration_reserved(),tracked);
  }
  laps.lap(Perf::openace);
  update_running_now(gui_data);
  pause_prompt_.update(gui_data,req<0&&!active()&&!onboarding_&&!machine_busy(gui_data)&&stock_edit_receipt_.empty()&&
    !stock_identity_.active()&&!awaiting_resume&&gui_data.value("openace_resuming","").empty());
  }
  update_dock_rehome(gui_data,req<0&&!active()&&!onboarding_&&!machine_busy(gui_data)&&stock_edit_receipt_.empty());
  laps.lap(Perf::running);
  update_preload(gui_data,req>=0);
  laps.lap(Perf::preload);
  {// The scrub changes stage without a status publication (taps, its worker).
   bool shown=false;const auto scrub=scrub_.running_now(&shown);
   if(scrub+(shown?" shown":"")!=running_scrub_)update_running_now(gui_data);
  }
  running_now_view_.update(running_now_,statusbar_?statusbar_():nullptr);
  laps.lap(Perf::running);
  if(req>=0){usb_preview_.close();stock_preview_.close();if(native_preview_session_)pending_preview_.clear();}
  update_usb_preview();update_stock_preview();
  laps.lap(Perf::previews);
  bool status_fresh=false,standalone_fresh=false,ace_fresh=false,standalone_known=false;
  {std::lock_guard<std::mutex>lock(mutex_);status_fresh=status_.fresh(ui_.now_ms());
   standalone_known=status_.received()>=0&&mode_of(status_.data()).standalone();
   standalone_fresh=status_fresh&&standalone_known;ace_fresh=status_fresh&&mode_of(status_.data()).openace();}
  // Recompose only the visible Filament page after a definitive ownership
  // change. Unknown/stale observations never imply openACE removal, and a
  // background status update must not navigate away from another stock page.
  if(req<0&&!tool_mode_active_&&stock_filament_.visible()&&
     (standalone_fresh||ace_fresh)&&filament_owner_openace_!=ace_fresh){
   stock_identity_.cancel();stock_picker_.close();temperature_keypad_.close();req=7;
  }
  // Both Filament modes use the stock constructor and head-card objects.
  // Identity editors retain the same stock Filament shell.
  // Do not turn a missing/stale observation into a replacement-screen fallback
  // or guess standalone ownership. Keep the current page; no delayed replay.
  if((req==7||(req>=1&&req<=4)||(req>=9&&req<=12))&&!status_fresh&&!standalone_known&&!(req==7&&onboarding_)){
   wmp_openace::screen_diagnostics().navigation_stale.fetch_add(1);navigation_refused("Printer status is unavailable; reconnect and reopen this page. No action was queued.");return;
  }
  if(req==7&&!standalone_known&&!ace_fresh&&!onboarding_){wmp_openace::screen_diagnostics().navigation_owner.fetch_add(1);navigation_refused("Printer control owner is unavailable; refresh before opening Filaments.");return;}
  if(!stock_filament_.visible())filament_refusal_notice_.close();
  if(req>=0){filament_refusal_notice_.close();temperature_keypad_.close();text_keyboard_.close();filament_procedure_.close();nozzle_editor_.close();}
  if(req==7){filament_owner_openace_=ace_fresh;ace_mode_active_=false;tool_mode_active_=false;stock_filament_.tool_mode(false);}
  if(req>=1&&req<=4){
   if(!stock_)return;
   tool_head_=unsigned(req-1);ace_mode_active_=false;tool_mode_active_=true;
   legacy_.management().deactivate();legacy_.material().deactivate();close();
   stock_filament_.tool_mode(true,tool_head_);stock_filament_.tool_data(gui_data,tool_step_,tool_targets_[tool_head_]);
   stock_("filament_page");stock_filament_.tick(true,true);
   if(!service_action.empty())tool_action(service_action);
   if(!pending_reopen_.empty())reopen_running();
   return;
  }
  if(req>=9&&req<=12){
   if(!standalone_fresh&&!ace_fresh)return;
   bool head_exists=false;for(const auto&head:gui_data.value("heads",Json::array()))
    if(head.value("id","")=="h"+std::to_string(req-9))head_exists=true;
   if(!head_exists){stock_filament_.message("This head is no longer configured.");return;}
   if(!stock_)return;
   legacy_.management().deactivate();legacy_.material().deactivate();
   if(ace_fresh||standalone_fresh){
    tool_head_=unsigned(req-9);tool_mode_active_=false;ace_mode_active_=true;
    stock_filament_.tool_mode(false);stock_filament_.identity_head(-1);
    stock_filament_.ace_mode(true,tool_head_);
    close();stock_("filament_page");stock_filament_.tick(true,true);
    if(!stock_filament_.ace_controls().open_head_identity("h"+std::to_string(tool_head_)))
     stock_filament_.message("Select a filament slot to edit for this head.");
    if(pending_external_load_=="h"+std::to_string(tool_head_)){stock_filament_.ace_controls().open_load("external:"+pending_external_load_);pending_external_load_.clear();}
    stock_filament_.ace_controls().source_origin(tool_head_);
    stock_filament_.tick(true,true);return;
   }
   ace_mode_active_=false;
   tool_mode_active_=false;stock_filament_.tool_mode(false);stock_filament_.identity_head(req-9);
   close();stock_("filament_page");stock_filament_.tick(true,true);return;
  }
  if(req==7){
   if(!stock_)return;
   legacy_.management().deactivate();legacy_.material().deactivate();
   tool_mode_active_=false;stock_filament_.tool_mode(false);
   ace_mode_active_=onboarding_||ace_fresh||standalone_fresh;stock_filament_.identity_head(-1);
   stock_filament_.clear_ace_filter();
   stock_filament_.ace_mode(ace_mode_active_,tool_head_);close();stock_("filament_page");stock_filament_.tick(true,true);return;
  }
  if(!nozzle_editor_.replacing(stock_filament_.content())){
   if(tool_mode_active_||ace_mode_active_)stock_filament_.tick(status_fresh,true);
   else stock_filament_.tick(standalone_fresh,standalone_fresh);
  }
  laps.lap(Perf::filament);
  if(req==0){close();return;}
  // Stock constructors/content adapters own all WM+ navigation. Retain the
  // installed recovery integration, but never create the prototype shell.
  if(snapshot)legacy_.tick(*snapshot);
 }catch(...){}

}
}}
