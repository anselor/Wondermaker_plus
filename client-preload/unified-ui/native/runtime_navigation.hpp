// SPDX-License-Identifier: GPL-3.0-or-later
// Runtime page routing, stock page hooks, maintenance gating, identification and onboarding.
#pragma once
#include "runtime.hpp"
namespace wmp_ui { namespace native {
inline bool Runtime::initialize(){
 if(!(verified_=stock_profile_verified()))return false;
#if defined(__aarch64__)
 print_context_.bind(reinterpret_cast<volatile unsigned char*>(0x386ee0a),reinterpret_cast<volatile unsigned char*>(0x386ee09),reinterpret_cast<volatile unsigned char*>(0x386ea54));
 standalone_.print_context([this](const Json&o){return print_context_.prepare(o);},[this](const std::string&state){print_context_.settle(state);});
 print_context_ready_=true;
#endif
 return true;
}
inline void Runtime::request_factory_command_refusal()noexcept{
 try{auto reason=stock_maintenance_reason();if(reason.empty())reason="Factory action context changed before dispatch.";report_rejection("factory action",reason);std::lock_guard<std::mutex>lock(mutex_);factory_command_reason_=reason+" No trigger command was sent.";}
 catch(...){std::lock_guard<std::mutex>lock(mutex_);factory_command_reason_="Factory action could not verify current printer state. No command sent.";}
 factory_command_refused_.store(true);
}
inline void Runtime::open_tools(){
 unsigned head=tool_head_;
 for(const auto&item:stock_snapshot()->value("heads",Json::array())){
  const auto id=item.value("id","");
  if(item.value("mounting","")=="Mounted"&&id.size()==2&&id[0]=='h'&&id[1]>='0'&&id[1]<='3')head=unsigned(id[1]-'0');
 }
 request(int(head)+1);
}
inline void Runtime::request(int page){
 // Only integrated stock-page routes are accepted. In particular, old request
 // 8 must never revive the prototype's full-screen replacement preview.
 if(page==0||page==7||(page>=1&&page<=4)||(page>=9&&page<=12)){
  auto&d=wmp_openace::screen_diagnostics();d.navigation_page.store(page);d.navigation_at.store(ui_.now_ms());d.navigation_requests.fetch_add(1);
  requested_.store(page);
 }
}
inline bool Runtime::nozzle_navigation(const char*name){
 if(!name||std::strcmp(name,"nozzle_type_page")!=0)return false;
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 if(!data.value("fresh",false)){navigation_refused("Nozzle settings require current printer status. Refresh and reopen.");return true;}
 if(!mode_of(data).controlled()){navigation_refused("Nozzle settings are unavailable for owner="+rejection_value(data.value("owner",""))+".");return true;}
 if(active()){navigation_refused("Close the current dialog before opening nozzle settings.");return true;}
 if(settings_block_machine()){navigation_refused("Wait for the current settings write before opening nozzle settings.");return true;}
 const auto settings=data.value("nozzle_settings",Json::object());
 int head=-1;
 const auto mounted=data.value("attachment",Json::object()).value("head","");
 for(int i=0;i<4;++i){const auto id="h"+std::to_string(i);
  if(!settings.contains(id))continue;
  if(head<0)head=i;
  if(id==mounted){head=i;break;}
 }
 if(head>=0)requested_.store(30+head);else report_rejection("nozzle navigation","No physical nozzle settings were advertised.");
 return true;
}
inline void Runtime::request_stock_service(unsigned head,bool load){
 if(head>=4){report_rejection("filament service","Physical head outside range: head="+std::to_string(head)+", allowed=0..3.");return;}
 if(active()){report_rejection("filament service","Managed UI surface is active.");return;}
 if(machine_busy(*stock_snapshot())){report_rejection("filament service","An operation is running.");return;}
 if(settings_block_machine()){report_rejection("filament service","Settings operation holds the printer: action="+rejection_value(stock_edit_operation_.value("action","")));return;}
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 const auto owner=data.value("owner","");
 if(!data.value("fresh",false)){report_rejection("filament service","Printer status is not fresh.");return;}
 if(owner!="standalone"&&owner!="openace"){report_rejection("filament service","Unsupported control owner="+rejection_value(owner));return;}
 requested_.store(int(20+head+(load?0:4)));
}
inline bool Runtime::settings_block_machine()const{
 // Filament metadata has its own transaction lifecycle, never a machine lock.
 if(stock_edit_receipt_.empty())return false;
 const auto action=stock_edit_operation_.value("action","");
 const bool metadata=action=="save_identity"||action=="save_unit"||action=="save_nozzle"||action=="profile_import";
 return !stock_edit_receipt_.empty()&&!(stock_edit_operation_.value("id","")==stock_edit_receipt_&&metadata);
}
inline std::string Runtime::stock_maintenance_reason(const Json&data){
 if(stock_calibration_reserved())return "Waiting for the calibration worker to finish.";
 const auto cancelled=calibration_cancel_hold(data,true);if(!cancelled.empty())return cancelled;

 // An open editor, review, file copy or terminal result is UI state, not a
 // machine reservation. Hold only actual queued/unresolved physical requests.
 const auto owner=data.value("owner","");
 auto pending=[&](const Json&r){const auto state=r.value("state","");return r.value("delivery_pending",false)||state=="pending"||state=="running"||state=="printing"||state=="paused";};
 if(cancel_worker_&&pending(cancel_worker_->result()))return "Wait for the print to stop.";
 if(recovery_worker_&&pending(recovery_worker_->result()))return "Wait for print recovery to finish.";
 if(standalone_.machine_request_pending())return "Wait for the current operation to finish.";
 const auto app_operation=app_.operation();const auto app_action=app_operation.value("action","");
 if(app_action!="save_identity"&&app_action!="save_unit"&&app_action!="save_nozzle"&&app_action!="confirm_filament"&&app_action!="profile_import"&&pending(app_operation))return "Wait for the current operation to finish.";
 if(machine_busy(data))return "Wait for the current operation to finish.";
 if(settings_block_machine())return "Wait for the settings to finish saving.";
 if(!data.value("fresh",false))return "Printer status is unavailable or stale. Wait for the printer to reconnect.";
 if(owner!="openace"&&data.value("managed_operation_hold",false))return "Wait for the print to stop.";
 if(data.value("calibration_active",false))return "A calibration or probe session is active. Finish or abort it before starting another calibration.";
 if(!AceUnitPreview::idle(data))return "Finish or cancel the print before calibrating.";
 if(owner!="standalone"&&owner!="openace")return "Calibration requires standalone or openACE ownership; current owner="+rejection_value(owner)+".";
 for(const auto*key:{"filament_operation","toolhead_operation","operation"}){
  const auto op=data.value(key,Json::object());const auto action=op.value("action","");if(std::string(key)=="operation"&&(action=="save_identity"||action=="save_unit"||action=="save_nozzle"||action=="profile_import"))continue;const auto state=op.value("state","");
  if(state=="pending"||state=="running")return "Wait for the current operation to finish.";
 }
 return {};
}
inline void Runtime::request_maintenance_refusal(){
 auto reason=stock_maintenance_reason();
 if(reason.empty())reason="The printer is not ready yet. Try again in a moment.";
 report_rejection("maintenance",reason);
 std::lock_guard<std::mutex>lock(mutex_);if(maintenance_refusal_.empty())maintenance_refusal_=std::move(reason);
}
inline void Runtime::update_identification(const Json&data){
 identification_flow_.observe(data);
 const bool allowed=stock_maintenance_reason(data).empty();
 const bool restart=allowed&&identification_flow_.can_restart(data);
 const bool cancel=identification_flow_.cancel_visible(data);
 std::string message=identification_flow_.message(data);
 if(cancel&&identification_flow_.cancel_requested()&&calibration_cancel_worker_){
  const auto receipt=calibration_cancel_worker_->result();
  if(receipt.value("kind","")=="identification"&&receipt.value("binding",Json::object())==identification_flow_.cancel_binding())message=receipt.value("message",message);
 }
 identification_panel_.update(data,message,cancel?(calibration_cancel_worker_&&identification_flow_.can_cancel(data)):
  restart||identification_flow_.can_start(data,allowed),restart,!identification_flow_.blocks_navigation(data),cancel);
}
inline void Runtime::submit_identification(){
 const auto data_view=stock_snapshot();const auto&data=*data_view;identification_flow_.observe(data);std::string command;
 if(identification_flow_.cancel_visible(data)){
  if(calibration_cancel_worker_&&identification_flow_.can_cancel(data)
     &&calibration_cancel_worker_->request_identification(identification_flow_.cancel_binding()))identification_flow_.cancel(data);
  update_identification();return;
 }
 if(stock_maintenance_allowed()&&identification_flow_.restart(data))command="FIRMWARE_RESTART";
 else if(identification_flow_.start(data,stock_maintenance_allowed()))command=identification_flow_.command();
 else return;
 try{if(!calibration_sender_||!calibration_sender_(command))identification_flow_.send_failed();}
 catch(...){identification_flow_.send_failed();}
 update_identification();
}
inline bool Runtime::calibration_run_open(){
 return stock_calibration_reserved()||*nozzle_scrub_vendor_data<const volatile std::uint32_t>(auto_checking_status)==14;
}
inline bool Runtime::calibration_navigation(const char*name){
 if(!StockCalibrationFlow::target(name))return false;
 // A run still out goes back to its own progress page.
 if(calibration_run_open()){if(stock_)stock_("auto_checking_page");return true;}
 if(std::string(name)=="guide_calibrating_page"){
  onboarding_=true;report_rejection("setup calibration navigation","Choose the calibration on the calibration page and press START.");
  std::lock_guard<std::mutex>lock(mutex_);maintenance_refusal_="Start calibration from its selection page. Nothing was sent.";return true;
 }
 onboarding_=true; // Protect the marker even if setup fails before the filament page.
 const auto hold=calibration_cancel_hold(*stock_snapshot(),false);
 if(!hold.empty()){std::lock_guard<std::mutex>lock(mutex_);maintenance_refusal_=hold;return true;}
 std::random_device random;std::string token;constexpr char hex[]="0123456789abcdef";
 for(unsigned i=0;i<16;++i){const auto value=random()&255;token+=hex[value>>4];token+=hex[value&15];}
 if(calibration_flow_.request(name,token)){
  auto*screen=stock_function<void*(*)(void*)>(lv_disp_get_scr_act)(nullptr);
  guide_calibration_status_.created(screen,true);
 }
 guide_calibration_status_.update(*stock_snapshot(),calibration_flow_.message());
 return true;
}
inline bool Runtime::finish_onboarding(){
 if(!onboarding_)return reject_action("setup FINISH","Setup flow is not active.");
 if(!finish_onboarding_)return reject_action("setup FINISH","Setup completion persistence callback is unavailable.");
 if(!stock_)return reject_action("setup FINISH","Stock navigation callback is unavailable.");
 if(active())return reject_action("setup FINISH","Managed UI surface is active.");
 if(machine_busy(*stock_snapshot()))return reject_action("setup FINISH","Wait for the current operation to finish.");
 if(!stock_edit_receipt_.empty())return reject_action("setup FINISH","Wait for the filament settings to finish saving.");
 if(stock_filament_.ace_controls().adoption_unresolved())return reject_action("setup FINISH","Unit adoption is unresolved.");
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 const auto hold=calibration_cancel_hold(data,false);if(!hold.empty())return reject_action("setup FINISH",hold);
 const auto admission=stock_maintenance_reason(data);if(!admission.empty())return reject_action("setup FINISH",admission);
 calibration_flow_.observe(data);
 if(calibration_flow_.blocked())return reject_action("setup FINISH","Setup calibration flow is blocked.");
 if(!data.value("calibration_failed","").empty())return reject_action("setup FINISH","Calibration failure remains: "+rejection_value(klipper_error_text(data.value("calibration_failed",""))));
 if(data.value("calibration_active",false))return reject_action("setup FINISH","Backend calibration_active=true.");
 if(data.value("calibration_session","").empty())return reject_action("setup FINISH","Calibration session is missing.");
 if(!data.value("fresh",false))return reject_action("setup FINISH","Printer status is not fresh.");
 if(!AceUnitPreview::idle(data))return reject_action("setup FINISH","Printer job must be idle or complete; current="+rejection_value(data.value("job",Json::object()).value("state","")));
 for(const auto*key:{"filament_operation","toolhead_operation","operation"}){
  const auto op=data.value(key,Json::object());const auto state=op.value("state","");
  if(state=="pending"||state=="running"||((state=="failed"||state=="unknown")&&!op.value("recovered",false)))return reject_action("setup FINISH",std::string(key)+".state="+rejection_value(state)+", recovered="+std::to_string(op.value("recovered",false)));
 }
 if(!finish_onboarding_()){stock_filament_.message("Could not save setup completion. Try Finish again.");return false;}
 calibration_flow_=StockCalibrationFlow{};guide_calibration_status_.created(nullptr);
 onboarding_=false;requested_.store(-1);stock_filament_.onboarding(false);stock_("main_page");return true;
}
inline void Runtime::stock_calibration_created(void*page,void*factory_title){
 calibration_status_.created(page,false,factory_title);CalibrationBinding binding;
 {std::lock_guard<std::mutex>lock(mutex_);binding=calibration_binding_;}
 if(!binding.request.empty())calibration_status_.begin(binding.session,binding.request);
 update_stock_calibration();
}
inline void Runtime::stock_home_refreshed(){
#if defined(__aarch64__)
 if(!verified_)return;
 auto*main=*reinterpret_cast<void*volatile*>(0x386cec0);
 auto*icon=*reinterpret_cast<void*volatile*>(0x386cfa8);
 if(stock_object_valid(main)&&!mini_.attached(icon))stock_function<void(*)(void*)>(lv_obj_update_layout)(main);
 const Json* data;
 {
  std::lock_guard<std::mutex> lock(mutex_);
  data=&home_mini_status_.observe(status_,ui_.now_ms());
 }
 mini_.update(*data,main,icon,home_mini_status_.changed(),true);
#endif
}
}}
