// SPDX-License-Identifier: GPL-3.0-or-later
#define WMP_NATIVE_TEST 1
#include <fstream>
#include <unistd.h>
#include "native/ui/progress_panel.hpp"
#include "native/bootstrap.cpp"
#include "native/loopback_http.hpp"
#include "filament_service_fixture.hpp"
#include "native/stock_usb_preview.hpp"
#include "native/stock_preview_widgets.hpp"
#include "native/stock_recovery_progress.hpp"
#include "native/stock_preview_controls.hpp"
#include "native/stock_preview_rows.hpp"
#include "native/stock_preview_page.hpp"
#include "native/stock_preview_loading.hpp"
#include "native/stock_async.hpp"
#include "native/stock_service_event.hpp"
#include "native/stock_text_keyboard.hpp"
#include "native/stock_preview_event_gate.hpp"
#include "native/stock_ace_filaments.hpp"
#include "native/confirm_dialog.hpp"
#include "native/ui/slot_card.hpp"
#include "native/ui/keyed_controls.hpp"
#include "native/ui/keyed_widgets.hpp"
#include "native/ui/page_shell.hpp"
#include "native/ui/form_page.hpp"
#include "native/ui/text_block.hpp"
#include "native/ui/figure.hpp"
#include "native/ui/picture.hpp"
#include "native/ui/settings_row.hpp"
#include "native/ui/control_set.hpp"
#include "native/ui/appearance_mask.hpp"
#include "native/ui/layer_popup.hpp"
#include "native/ui/surface.hpp"
#include "native/ui/decorations.hpp"
#include "native/stock_probe_editor.hpp"
#include "native/setup_completion.hpp"
#include <cstdlib>
#include <set>
#include <cassert>
#include <array>
#include <fstream>
#include <memory>
#include <iostream>
using namespace wmp_ui;using namespace wmp_ui::native;
#include "fake_lvgl.hpp"
namespace wmp_ui {namespace native {
// Inject worker observations at the GUI boundary, without issuing printer RPCs.
struct ThrowingTap{void tap(void*){throw std::runtime_error("boom");}};
struct RuntimeReceiptTest {
 static std::string calibration_request(const Runtime&r){return r.calibration_binding_.request;}
 static bool identity_contains(const Json&observed,const Json&requested){return Runtime::identity_contains(observed,requested);}
 static void edit_receipt_set(Runtime&r,const std::string&id){r.stock_edit_receipt_=id;}
 static const PreloadFlow&preload(const Runtime&r){return r.preload_;}
 static std::string source_difference(const Json&data,const Json&source){return Runtime::source_difference(data,source);}
 static void close_maintenance_notice(Runtime&r){r.maintenance_notice_.close();}
 static void reconcile(Runtime&r,Json&data,const std::shared_ptr<const wmp_openace::UiSnapshot>&snapshot,const Json&operation){r.reconcile_operation(data,snapshot,operation);}
 static int requested(const Runtime&r){return r.requested_.load();}
 static void dock_notice(Runtime&r,const Json&data){r.update_dock_rehome(data,true);}
 static void close_dock_notice(Runtime&r){r.dock_rehome_notice_.close();}
 static std::string finish_preview(Runtime&r){r.preview_worker_.reset();std::lock_guard<std::mutex>lock(r.mutex_);return r.metadata_path_;}
 static void subscribe(Runtime&r,int port){
  // Reconnecting after a Klipper restart retains the last accepted lifetime
  // until rediscovery and the new socket's initial snapshot both finish.
  r.discovery_session_="previous-printer-session";
  r.feed_.reset(new MoonrakerStatusFeed(port));
 }
 static void publish(Runtime&r,const Json&data){r.status_.edit()=data;r.status_.advance();r.status_.received(r.ui_.now_ms());}
 static bool activity_shown(const Runtime&r){return r.openace_activity_.active();}
 static void deliver_standalone(Runtime&r,wmp_openace::HttpPort&h){r.standalone_.deliver_stop(h);}
 static void update_running(Runtime&r,const Json&data){r.update_running_now(data);}
 static bool calibration_cancel(Runtime&r){return r.request_calibration_cancel();}
 static const RunningNow&running(const Runtime&r){return r.running_now_;}
 static void open_running(Runtime&r,const std::string&key){r.open_running(key);}
 static void save_calibration(Runtime&r){r.save_calibration();}
 static void discard_calibration(Runtime&r){r.discard_calibration();}
 static void close_running_dialog(Runtime&r){r.running_now_view_.close_dialog();}
 static bool running_dialog_shown(const Runtime&r){return r.running_now_view_.dialog_shown();}
 static std::string maintenance_refusal(Runtime&r){std::lock_guard<std::mutex>lock(r.mutex_);return r.maintenance_refusal_;}
 static void clear_refusal(Runtime&r){std::lock_guard<std::mutex>lock(r.mutex_);r.maintenance_refusal_.clear();}
 static void details_demand(Runtime&r,bool needed){r.filament_details_needed_.store(needed);}
 static void editor_demand(Runtime&r,bool needed){r.ace_editor_needed_.store(needed);}
 static void clear_requested(Runtime&r){r.requested_.store(-1);}
 static bool nozzle_active(const Runtime&r){return r.nozzle_editor_.active();}
 static void usb_status(Runtime&r,const Json&data){r.status_.edit()=data;r.status_.advance();r.status_.received(r.ui_.now_ms());r.usb_worker_->observe(data);}
 static Json usb_result(Runtime&r){return r.usb_worker_->result(r.usb_origin_);}
 static void usb_tick(Runtime&r){r.update_usb_preview();}
 static Json ace_source(Runtime&r){return r.stock_filament_.ace_controls().selected_source();}
 static bool preload_open(const Runtime&r){return r.preload_.open();}
 // The settings backend observes status on the worker thread in production.
 static void settings_observe(Runtime&r,Json data){r.filament_settings_.observe(data);}
 static bool preload_progress(const Runtime&r){return r.preload_.progress_shown();}
 static void preload_colour(Runtime&r,const std::string&id,const std::string&colour){r.stock_filament_.ace_controls().colour_draft(id,colour);}
 static void discard_draft(Runtime&r){r.stock_filament_.ace_controls().discard_drafts();}
 static bool draft_changed(Runtime&r){return r.stock_filament_.ace_controls().draft_changed();}
 static std::string edit_receipt(const Runtime&r){return r.stock_edit_receipt_;}
 static bool pause_prompt(const Runtime&r){return r.pause_prompt_.active();}
 static void pause_load(Runtime&r,unsigned head){r.pause_prompt_.review(head);}
 static void ace_colour_draft(Runtime&r,const Json&data,const std::string&id){
  assert(r.stock_identity_.begin_source(data,id,"color"));r.stock_ace_edit_=true;r.stock_material_owned_=true;r.stock_edit_field_="color";
 }
 static bool identity_active(const Runtime&r){return r.stock_identity_.active();}
 static bool open_standalone_colour(Runtime&r,void*parent){
  if(!r.begin_stock_edit(0,"color")||!r.solid_colour_.show(parent,"#ffffff"))return false;
  r.stock_picker_opened(r.solid_colour_.modal());return true;
 }

