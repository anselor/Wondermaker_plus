// SPDX-License-Identifier: GPL-3.0-or-later
// Runtime construction, page callback wiring, worker installation and teardown.
#pragma once
#include "runtime.hpp"
namespace wmp_ui { namespace native {
inline Runtime::Runtime(wmp_openace::HttpPort&http,wmp_openace::NativeUi&ui,wmp_openace::UiChannel&channel)
 :http_(http),ui_(ui),channel_(channel),worker_(http,channel),legacy_(ui,channel,false),backend_(channel),native_backend_(backend_,standalone_),app_(native_backend_),stock_preview_(app_){
  install_hold_routes();
  print_preparation_.stop_without_fresh_status=[this]{return static_cast<bool>(cancel_worker_);};
  print_preparation_.stop=[this]{
   if(!route_print_cancel()&&calibration_sender_)calibration_sender_("CANCEL_PRINT");
  };
  identification_panel_.back=[this]{if(!identification_blocks_navigation()&&stock_)stock_("system_page");};
  identification_panel_.submit=[this]{submit_identification();};
  calibration_status_.back=[this]{leave_stock_calibration();};
  calibration_status_.cancel=[this]{request_calibration_cancel();};
  home_status_.cancel=[this]{request_calibration_cancel();};
  home_status_.done=[this]{if(home_terminal_){home_status_.close();home_active_=false;clearance_ticket_.clear();}};
  scrub_.cancel_requested=[this]{return request_calibration_cancel();};
  scrub_.host=[this]{return calibration_status_.page();};
  guide_calibration_status_.back=[this]{
   // Leave the result without declaring setup complete or cancelling motion.
   calibration_flow_=StockCalibrationFlow{};guide_calibration_status_.created(nullptr);
   requested_.store(-1);if(stock_)stock_("main_page");
  };
  pause_prompt_.review=[this](unsigned head){const auto data_view=stock_snapshot();const auto&data=*data_view;if(StockPausePrompt::eligible(data)&&paused_filament_for(data,"h"+std::to_string(head))){
   // Filament already held in the paused head: its preload page.
   if(preload_status(data).held("h"+std::to_string(head))&&open_preload("h"+std::to_string(head)))return;
   request_stock_service(head,true);}};
  pause_prompt_.unload=[this](unsigned head){const auto data_view=stock_snapshot();const auto&data=*data_view;if(StockPausePrompt::eligible(data)&&paused_filament_for(data,"h"+std::to_string(head)))request_stock_service(head,false);};
  pause_prompt_.resume=[this]{
   const auto data_view=stock_snapshot();const auto&data=*data_view;
   const bool paused=data.value("job",Json::object()).value("state","")=="paused";
   const bool openace=mode_of(data).live_openace()&&data.value("openace_pause_attention",Json()).is_object();
   // A hand-fed M600 pause resumes through the same path.
   const bool m600=paused_filament_for(data)&&data.value("paused_filament",Json::object()).value("filament_change",false);
   return paused&&(openace||m600)&&send_resume();
  };
  filament_procedure_.submit=[this](FilamentProcedureReview&review){
   auto data=*stock_snapshot();
   const auto operation=app_.operation();
   if(machine_busy(data)||operation.value("state","")=="pending"){
    const std::string refusal="Wait for the current operation to finish.";
    report_rejection("filament procedure",refusal);return Receipt{"","refused",refusal};
   }
   tool_busy_action_=review.action();tool_busy_head_=review.physical_head();
   try{
    const auto receipt=review.confirm(data,standalone_);
    tool_receipt_=receipt.id;if(receipt.state=="refused")stock_filament_.message(receipt.message);return receipt;
   }catch(...){
    tool_receipt_=standalone_.unresolved_request_id();
    stock_filament_.message("Load or unload may not have started.");throw;
   }
  };
  // Try again after a Load timed out waiting for filament: the same request
  // path as Load, HEAD and SOURCE from Klipper's retry offer, a new ID.
  filament_procedure_.retry=[this](const Json&offer){
   auto data=*stock_snapshot();
   if(machine_busy(data)||app_.operation().value("state","")=="pending"){
    const std::string refusal="Wait for the current operation to finish.";
    report_rejection("filament retry",refusal);return Receipt{"","refused",refusal};
   }
   const auto source=offer.value("source",Json());
   const Json arguments={{"head",offer.value("head","")},{"source",source.is_string()?source.get<std::string>():std::string()},{"job",data.value("job",Json::object())}};
   tool_busy_action_="load";tool_busy_head_=offer.value("head","");
   try{
    const auto receipt=standalone_.submit({"load",data.value("revision",""),data.value("owner",""),arguments});
    tool_receipt_=receipt.id;if(receipt.state=="refused")stock_filament_.message(receipt.message);return receipt;
   }catch(...){
    tool_receipt_=standalone_.unresolved_request_id();
    stock_filament_.message("Load may not have started.");throw;
   }
  };
  // LOAD on an Unload result while Klipper keeps the nozzle hot: the same
  // request path as a hand-fed Load of that head; this dialog then tracks it.
  filament_procedure_.load_after_unload=[this](const Json&offer){
   Receipt receipt;
   try{receipt=filament_procedure_.retry(offer);}catch(...){receipt={tool_receipt_,"unknown","Load may not have started."};}
   auto data=*stock_snapshot();
   if(receipt.state=="refused"){stock_filament_.message(receipt.message);return;}
   filament_procedure_.open_tracking(stock_filament_.content(),data,offer.value("head",""),"load",receipt);
  };
  // DONE while the nozzle is kept hot: Klipper turns the heater off.
  filament_procedure_.end_unload_hold=[this]{
   if(!command_worker_||!command_http_)return;
   (void)command_worker_->submit(3,[this]{try{(void)command_http_->post("/printer/gcode/script",Json{{"script","WMP_UNLOAD_HOLD_END"}}.dump());}catch(...){}});
  };
  diagnostics_.send=[this](const std::string&script){
   if(!command_worker_||!command_http_)return false;
   return command_worker_->submit(3,[this,script]{try{(void)command_http_->post("/printer/gcode/script",Json{{"script",script}}.dump());}catch(...){}});
  };
  filament_procedure_.stop_now=[this](const std::string&id){const bool sent=standalone_.stop_openace_now(id);if(sent&&manual_worker_)manual_worker_->notify();return sent;};
  running_now_view_.open=[this](const std::string&key){open_running(key);};
  running_now_view_.save=[this]{save_calibration();};
  running_now_view_.discard=[this]{discard_calibration();};
  preload_.stop=[this](const std::string&,const std::string&operation,bool now,bool openace){
   const bool sent=openace||now?!operation.empty()&&standalone_.stop_openace(operation,now):standalone_.stop_live_filament();
   if(sent&&manual_worker_)manual_worker_->notify();
   return sent;
  };
  // The diagnostics gcode path: command worker, POST /printer/gcode/script.
  openace_activity_.recover=[this](const std::string&script){
   if(!command_worker_||!command_http_)return false;
   return command_worker_->submit(3,[this,script]{try{(void)command_http_->post("/printer/gcode/script",Json{{"script",script}}.dump());}catch(...){}});
  };
  openace_activity_.stop=[this](const std::string&id,bool immediate){const bool sent=standalone_.stop_openace(id,immediate);if(sent&&manual_worker_)manual_worker_->notify();return sent;};
  filament_procedure_.cancel=[this](const std::string&id){const bool accepted=standalone_.cancel_operation(id);if(accepted&&manual_worker_)manual_worker_->notify();return accepted;};
  filament_procedure_.service=&filament_client_;
  filament_procedure_.wake_service=[this]{if(manual_worker_)manual_worker_->notify();};
  nozzle_editor_.submit=[this](const Json&args){const auto data_view=stock_snapshot();const auto&data=*data_view;return standalone_.submit({"save_nozzle",data.value("revision",""),data.value("owner",""),args});};
  stock_preview_.closed=[this](){pending_preview_.clear();};
  usb_preview_.copy=[this]{submit_usb_copy();};
  usb_preview_.review=[this](const std::string&path){
   const auto result=usb_worker_?usb_worker_->result(usb_origin_):Json::object();
   if(result.value("state","")!="copied"||result.value("destination","")!=path||!local_preview_)return;
   local_preview_(usb_parent_,path);
  };
  stock_filament_.import_controls().requested=[this](const std::string&action,const std::string&value){
   const auto data_view=stock_snapshot();const auto&data=*data_view;return standalone_.submit({"profile_import",data.value("revision",""),data.value("owner",""),{{"action",action},{"value",value}}});
  };
  stock_filament_.material_entry([this](unsigned head){return begin_stock_edit(head,"material");});
  stock_filament_.colour_entry([this](unsigned head){
   if(begin_stock_edit(head,"color")){
    std::string colour;
    for(const auto&source:stock_snapshot()->value("sources",Json::array()))if(source.value("head","")=="h"+std::to_string(head)&&external_source(source))colour=identity_display_text(source.value("identity",Json::object()),"color","");
    open_solid_colour(colour);
   }
   return false; // Consumed: never construct the vendor colour picker.
  });
  solid_colour_.cancelled=[this](){stock_picker_cancel();};
  solid_colour_.chosen=[this](const std::string&colour){
   if(stock_ace_edit_){
    if(!stock_identity_.active())return;
    auto&view=stock_filament_.ace_controls();
    const auto id=stock_identity_.draft().value("id","");
    if(stock_edit_field_=="color")view.colour_draft(id,colour);
    else if(stock_edit_field_.size()==13&&stock_edit_field_.compare(0,12,"extra-color-")==0&&stock_edit_field_.back()>='0'&&stock_edit_field_.back()<='3')
     view.additional_colour_draft(id,unsigned(stock_edit_field_.back()-'0'),colour);
   }else stock_identity_pick("color",colour);
  };
  stock_filament_.brand_controls().begin=[this](unsigned head){return begin_stock_edit(head,"brand");};
  stock_filament_.brand_controls().choose=[this](unsigned head,const std::string&value){
   if(!stock_filament_.import_active()&&!filament_procedure_.active()&&head==stock_edit_head_)stock_identity_pick("brand",value);
  };
  stock_filament_.finish_setup=[this](){finish_onboarding();};
  stock_filament_.select_tool=[this](unsigned head){tool_head_=head;if(ace_mode_active_)stock_filament_.ace_mode(true,head);else stock_filament_.tool_mode(true,head);};
  stock_filament_.ace_controls().filament_temperature_input=[this](int initial,const std::string&caption,std::function<bool(int)>commit){
   temperature_keypad_.open(stock_filament_.page(),initial,std::move(commit),caption);
  };
  stock_filament_.ace_controls().adopt=[this](const Json&candidate,const Json&context){return submit_adoption(candidate,context);};
  stock_filament_.ace_controls().adopt_configured=[this](const AceAdoption&draft){return submit_configured_adoption(draft);};
  stock_filament_.ace_controls().action=[this](const std::string&id){
   if(id.size()==10&&id.compare(0,9,"toolhead:")==0&&id[9]>='0'&&id[9]<='3')request(1+id[9]-'0');
   else if(id.compare(0,12,"load-source:")==0||id.compare(0,14,"unload-source:")==0){
    const bool unloading=id.compare(0,14,"unload-source:")==0;
    const auto source_id=id.substr(unloading?14:12);const auto data_view=stock_snapshot();const auto&data=*data_view;
    auto refuse=[&](const std::string&message,const std::string&detail){
     report_rejection(unloading?"overview unload":"overview load","source="+rejection_value(source_id)+"; "+detail);
     filament_refusal_notice_.show(stock_filament_.content(),message);
    };
    if(filament_procedure_.active()){refuse("Close the current filament dialog first.","A filament review or result dialog is already open.");return;}
    if(machine_busy(data)){refuse("Wait for the current operation to finish.","An operation is running.");return;}
    Json source;
    for(const auto&item:data.value("sources",Json::array()))if(item.value("id","")==source_id)source=item;
    if(!source.is_object()){refuse("This filament is no longer listed.","Source missing: "+rejection_value(source_id));return;}
    if(!data.value("fresh",false)){refuse("Waiting for the printer...","Printer status is not fresh.");return;}
    const auto slot=identity_display_text(source,"label","");
    if(!unloading&&!source.value("available",false)){
     refuse(ace_source(source)?(slot.empty()?std::string("This slot"):slot)+" is empty or its ACE is disconnected.":filament_head_label(source.value("head",""))+" is not available.",
      "Selected source available=false; head="+rejection_value(source.value("head","")));return;
    }
    if(!unloading&&external_source(source)){stock_filament_.ace_controls().open_load(source_id);return;}
    // Loading needs an empty head: the head's own sensor decides.
    if(!unloading)for(const auto&head:data.value("heads",Json::array()))if(head.value("id","")==source.value("head","")){
     const auto presence=head.value("loaded",Json::object());
     const bool sensed=presence.value("sensor_present",presence.value("state","")=="loaded");
     if(sensed&&!(presence.value("state","")=="in_transit"&&presence.value("load_allowed",false))&&
        !(ace_source(source)&&ModePolicy::swap(presence,source_id))){
      refuse("Unload "+filament_head_label(source.value("head",""))+" first.","Head sensor reports filament.");return;
     }
    }
    const bool opened=unloading?filament_procedure_.open(stock_filament_.content(),data,source.value("head",""),"unload"):
     filament_procedure_.open(stock_filament_.content(),data,source.value("head",""),"load",false,source_id);
    if(!opened){
     const auto why=filament_procedure_.open_failure();
     refuse(why.find('=')==std::string::npos&&!why.empty()?why:"The filament dialog could not open.",why);
    }
    stock_filament_.interaction_blocked(filament_procedure_.active());
   }
   else if(id=="adopt-name")begin_adoption_name();
   else if(id=="unit-name")begin_unit_rename();
   else if(id=="unit-save")save_unit_draft();
   else if(id=="mapping-refresh")refresh_unit_map();
   else if(id=="remove-confirm")remove_unit_draft();
   else if(id=="source-colour")begin_ace_colour();
   else if(id.size()==14&&id.compare(0,13,"extra-colour:")==0&&id.back()>='0'&&id.back()<='3')begin_ace_colour(id.back()-'0');
   else if(id=="source-save")save_ace_identity();
   else if(id.compare(0,8,"preload-")==0)preload_action(id);
   else if(id=="adopt-pending")stock_filament_.message("Registration outcome is pending; no repeat request will be sent.");
  };
  stock_filament_.tool_controls().action=[this](const std::string&action){tool_action(action);};
 }
inline void Runtime::enable_calibration_cancel(wmp_openace::HttpPort&transport){
 if(calibration_cancel_worker_)throw std::runtime_error("Calibration cancellation already configured");
 calibration_cancel_worker_.reset(new CalibrationCancelWorker(transport));
}
inline void Runtime::enable_probe_editor(wmp_openace::HttpPort&transport,wmp_openace::HttpPort&stop){
 if(probe_editor_worker_)throw std::runtime_error("Probe editor worker already configured");
 probe_editor_worker_.reset(new ProbeEditorWorker(transport,&stop));
}
inline void Runtime::enable_print_cancel(wmp_openace::HttpPort&transport){
 if(cancel_worker_)throw std::runtime_error("Cancel worker already configured");
 cancel_worker_.reset(new PrintCancelWorker(transport));
 cancel_progress_.clear_cancelled=[this](){return cancel_worker_->request_clear();};
 cancel_progress_.stop=[this]{return cancel_worker_->stop_pullback_now();};
}
inline void Runtime::enable_print_cancel_resolution(wmp_openace::HttpPort&transport){
 if(cancel_resolution_worker_)throw std::runtime_error("Cancellation resolution already configured");
 cancel_resolution_worker_.reset(new PrintCancelResolutionWorker(transport));
 cancel_progress_.review_resolution=[this](const std::string&){return cancel_resolution_worker_->review();};
 cancel_progress_.confirm_resolution=[this](const std::string&id){return cancel_resolution_worker_->confirm(id);};
}
inline void Runtime::enable_dryer(wmp_openace::HttpPort&transport){
 if(dryer_worker_)throw std::runtime_error("Dryer transport already configured");
 dryer_worker_.reset(new DryerWorker(transport));
 auto&controls=stock_filament_.ace_controls();
 // Dryer commands are G-code; during a start-up hold they are refused, not queued.
 controls.dryer_submit=[this](const std::string&unit,bool start,int temperature,int minutes){
  if(current_hold().is_object())return reject_action("dryer",hold_edit_refusal);
  return dryer_worker_->submit(unit,start,temperature,minutes);
 };
 controls.dryer_policy_submit=[this](const std::string&unit,const std::string&material,int minutes){
  if(current_hold().is_object())return reject_action("dryer",hold_edit_refusal);
  return dryer_worker_->submit(unit,true,0,minutes,material);
 };
 controls.dryer_result=[this](const std::string&unit){return dryer_worker_->result(unit);};
 controls.dryer_input=[this](bool temperature,int initial,std::function<bool(int)>commit){
  temperature_keypad_.open(stock_filament_.page(),initial,std::move(commit),
   temperature?"Dryer target temperature (C)":"Drying duration (hours)",temperature?3:4);
 };
}
inline void Runtime::enable_recovery(wmp_openace::HttpPort&command,wmp_openace::HttpPort&stop,wmp_openace::HttpPort&resolution){
 if(recovery_worker_)throw std::runtime_error("Recovery worker already configured");
 recovery_worker_.reset(new RecoveryWorker(command,stop));
 resolution_worker_.reset(new RecoveryResolutionWorker(resolution));
 retirement_worker_.reset(new RecoveryRetirementWorker(resolution));
 recovery_progress_.continue_saved=[this](const std::string&file){return select_recovery(2,file,"","","");};
 recovery_progress_.discard_saved=[this](const std::string&){
  if(!retirement_worker_||!retirement_worker_->review())return false;
  retirement_view_id_="blocked_recovery_3";
  blocked_recovery_reason_.store(3);show_recovery_.store(true);return true;
 };
 recovery_progress_.stop=[this]{return recovery_worker_&&recovery_worker_->stop();};
 recovery_progress_.review_resolution=[this](const std::string&action){return resolution_worker_->review(action);};
 recovery_progress_.confirm_resolution=[this](const std::string&id){return resolution_worker_->confirm(id);};
 recovery_progress_.review_retirement=[this]{
  if(!retirement_worker_->review())return false;
  retirement_view_id_=recovery_display_id_;return true;
 };
 recovery_progress_.confirm_retirement=[this](const std::string&id){return retirement_view_id_==recovery_display_id_&&retirement_worker_->confirm(id);};
 recovery_progress_.refresh_retirement=[this]{return retirement_view_id_==recovery_display_id_&&retirement_worker_->refresh();};
 recovery_progress_.cancel_retirement=[this]{retirement_worker_->cancel_review();retirement_view_id_.clear();};
 recovery_progress_.show_retirement_result=[this]{retirement_view_id_=recovery_display_id_;};
 recovery_progress_.allow_close=[this]{
  if(!native_discard_done_)return true;
  const auto r=retirement_worker_->result();
  // Closing a result is navigation, not cancellation or proof of completion.
  // Only the verified receipt below can acknowledge the vendor prompt.
  finish_native_discard(r);
  retirement_worker_->cancel_review();native_discard_done_=nullptr;
  blocked_recovery_reason_.store(0);retirement_view_id_.clear();return true;
 };
}
inline Runtime::~Runtime(){
 scrub_.shutdown();
 {std::lock_guard<std::mutex>lock(mutex_);selected_file_.clear();++preview_generation_;}
 for(auto*worker:{preview_worker_.get(),command_worker_.get(),off_worker_.get(),resume_pause_worker_.get()})if(worker)worker->request_stop();
 preview_worker_.reset();command_worker_.reset();off_worker_.reset();resume_pause_worker_.reset();
}
inline void Runtime::enable_background(wmp_openace::HttpPort&commands,wmp_openace::HttpPort&preview,wmp_openace::HttpPort&off){
 if(command_worker_)throw std::runtime_error("Background transports already configured");
 command_http_=&commands;preview_http_=&preview;off_http_=&off;
 command_worker_.reset(new BoundedWorker);preview_worker_.reset(new BoundedWorker);off_worker_.reset(new BoundedWorker);resume_pause_worker_.reset(new BoundedWorker);
}
inline void Runtime::enable_usb(wmp_openace::HttpPort&transport,const std::string&root){
 if(usb_worker_)throw std::runtime_error("USB worker already configured");
 usb_root_=root;usb_worker_.reset(new UsbCopyWorker(transport));
}
inline void Runtime::enable_manual_commands(wmp_openace::HttpPort&command,wmp_openace::HttpPort&stop){
 manual_worker_.reset(new ManualCommandWorker(standalone_,command,stop,&filament_client_));
}
}}