 static void saved_load(Runtime&r,const Json&origin,const Json&current){
  auto data=current;r.status_.edit()=data;r.status_.advance();r.status_.received(r.ui_.now_ms());r.standalone_.observe(data);
  r.ace_mode_active_=true;r.stock_ace_edit_=true;r.stock_edit_receipt_="saved-edit";
  r.stock_edit_operation_={{"id","saved-edit"},{"state","complete"},{"owner",origin["owner"]},{"session",origin["session"]},
   {"action","save_identity"},{"arguments",{{"draft",origin["sources"][0]}}},{"load_after_save",true},
   {"load_context",{{"job",origin["job"]},{"paused_filament",origin["paused_filament"]}}}};
  r.status_.edit()["receipts"]["saved-edit"]={{"state","complete"},{"message","Saved"}};
  r.update_stock_edit();
 }
 static void pending_edit(Runtime&r,const Json&origin,const std::string&action){
  r.stock_ace_edit_=true;r.stock_edit_receipt_="old-edit";
  r.stock_edit_operation_={{"id","old-edit"},{"state","unknown"},{"owner",origin["owner"]},{"session",origin["session"]},
   {"action",action},{"arguments",{{"draft",Json::object()}}},{"load_after_save",true}};
 }
 static void edit_state(Runtime&r,const char*state){r.stock_edit_operation_["state"]=state;}
 static Json edit_operation(const Runtime&r){return r.stock_edit_operation_;}
 static void submit_identity(Runtime&r,Json data,const Json&draft,wmp_openace::HttpPort&wire){
  r.filament_settings_.observe(data);
  const auto receipt=r.filament_settings_.submit({"save_identity",data.at("revision"),"standalone",{{"draft",draft}}});
  assert(receipt.state=="pending");
  r.stock_ace_edit_=true;r.stock_edit_receipt_=receipt.id;
  r.stock_edit_operation_={{"id",receipt.id},{"state","pending"},{"owner",data["owner"]},{"session",data["session"]},
   {"action","save_identity"},{"arguments",{{"draft",draft}}},{"load_after_save",true}};
  // A queued settings transaction must not occupy the physical-command slot.
  auto physical=data;physical["heater_limits"]={{"h0",{{"min",0},{"max",300}}}};
  r.standalone_.observe(physical);
  const auto heater=r.standalone_.submit({"temperature",data.at("revision"),"standalone",{{"head","h0"},{"target",0}}});
  assert(heater.state=="pending"&&heater.id!=receipt.id);
  // Retire the synthetic heater before checking metadata-only admission.
  // A real queued heater must block calibration, even without a view receipt.
  r.standalone_.invalidate();r.standalone_.deliver(wire);
  r.filament_settings_.deliver(wire);
  // The RPC may fail, or succeed without matching subsequent readback.
  for(int i=0;i<4;++i)r.filament_settings_.observe(data);
  r.status_.edit()=data;r.status_.advance();r.status_.received(r.ui_.now_ms());
 }

 static void update_identity(Runtime&r){r.update_stock_edit();}
 // The shared source editor's Save (save_ace_identity) with the fields the
 // editor sends, through the production identity edit and settings backend.
 static void editor_save(Runtime&r,Json data,const std::string&id,const Json&fields){
  r.filament_settings_.observe(data);
  assert(r.stock_identity_.begin_source(data,id,"brand"));
  const auto receipt=r.stock_identity_.choose_fields(data,fields,r.filament_settings_);
  assert(receipt.state=="pending");
  r.ace_mode_active_=true;r.stock_ace_edit_=true;r.stock_edit_receipt_=receipt.id;
  r.stock_edit_operation_={{"id",receipt.id},{"state",receipt.state},{"owner",data["owner"]},{"session",data["session"]},
   {"action","save_identity"},{"arguments",{{"draft",r.stock_identity_.draft()}}},{"load_after_save",false}};
  r.stock_filament_.ace_controls().identity_pending(true);
 }
 static std::string editor_reason(Runtime&r){return r.stock_filament_.ace_controls().identity_reason();}
 static void settings_readback(Runtime&r,Json data,wmp_openace::HttpPort&wire){
  r.filament_settings_.deliver(wire);r.filament_settings_.observe(data);
  r.status_.edit()=data;r.status_.advance();r.status_.received(r.ui_.now_ms());
 }
 static bool rename(Runtime&r,const std::string&name){return r.stock_filament_.ace_controls().rename_draft(name);}
 static Json unit_draft(Runtime&r){return r.stock_filament_.ace_controls().unit_draft();}
 static Json preview(const Runtime&r){return r.app_.preview_state();}
 static bool preview_session(const Runtime&r){return r.native_preview_session_;}
 static void preview_tick(Runtime&r){r.update_stock_preview();}
 static void picker(Runtime&r,void*modal){assert(r.stock_picker_.bind(modal));}
 static void attach(Runtime&r,const StockFilamentWidgets&w,void*p,void*a,void*t){r.stock_filament_.attach(w,p,a,t);}

 static void heartbeat(Runtime&r,std::int64_t at){r.status_.received(at);}
 static void adoption_status(Runtime&r,const Json&normalized,const Json&raw,std::int64_t at){r.status_.edit()=normalized;r.status_.advance();r.status_.edit()["preview_generation"]=r.preview_generation_;r.status_.raw()=raw;r.status_.received(at);}
 static Receipt adopt(Runtime&r,const Json&candidate,const Json&context){return r.submit_adoption(candidate,context);}

 static void tool_context(Runtime&r,Json data,std::int64_t at){r.tool_mode_active_=true;r.tool_head_=2;r.standalone_.observe(data);r.status_.edit()=data;r.status_.advance();r.status_.received(at);}
 static bool temperature(Runtime&r,const Json&context,int value){return r.apply_tool_temperature(context,2,value);}
 static void tool_action(Runtime&r,const std::string&action){r.tool_action(action);}
 static void slot_load(Runtime&r,const std::string&id){r.tool_mode_active_=false;r.ace_mode_active_=true;r.stock_filament_.ace_controls().action("load-source:"+id);}
 static void slot_action(Runtime&r,const std::string&action){r.tool_mode_active_=false;r.ace_mode_active_=true;r.stock_filament_.ace_controls().action(action);}
 static bool filament_notice(const Runtime&r){return r.filament_refusal_notice_.active();}
 static void clear_filament_notice(Runtime&r){r.filament_refusal_notice_.close();}
 static void slot_unload(Runtime&r,const std::string&id){r.tool_mode_active_=false;r.ace_mode_active_=true;r.stock_filament_.ace_controls().action("unload-source:"+id);}
 static void filament_deliver(Runtime&r,wmp_openace::HttpPort&http){r.filament_client_.deliver(http);r.filament_procedure_.update(*r.stock_snapshot());}
 static std::uint64_t publication(Runtime&r){return r.status_.publication();}
 static Json status(Runtime&r){return *r.stock_snapshot();}
 static bool heater_off(Runtime&r,unsigned head){return r.send_physical_off(head);}
 static std::string off_message(Runtime&r){std::lock_guard<std::mutex>lock(r.mutex_);return r.off_message_;}
 static void set_off_message(Runtime&r,const std::string&value){std::lock_guard<std::mutex>lock(r.mutex_);r.off_message_=value;}
 static std::string tool_notice(const Runtime&r){return r.stock_filament_.message_text();}
 static Receipt ace_submit(Runtime&r,const Json&raw,const Request&request){r.backend_.update(raw,"rev",true);return r.backend_.submit(request);}
 static Receipt ace_held(Runtime&r,const std::string&command){return r.backend_.held(command);}
 static Receipt settings_submit(Runtime&r,const Request&request){return r.filament_settings_.submit(request);}
 static bool dryer(Runtime&r){return r.stock_filament_.ace_controls().dryer_submit("ace0",true,50,60);}
 static void pending_app(Runtime&r,const Json&data){r.app_.update(data);const_cast<Json&>(r.app_.operation())={{"id","previous-start"},{"action","start_print"},{"owner","standalone"},{"session",data.value("session","")},{"state","pending"}};}
 static void prior_operation(Runtime&r,const Json&data,const std::string&state,bool delivery){
  r.app_.update(data);auto&op=const_cast<Json&>(r.app_.operation());
  op={{"id","previous-start"},{"action","start_print"},{"owner",data.value("owner","")},{"session",data.value("session","")},{"state",state}};
  if(delivery)op["delivery_pending"]=true;
 }
 static Json app_operation(Runtime&r){return r.app_.operation();}
 static bool app_reprint(const Runtime&r){return r.app_.reprint_pending();}
 static Json app_preview(Runtime&r){return r.app_.preview_state();}
 static void preview_back(Runtime&r){r.stock_preview_.close();r.update_stock_preview();}
 static Receipt queue_temperature(Runtime&r){auto s=*r.stock_snapshot();return r.standalone_.submit({"temperature",s.at("revision"),"standalone",{{"head","h0"},{"target",200}}});}
 static bool procedure_active(const Runtime&r){return r.filament_procedure_.active();}
 static std::string tool_receipt(const Runtime&r){return r.tool_receipt_;}
 static void update_tool(Runtime&r){r.update_tool_view();}
 static void deliver_tool(Runtime&r,wmp_openace::HttpPort&wire){r.standalone_.deliver(wire);}
 static Receipt filament_retry(Runtime&r,const Json&offer){return r.filament_procedure_.retry(offer);}
 static void standalone_observe(Runtime&r,Json data){r.standalone_.observe(data);}
 static bool send_setting(Runtime&r,const std::string&script){return r.diagnostics_.send(script);}
 static void draft_nozzle(Runtime&r,void*page,const Json&data){r.nozzle_editor_.update(data);assert(r.nozzle_editor_.show(page,0));}
 static void close_nozzle(Runtime&r){r.nozzle_editor_.close();}
 static void terminal_cancel(Runtime&r,void*page){assert(r.cancel_progress_.open(page,{{"id","done"},{"kind","print_cancel"},{"state","complete"},{"fresh",true},{"receipt",{{"state","complete"}}}}));}
 static void close_cancel(Runtime&r){r.cancel_progress_.close();}
 static Json cancel_result(Runtime&r){return r.cancel_worker_->result();}
 static bool cancel_tracks(Runtime&r,const std::string&id){return r.cancel_progress_.tracks(id);}
 static void cancel_observe(Runtime&r,const Json&helper,const Json&stats,bool resolution_fresh){
  r.cancel_worker_->observe(helper,stats,true);r.cancel_resolution_worker_->observe(helper,resolution_fresh);
 }
 static void pending(Runtime&r,bool tool,const std::string&id){if(tool)r.tool_receipt_=id;else r.stock_edit_receipt_=id;}
 static bool pending(const Runtime&r,bool tool){return !(tool?r.tool_receipt_:r.stock_edit_receipt_).empty();}
 static void observe(Runtime&r,const std::string&id){r.status_.advance();r.status_.edit()["receipts"]={{id,{{"state","complete"},{"message","Confirmed"}}}};}
 static void scrub_vendor(Runtime&,unsigned char rapid,std::array<unsigned char,4>selected,unsigned heads){
  fake::vendor_rapid_mode=rapid;for(unsigned i=0;i<4;++i)fake::vendor_selected[i]=selected[i];fake::vendor_heads=heads;}
 static unsigned char scrub_rapid(const Runtime&){return fake::vendor_rapid_mode;}
 static void calibration_cancel_history(Runtime&r,const std::string&session,const std::string&request){
  std::lock_guard<std::mutex>lock(r.mutex_);r.calibration_binding_={&r,session,request};r.calibration_cancel_requested_=true;
 }
 static void reserve_calibration(Runtime&r,bool value){std::lock_guard<std::mutex>lock(r.mutex_);r.calibration_reserved_=value;}
 static void waiting_home(Runtime&r,const std::string&session,const std::string&request){
  r.calibration_binding_={&r,session,request};r.calibration_binding_.sequenced=true;
  r.calibration_reserved_=true;r.home_active_=true;r.home_terminal_=false;r.home_delivery_finished_=false;r.home_axes_="X";
  assert(r.home_status_.show(fake::sys));
 }
 static void deliver_home(Runtime&r){r.home_delivery_finished_=true;}
 static bool home_delivered(Runtime&r){std::lock_guard<std::mutex>lock(r.mutex_);return r.home_delivery_finished_;}
 static bool home_terminal(const Runtime&r){return r.home_terminal_;}
 static void close_home(Runtime&r){r.home_status_.close();r.home_active_=false;}
 static bool guide_handoff_pending(const Runtime&r){return r.calibration_flow_.blocked();}
 static void scrub_status(Runtime&r,const Json&data){std::lock_guard<std::mutex>lock(r.mutex_);r.status_.edit()=data;r.status_.received(r.ui_.now_ms());}
 static void scrub_advance(Runtime&r,std::int64_t&clock,std::int64_t ms){std::lock_guard<std::mutex>lock(r.mutex_);clock+=ms;}
 static ScrubView scrub_flow_view(Runtime&r){std::lock_guard<std::mutex>lock(r.mutex_);return nozzle_scrub_view(r.scrub_.flow_.facts());}
 static ScrubOutcome scrub_outcome(Runtime&r){std::lock_guard<std::mutex>lock(r.mutex_);return r.scrub_.flow_.outcome();}
 static void scrub_failed_byte(Runtime&r,unsigned char value){std::lock_guard<std::mutex>lock(r.mutex_);fake::vendor_pairing_failed=value;}
 static unsigned char scrub_failed_byte(Runtime&r){std::lock_guard<std::mutex>lock(r.mutex_);return fake::vendor_pairing_failed;}
 static void scrub_failure_wait(Runtime&r,int ms){std::lock_guard<std::mutex>lock(r.mutex_);r.scrub_.failure_wait_ms_=ms;}
 static void scrub_shutdown(Runtime&r){r.scrub_.shutdown();}
 static Json scrub_result(Runtime&r){std::lock_guard<std::mutex>lock(r.mutex_);
  return {{"flagged",r.scrub_.result_flagged_heads_locked()},{"saved_anyway",r.scrub_.result_saved_anyway_locked()},
   {"cancelled",r.scrub_.result_cancelled_locked()},{"restore_failed",r.scrub_.result_restore_failed_locked()}};}
};
}}
struct Port : wmp_openace::NativeUi {
 std::int64_t now=1000;
 bool profile1113()const override{return true;}bool frame(wmp_openace::Frame&,void*)override{return false;}
 void*create(void*,Kind,Event,void*,std::uint64_t)override{return nullptr;}void erase(void*)override{}
 void rect(void*,wmp_openace::Rect)override{}void literal_text(void*,const std::string&)override{}void hidden(void*,bool)override{}void behind_stock(void*)override{}
 std::uint64_t enqueue(const std::string&)override{return 0;}std::int64_t now_ms()const override{return now;}
};
struct Http : wmp_openace::HttpPort {
 Json ace;std::vector<std::string>queries;bool ace_present=true;std::function<void(const std::string&)>on_get;
 Json extra_status=Json::object(),filament_details=Json::object();std::function<void()>on_post;bool filter_fields=false;
 std::string get(const std::string&path)override {
  assert(wmp_openace::UnifiedLoopbackHttp::allowed_query(path));
  queries.push_back(path);if(on_get)on_get(path);
  if(path=="/printer/wmp/filament/details"||path=="/printer/wmp/filament/screen_details")return Json{{"result",filament_details}}.dump();
  if(path.compare(0,23,"/server/files/metadata?")==0)return Json{{"result",{{"filename","folder/part.gcode"},{"filament_type",Json::array({"PLA","PETG"})},{"preset_colours",Json::array({"#123456","#aabbcc"})},{"size",1000},{"modified",1}}}}.dump();
  if(path=="/printer/objects/list"){
   auto objects=ace_present?Json::array({"print_stats","extruder","openace"}):Json::array({"print_stats","extruder"});
   if(filter_fields)for(auto item=extra_status.begin();item!=extra_status.end();++item)objects.push_back(item.key());
   return Json{{"result",{{"objects",objects}}}}.dump();
  }
  auto response=Json{{"result",{{"status",{{"webhooks",{{"state","ready"}}},{"openace",ace},{"print_stats",{{"state","standby"},{"filename",""}}},{"extruder",{{"temperature",28.0},{"target",0.0}}}}}}}};response["result"]["status"].update(extra_status);
  if(filter_fields){
   const auto full=response["result"]["status"];Json selected=Json::object();auto at=path.find('?')+1;
   while(at<path.size()){
    auto end=path.find('&',at);const auto part=path.substr(at,end==std::string::npos?end:end-at);const auto split=part.find('=');const auto name=part.substr(0,split);
    if(full.contains(name)){
     if(split==std::string::npos)selected[name]=full.at(name);
     else{selected[name]=Json::object();auto field=split+1;while(field<part.size()){auto next=part.find(',',field);const auto key=part.substr(field,next==std::string::npos?next:next-field);if(full.at(name).contains(key))selected[name][key]=full.at(name).at(key);if(next==std::string::npos)break;field=next+1;}}
    }
    if(end==std::string::npos)break;
    at=end+1;
   }
   response["result"]["status"]=std::move(selected);
  }
  return response.dump();
 }
 std::string post(const std::string&,const std::string&)override{assert(on_post);on_post();return "{\"result\":\"ok\"}";}
};
#include "progress_ui_contract.hpp"
#include "screen_header_contract.hpp"
#include "nozzle_scrub_lifecycle.hpp"
#include "native_lifecycle_bed_temperature.hpp"
static int subscription_replay(int port,const std::string&mode,const char* capture){
 const bool preview=mode=="preview",paired=mode!="standalone"&&!preview,discovery_test=mode=="candidates"||mode=="replacements";
 const bool modern_adoption=mode=="modern-adoption";
 struct Clock:Port{std::int64_t now_ms()const override{return LoopbackWebSocket::now_ms();}} clock;
 struct ReplayHttp:Http{
  unsigned core=0,plans=0,inventory=0,config=0,discovery=0,metadata=0;
  bool paired=false,modern_adoption=false;unsigned editor=0;Json frames;
  std::string get(const std::string&path)override{
   assert(wmp_openace::UnifiedLoopbackHttp::allowed_query(path));
   const std::string session(32,'a');
   Json result;
   if(path=="/printer/objects/list"){
    ++discovery;Json objects={"wmp_screen","webhooks","extruder"};
    if(modern_adoption)for(const auto*name:{"openace","openace_ui","openace_editor"})objects.push_back(name);
    else if(paired)for(const auto*name:{"openace","openace_live","openace_material_state"})objects.push_back(name);
    result={{"objects",objects}};
   }else if(path==metadata_query("folder/part.gcode")){
    ++metadata;result={{"filename","folder/part.gcode"},{"size",1000+metadata},{"modified",1}};
   }else if(path=="/server/files/roots"){
    result=Json::array();
   }else if(path=="/printer/wmp/screen/metadata?section=core&session_id="+session+"&revision:int=0"){
    ++core;result={{"session_id",session},{"section","core"},{"revision",0},{"values",{{"filament_details_protocol",1}}}};
   }else if(path=="/printer/wmp/screen/metadata?section=filament&session_id="+session+"&revision:int=0"){
    ++plans;result={{"session_id",session},{"section","filament"},{"revision",0},{"values",{
     {"session_id",session},{"command_generation",0},{"filament_details_ready",true}}}};
   }else if(path=="/printer/objects/query?openace_editor"){
    assert(modern_adoption);++editor;
    result={{"status",{{"openace_editor",{{"schema",1},{"session","100"},{"revision",editor==1?2:3},
      {"write_fence",1},{"units",Json::object()},{"heads",Json::object()},{"tools",Json::object()},
      {"candidates",editor==1?Json::array({{{"device","new-device"},{"usb_serial","TEST-ACE"},{"claimed_by",nullptr}}}):Json::array()}}}}}};
   }else if(path=="/printer/objects/query?"+std::string(openace_screen_configuration_query())){
    ++config;if(frames.is_array())return frames.at(0).at("configuration_reply").dump();
    result={{"status",{{"openace",{{"session_id",100},{"config_revision",0}}}}}};
   }else if(path=="/printer/objects/query?"+std::string(openace_inventory_query(!frames.is_array()||frames.at(0).at("status").at("openace_live").contains("management_revision")))){
    ++inventory;if(frames.is_array())return frames.at(inventory-1).at("inventory_reply").dump();
    result={{"status",{{"openace",{{"inventory",Json::object()},{"management",{{"identity_settings",Json::object()}}}}},
      {"openace_live",{{"session_id","ace"},{"config_revision",0},{"tag_revision",0},
        {"connected",Json::object()},{"slot_presence",Json::object()},{"management_revision",inventory-1}}}}}};
    auto&candidates=result["status"]["openace"]["management"]["add_candidates"];
    candidates=Json::array();
    if(inventory==2)candidates.push_back({{"expect_context","new-device"},{"usb_serial","TEST-ACE"}});
   }else throw std::runtime_error("Unexpected runtime query: "+path);
   return Json{{"result",result}}.dump();
  }
 } http;
 http.paired=paired;
 http.modern_adoption=modern_adoption;
 if(capture){std::ifstream file(capture);Json exported;file>>exported;http.frames=discovery_test?exported.at(mode):exported;}
 std::set<unsigned>checked_frames;
 std::set<std::string> colours;bool saw_candidate=false;
 wmp_openace::UiChannel channel;
 Runtime runtime(http,clock,channel);
 {
  // Screen notices log (wmp-screen.log): timestamped lines, rotated to .1
  // past 256 KB; no path, no log.
  const std::string path="/tmp/wmp-screen-log-test-"+std::to_string(::getpid())+".log";
  std::remove(path.c_str());std::remove((path+".1").c_str());
  ::setenv("WMP_SCREEN_LOG",path.c_str(),1);
  wmp_ui::report_rejection("filament COLOUR","Reviewed filament source changed.");
  {std::ifstream in(path);std::string line;std::getline(in,line);assert(line.size()>20&&line.find(" WM+ rejected filament COLOUR: Reviewed filament source changed.")==19);}
  {std::ofstream big(path,std::ios::app);big<<std::string(wmp_ui::kScreenLogLimit,'x');}
  wmp_ui::screen_log("after rotation");
  // A widget event that throws leaves a line instead of doing nothing silently.
  {ThrowingTap thrower;auto*node=fake::make(fake::screen);
   const bool bound=lv::on_event<ThrowingTap,&ThrowingTap::tap>(node,7,&thrower);assert(bound);fake::send(node,7);fake::del(node);
   std::ifstream in(path);std::string text((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>());
   assert(text.find("WM+ exception in a widget event: boom")!=std::string::npos);}
  {std::ifstream old(path+".1");assert(old.good());std::ifstream in(path);std::string line;std::getline(in,line);assert(line.find("after rotation")!=std::string::npos);}
  // WM-76 timing: a refresh over 100 ms writes its own line with the slowest
  // gui_step lap; once a minute one line sums each section and starts over.
  {std::remove(path.c_str());
   auto&perf=screen_perf();perf.interval_start_us=0;
   for(auto&c:perf.c){c.total_us=0;c.count=0;c.max_us=0;c.over50=0;}
   {PerfLaps laps;laps.lap(Perf::home);}
   perf.tick_slowest=Perf::openace;perf.tick_slowest_us=90000;
   perf_refresh(150000,120000);
   // Sections the status worker (running in this mode) never touches.
   perf_add(Perf::previews,60000);perf_add(Perf::previews,1000);
   perf.interval_start_us=perf_now_us()-61000000;perf_refresh(2000,1000);
   std::ifstream in(path);std::string slow,minute;std::getline(in,slow);std::getline(in,minute);
   assert(slow.find("WM+ slow screen refresh: 150 ms (stock 30 ms, gui_step 120 ms; slowest openace 90 ms)")!=std::string::npos);
   assert(minute.find("WM+ screen time over 61 s:")!=std::string::npos&&minute.find(" gui_step=121/2/120/1")!=std::string::npos);
   assert(minute.find(" stock=31/2/30/0")!=std::string::npos&&minute.find(" previews=61/2/60/1")!=std::string::npos&&minute.find(" home=0/1/0/0")!=std::string::npos);
   assert(perf.c[unsigned(Perf::gui_step)].count.load()==0&&perf.tick_slowest==Perf::count);
   perf_refresh(1000,500);std::ifstream again(path);std::string a,b,c;std::getline(again,a);std::getline(again,b);assert(!std::getline(again,c));}
  std::remove(path.c_str());std::remove((path+".1").c_str());::unsetenv("WMP_SCREEN_LOG");
  assert(!wmp_ui::screen_log_path());
 }
 {
  // Save readback (WM-74): colours compare by RGB in any case and by opacity;
  // translucent read back solid (current openACE keeps only 00) counts as saved.
  const auto saved=[](const Json&seen,const Json&asked){return RuntimeReceiptTest::identity_contains(seen,asked);};
  assert(saved(Json{{"color","#FF0000"},{"material","PLA"}},Json{{"color","#ff0000"}}));
  assert(saved(Json{{"color","#FF0000"}},Json{{"color","#ff000080"}}));
  assert(saved(Json{{"color","#FF000080"}},Json{{"color","#ff000080"}}));
  assert(saved(Json{{"color","#FF0000"},{"transparent",true}},Json{{"color","#ff000000"}}));
  assert(!saved(Json{{"color","#FF0000"}},Json{{"color","#ff000000"}}));
  assert(!saved(Json{{"color","#FF000040"}},Json{{"color","#ff000080"}}));
  assert(!saved(Json{{"color","#00FF00"}},Json{{"color","#ff0000"}}));
  // The source-changed refusal names the fields that differ.
  {const Json was={{"id","ace0:0"},{"head","h1"},{"identity",{{"color","#00B140"},{"material","PLA"}}}};
   auto now=was;now["identity"]["color"]="#00b140";now["head"]="h2";
   const auto diff=RuntimeReceiptTest::source_difference(Json{{"sources",Json::array({now})}},was);
   assert(diff.find("head: \"h1\" -> \"h2\"")!=std::string::npos&&diff.find("identity.color: \"#00B140\" -> \"#00b140\"")!=std::string::npos);
   assert(RuntimeReceiptTest::source_difference(Json{{"sources",Json::array()}},was)=="Source ace0:0 is gone.");}
  // openACE color_rgba folds into "color".
  Json row={{"color","#FF0000"},{"color_rgba","#FF000080"}};filament_colour_from_rgba(row);
  assert(row["color"]=="#FF000080"&&!row.contains("color_rgba"));
  row={{"color","#FF0000"},{"color_rgba","#FF0000FF"}};filament_colour_from_rgba(row);assert(row["color"]=="#FF0000");
  row={{"color","#FF0000"},{"color_rgba","#FF000000"}};filament_colour_from_rgba(row);assert(row["color"]=="#FF000000"&&row["transparent"]==true);
  row={{"color","#FF0000"},{"color_rgba",""}};filament_colour_from_rgba(row);assert(row["color"]=="#FF0000");
  assert(wmp_ui::native::identity(Json{{"vendor","X"},{"material","PLA"},{"color","#FF0000"},{"color_rgba","#FF000080"}})["color"]=="#FF000080");
 }
 RuntimeReceiptTest::subscribe(runtime,port);
 if(preview)assert(runtime.prepare_stock_preview("folder/part.gcode",false,false,true));
 RuntimeReceiptTest::details_demand(runtime,true);
 std::uint64_t preview_publication=0;
 const auto until=clock.now_ms()+3000;
 while(clock.now_ms()<until){
  runtime.worker_step(clock.now_ms());
  const auto data=RuntimeReceiptTest::status(runtime);
  if(modern_adoption&&data.value("fresh",false)){
   RuntimeReceiptTest::editor_demand(runtime,data.value("openace_adoption_available",false));
   if(data.at("units").size()==1&&!data.at("candidates").empty()){
    assert(data.at("candidates").at(0).at("logical_name")=="ace1");
    assert(data.at("openace_editor_revision")==2);
    saw_candidate=true;
   }
  }
  if(preview&&data.value("fresh",false)&&data.at("heads").at(0).at("actual")==35){
   const auto publication=RuntimeReceiptTest::publication(runtime);
   if(preview_publication)assert(preview_publication==publication);
   preview_publication=publication;
  }
  if(paired&&!capture&&data.value("fresh",false)&&!data.at("candidates").empty())
   saw_candidate=data.at("candidates").at(0).at("context")=="new-device";
  if(discovery_test&&data.value("fresh",false)&&http.inventory&&checked_frames.insert(http.inventory).second){
   const auto&management=http.frames.at(http.inventory-1).at("inventory_reply").at("result").at("status").at("openace").at("management");
   const auto&expected=management.at("add_candidates");
   assert(data.at("candidates").size()==expected.size());
   if(!expected.empty())assert(data.at("candidates").at(0).at("context")==expected.at(0).at("expect_context"));
   if(mode=="replacements")assert(!data.at("units").at(0).contains("accept_context"));
  }
  if(mode=="producer"&&data.value("fresh",false)){
   for(const auto&source:data.at("sources"))if(source.at("id")=="ace0:0")colours.insert(source.at("identity").at("color").get<std::string>());
  }
  if(data.value("fresh",false)&&data.at("heads").at(0).at("actual")==40){
   assert(data.at("owner")==(paired?"openace":"standalone"));
   if(preview){
    assert(preview_publication&&http.metadata==2);
    const auto&file=data.at("files").at(0);
    assert(!file.at("metadata_loading").get<bool>()&&file.at("file_identity").at("size")==1002);
   }
   assert(http.discovery==1&&http.core==1&&http.plans==1);
   if(modern_adoption){
    // The GUI can retire demand after the adoption revision has arrived.
    assert(http.editor>=1&&http.editor<=2&&http.config==0&&http.inventory==0);
    assert(saw_candidate&&data.at("units").size()==2&&data.at("candidates").empty());
    return 0;
   }
   assert(http.inventory==(capture?http.frames.size():paired?3u:0u)&&http.config==unsigned(paired));
   if(discovery_test)assert(checked_frames.size()==http.frames.size());
   if(paired&&!capture)assert(saw_candidate&&data.at("candidates").empty());
   if(mode=="producer")assert((colours==std::set<std::string>{"#00ff00","#0000ff","#888888"}));
   return 0;
  }
 }
 return 1;
}
static std::string routed_page;
static void record_page(const char*name){routed_page=name?name:"";}
// Waits on worker threads. The deadline only bounds a hung test: each wait
// returns as soon as its condition holds and the caller asserts the outcome,
// so a loaded machine never turns a slow worker into a failure.
static const std::chrono::seconds test_wait_deadline(30);
template<class Done,class Step>static bool test_wait(Done done,Step step){
 const auto until=std::chrono::steady_clock::now()+test_wait_deadline;
 while(!done()){if(std::chrono::steady_clock::now()>=until)return done();step();}
 return true;
}
template<class Done>static bool test_wait(Done done){return test_wait(done,[]{std::this_thread::yield();});}
#include "native_lifecycle_surface.hpp"
#include "native_lifecycle_components.hpp"
#include "native_lifecycle_ui_controls.hpp"
#include "native_lifecycle_overlays.hpp"
#include "native_lifecycle_preview.hpp"
#include "native_lifecycle_print_setup.hpp"
#include "native_lifecycle_tramming.hpp"
#include "native_lifecycle_home.hpp"
#include "native_lifecycle_calibration.hpp"
#include "native_lifecycle_recovery.hpp"
#include "native_lifecycle_filament.hpp"
#include "native_lifecycle_ace.hpp"
#include "native_lifecycle_ace_identity.hpp"
#include "native_lifecycle_editor_scroll.hpp"
#include "native_lifecycle_hold.hpp"
#include "native_lifecycle_prep_activity.hpp"
#include "native_lifecycle_preload.hpp"
#include "native_lifecycle_attention.hpp"
#include "native_lifecycle_openace_done.hpp"
#include "native_lifecycle_coverage.hpp"
int main(int argc,char**argv){
 surface_tests();
 surface_component_test();
 keyed_tree_test();
 keyed_controls_test();
 keyed_widgets_test();
 temp_field_test();
 notice_bar_test();
 head_tabs_jog_pad_test();
 slot_card_test();
 procedure_view_test();
 page_shell_test();
 form_page_test();
 action_bar_font_test();progress_scroll_hint_test();
 text_block_test();
 figure_test();
 picture_test();
 settings_row_test();
 control_set_test();
 appearance_mask_test();
 decorations_test();
 home_status_actions_test();
 running_now_view_test();
 overlay_tests();
 surface_rule_table_test();
 for(int end:{-107,107}){
  int previous=0,updates=0;
  for(int ms=0;ms<=1013;++ms){
   const int offset=filename_scroll_offset(0,end,ms,1013);
   if(offset!=previous){assert(ms%40==0||ms==1013);++updates;}
   previous=offset;
  }
  assert(previous==end&&updates==26);
  assert(filename_scroll_offset(end,0,1013,1013)==0);
 }

 if((argc==4||argc==5)&&std::string(argv[1])=="--subscription")return subscription_replay(std::stoi(argv[2]),argv[3],argc==5?argv[4]:nullptr);
 if(argc==4&&std::string(argv[1])=="--header-fit")return screen_header_contract(argv[2],argv[3]);
 if(argc==3&&std::string(argv[1])=="--progress-fit")return progress_ui_contract(argv[2]);
 if(argc==2&&std::string(argv[1])=="--bed-temperature-fit")return bed_temperature_fit();
 widget_tests();
 assert(argc==3);std::ifstream input(argv[1]);Json data;input>>data;data["capabilities"]["save_identity"]=true;data["capabilities"]["save_unit"]=true;StubBackend backend;
 Json preview_fixture;
 preview_page_tests(argv,data,preview_fixture);
 Port port;Http http;std::ifstream raw_input(argv[2]);raw_input>>http.ace;
 preview_runtime_tests(data,http,port,preview_fixture);
 print_setup_tests(http,port,preview_fixture);
 fake::Node*retained=nullptr;
 home_tests(data,http,port,retained);
 calibration_tests(data,http,port);
 bed_temperature_tests(data);
 bed_temperature_after_result_back(data);
 klipper_error_text_test();
 nozzle_scrub_lifecycle(data);
 cancelled_calibration_restarts_after_held_cleanup(data);
 guide_calibration_tests(data);
 calibration_reopen_tests();
 recovery_tests(argv,data,http,port);
 filament_tool_tests(data,http,port,retained);
 ace_unit_tests(argv,data,backend,http,port);
 ace_identity_tests(argv);
 editor_scroll_tests(data);
 hold_lend_tests();
 prep_activity_tests(argv,port);
 preload_tests(argv,port);
 attention_tests(argv,port);
 openace_done_recover_tests(argv);
 coverage_tests(argv,port);
}
