// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "screen_perf.hpp"
#include "case_light_status.hpp"
#include <deque>
#include "material_poll.hpp"
#include "status_feed.hpp"
#include "wmp_openace_ui.hpp"
#include "wmp_openace_screen_poll.hpp"
#include "wmp_openace_inventory_view.hpp"
#include "calibration_cancel_notice.hpp"
#include "status_store.hpp"
#include "stock_api.hpp"
#include "../typed_management.hpp"
#include "home_mini.hpp"
#include "stock_profile_check.hpp"
#include "bounded_worker.hpp"
#include "../../openace-compat/screen1113/source/client/http_failure.hpp"
#include "status_query.hpp"
#include "thumbnail.hpp"
#include "file_tools.hpp"
#include "print_context.hpp"
#include "stock_filament_native.hpp"
#include "stock_identity_edit.hpp"
#include "stock_palette.hpp"
#include "stock_picker_lifetime.hpp"
#include "stock_temperature_keypad.hpp"
#include "stock_nozzle_editor.hpp"
#include "solid_colour_picker.hpp"
#include "stock_preview_page.hpp"
#include "stock_usb_preview.hpp"
#include "usb_copy_worker.hpp"
#include "recovery_worker.hpp"
#include "print_cancel_worker.hpp"
#include "dryer_worker.hpp"
#include "probe_editor_worker.hpp"
#include "calibration_cancel_worker.hpp"
#include "stock_probe_editor.hpp"
#include "print_cancel_resolution_worker.hpp"
#include "recovery_resolution_worker.hpp"
#include "recovery_retirement_worker.hpp"
#include "stock_recovery_progress.hpp"
#include "stock_text_keyboard_host.hpp"
#include "stock_filament_procedure.hpp"
#include "stock_diagnostics.hpp"
#include "attention_signal.hpp"
#include "../../openace-compat/screen1113/source/client/screen_diagnostics.hpp"
#include "stock_pause_prompt.hpp"
#include "stock_resume_progress.hpp"
#include "stock_print_preparation.hpp"
#include "stock_statusbar_warnings.hpp"
#include "openace_command_error.hpp"
#include "wmp_openace_print_notice.hpp"
#include "openace_activity.hpp"
#include "stock_calibration_status.hpp"
#include "stock_maintenance_command.hpp"
#include "stock_calibration_flow.hpp"
#include "stock_guide_calibration.hpp"
#include "stock_home_status.hpp"
#include "stock_bed_level.hpp"
#include "stock_tramming_row.hpp"
#include "stock_bed_temperature.hpp"
#include "stock_raise_bed.hpp"
#include "nozzle_scrub_coordinator.hpp"
#include "stock_identification.hpp"
#include "../standalone_backend.hpp"
#include "manual_command_worker.hpp"
#include "running_now_view.hpp"
#include "preload_view.hpp"
#include "../../openace-compat/screen1113/source/client/native_management.hpp"
#include <atomic>
#include <mutex>
namespace wmp_ui { namespace native {
// Shown when a G-code control is refused during an openACE start-up hold.
static const char hold_edit_refusal[]="openACE is holding the print at start-up. Press Resume or Stop first.";
class Runtime {
 struct CalibrationBinding {Runtime*owner;std::string session,request;bool sequenced=false;mutable unsigned sequence=0;
  int bed_temperature=0; // Maintenance Bed Leveling G29 BED=; 0 sends the worker's G29 unchanged.
  CalibrationBinding(Runtime*o=nullptr,const std::string&s={},const std::string&r={}):owner(o),session(s),request(r){} };
 static const CalibrationBinding*&calibration_invocation(){static thread_local const CalibrationBinding*value=nullptr;return value;}
 CalibrationBinding calibration_binding_;
 bool guide_calibration_=false;
 StockBedLevel bed_level_panel_;
 StockBedTemperature bed_temperature_;
 CalibrationBinding bed_level_binding_;
 std::atomic<int> bed_level_delivery_{0};
 bool bed_level_running_=false;
 // Bed Tramming list row; the held stock START and the CONTINUE handoff.
 StockTrammingRow tramming_row_;void*tramming_start_=nullptr;bool tramming_continue_=false,tramming_continuing_=false;
 StockHomeStatus home_status_;bool home_active_=false,home_delivery_finished_=false,home_terminal_=false;
 std::string home_axes_,home_error_,clearance_ticket_,clearance_seen_ticket_,platform_stall_seen_session_,manual_raise_seen_;std::deque<std::string>home_seen_requests_;
 bool clearance_confirm_=false,clearance_rehome_=false,clearance_confirm_home_=false,platform_stall_panel_=false;
 std::atomic<int> clearance_delivery_{0},platform_restart_delivery_{0},manual_raise_delivery_{0};
 // A "Raise bed" request sent; its clearance record has not appeared yet.
 bool manual_raise_pending_=false;std::string manual_raise_error_;StockRaiseBed raise_bed_;
 std::atomic<bool> clearance_stop_delivery_{false};
 Json clearance_before_;
 bool calibration_reserved_=false,calibration_queued_=false,calibration_running_=false,calibration_save_sent_=false,calibration_cancel_requested_=false;

#ifdef WMP_NATIVE_TEST
 friend struct RuntimeReceiptTest;
#endif
public:
 Runtime(wmp_openace::HttpPort&http,wmp_openace::NativeUi&ui,wmp_openace::UiChannel&channel);
 bool begin_stock_edit(unsigned head,const std::string&field);
 bool initialize();
 // May be called by a stock navigation hook. Actual LVGL work stays on timer.
 // The reset worker can run off the GUI thread: enqueue presentation only.
 void request_factory_command_refusal()noexcept;
 void request_factory_reset_refusal()noexcept{report_rejection("factory reset","Factory reset is disabled by WM+ policy; no reset command sent.");factory_reset_refused_.store(true);}
 bool tools_active()const{return tool_mode_active_;}
 void open_tools();
 void request(int page);
 // The legacy General nozzle page writes on selection. Managed navigation
 // must use our draft editor; an unavailable observation never delegates writes.
 // A stock heater command (M140 S<n>, SET_HEATER_TEMPERATURE for a physical
 // heater) during a start-up hold goes through the hold lend; true when taken.
 bool route_stock_heater(const std::string&command);
 void navigation_refused(const std::string&reason){report_rejection("navigation",reason);std::lock_guard<std::mutex>lock(mutex_);maintenance_refusal_=reason;}
 bool nozzle_navigation(const char*name);
 // Opens a review only. Machine commands remain behind the shared explicit
 // submission path; stale or superseded navigation is consumed, never replayed.
 void request_stock_service(unsigned head,bool load);
 bool settings_block_machine()const;
 bool stock_calibration_reserved(){std::lock_guard<std::mutex>lock(mutex_);return calibration_reserved_;}
 bool begin_stock_calibration();
 bool home_active()const{return home_active_;}
 bool confirmed_cancel_warning(const std::string&text);
 bool home_external_owner(){const auto data_view=stock_snapshot();const auto&data=*data_view;const auto owner=data.value("owner","");return !home_active_&&data.value("fresh",false)&&owner=="AFC";}
 bool begin_home(unsigned action);
 std::string home_control_filament_type(int extruder);
 void update_home(){update_home(*stock_snapshot());}
 void update_home(const Json&data);
 bool update_platform_stall(const Json&data);
 // "Raise bed 25 mm": the guarded lift of a pending lowering-fault offer
 // (platform stall or bottom switch not reached). The backend publishes
 // bed_raise_available only while such an offer exists.
 void install_raise_bed(){raise_bed_.press=[this]{begin_manual_raise();};raise_bed_.install(lv::active_screen());}
 void begin_manual_raise();
 void update_manual_raise(const Json&data);
 static std::string clearance_mark(const Json&record);
 static bool clearance_token(const std::string&ticket);
 static double clearance_lift_distance(const Json&record);
 void submit_clearance(const Json&record,bool home);
 void stop_clearance();
 void update_clearance(const Json&data);
 bool begin_guide_calibration(void*start_button);
 bool refuse_unbound_guide_calibration_send(std::uintptr_t caller);
 void enable_calibration_cancel(wmp_openace::HttpPort&transport);
 // Klipper shut down, failed or disconnected: no request in flight can
 // finish. WM+ panels give way so the stock Ignore/Restart screen (top
 // layer) is reachable. The platform-stall panel stays: it offers RESTART.
 static bool printer_stopped(const Json&data);
 void yield_to_stopped_printer();
 bool request_calibration_cancel();
 bool suppress_cancelled_calibration_send(std::uintptr_t caller);
 void stock_calibration_enqueued(){std::lock_guard<std::mutex>lock(mutex_);if(calibration_reserved_)calibration_queued_=true;}
 void stock_calibration_enqueue_failed(){std::lock_guard<std::mutex>lock(mutex_);if(!calibration_running_)calibration_reserved_=calibration_queued_=false;}
 void finish_stock_calibration_start(){std::lock_guard<std::mutex>lock(mutex_);if(!calibration_queued_&&!calibration_running_)calibration_reserved_=false;}
 void run_stock_calibration_worker(const std::function<void()>&work);
 std::string stock_calibration_command_for_worker(std::uintptr_t caller,const std::string&command);
 // Guided nozzle scrub (nozzle_scrub_coordinator.hpp). The two worker-thread
 // calls pass the request of the vendor worker's own calibration binding.
 bool nozzle_scrub_decided()const{return scrub_.decided();}
 bool offer_nozzle_scrub(void*start_button,bool setup=false){return ui_.profile1113()&&stock_maintenance_allowed()&&scrub_.offer(start_button,setup);}
 void nozzle_scrub_at_offset_stage(const std::function<void(const std::string&inner)>&send);
 // send forwards a command the flow hands out while the park send holds the
 // worker for the re-check; without it the worker is not held there.
 bool withhold_offset_send(std::uintptr_t caller,const std::function<void(const std::string&inner)>&send=std::function<void(const std::string&)>());
 void update_stock_calibration(){update_stock_calibration(*stock_snapshot());}
 void update_stock_calibration(const Json&snapshot);
 void leave_stock_calibration();
 static std::string calibration_cancel_hold(const Json&data,bool allow_incomplete_retry);
 std::string stock_maintenance_reason(){return stock_maintenance_reason(*stock_snapshot());}
 std::string stock_maintenance_reason(const Json&data);
 void print_preparation_navigation(const char*name){print_preparation_.navigation(name);openace_print_notice_.navigation(name);resume_progress_.navigation(name);openace_activity_.navigation(name);}
 bool stock_maintenance_allowed(){return stock_maintenance_reason().empty();}
 void request_maintenance_refusal();
 void update_identification(){update_identification(*stock_snapshot());}
 void update_identification(const Json&data);
 bool identification_blocks_navigation(){const auto data_view=stock_snapshot();const auto&data=*data_view;identification_flow_.observe(data);return identification_flow_.blocks_navigation(data);}
 void stock_identification_created(void*page,bool setup=false){if(setup)onboarding_=true;identification_panel_.created(page,setup);update_identification();}
 void submit_identification();
 void set_calibration_sender(std::function<bool(const std::string&)> callback){calibration_sender_=std::move(callback);}
 // A calibration run is still out: its worker is running or waiting at its
 // result (the vendor page shows the result, status 14, until DONE). Leaving
 // the page does not end it; Calibration returns to it.
 bool calibration_run_open();
 bool calibration_navigation(const char*name);
 bool reject_action(const char*action,const std::string&why){stock_filament_.message(why);stock_filament_.ace_controls().editor_notice(why);report_rejection(action,why);return false;}
 void begin_onboarding(){onboarding_=true;stock_filament_.onboarding(true);request(7);}
 // The exact stock Files shell call is suppressed while setup is managed;
 // browsing is read-only with respect to the setup-completion marker.
 bool onboarding_active()const{return onboarding_;}
 bool onboarding_file_navigation(const char*){return false;}
 void set_finish_onboarding(std::function<bool()> callback){finish_onboarding_=std::move(callback);}
 bool finish_onboarding();
 // Called after the original stock constructor returns, on the LVGL thread.
 void stock_filament_created(void*page){solid_colour_.close();stock_identity_.cancel();stock_picker_.retire();stock_filament_.created(page);}
 void stock_calibration_created(void*page,void*factory_title=nullptr);
 void stock_about_created(void*page){diagnostics_.created(page);diagnostics_.update(*stock_snapshot());}
 bool print_preparation_hides(void*object)const{return print_preparation_.hides(object);}
 void before_home_visibility_update(){print_preparation_.before_stock_visibility_update();}
 void after_home_visibility_update(){print_preparation_.after_stock_visibility_update();}
 void stock_home_refreshed();

 void stock_picker_cancel();
 void stock_picker_opened(void*modal){if(stock_identity_.active()&&stock_edit_field_!="brand"&&!stock_picker_.bind_owned(modal))stock_identity_.cancel();}
 // 0: vendor-owned; 1: consume stale/unbound event; 2: current WM+ modal.
 int stock_picker_gate(void*target)const{return !stock_material_owned_?0:stock_identity_.active()&&stock_picker_.accepts(target)?2:1;}
 void* stock_picker_modal()const{return stock_picker_.modal();}
 bool stock_filament_event(void*event){return stock_filament_.intercept(event);}
 // The original material callback writes the vendor INI immediately. Once
 // this picker belongs to WM+, consume it and use the typed backend instead.
 bool stock_material_pick(const std::string&material);
 bool stock_colour_pick(unsigned index);
 bool stock_identity_pick(const std::string&field,const std::string&value);
 // Called only during bootstrap; this transport never shares the service POST.
 void enable_probe_editor(wmp_openace::HttpPort&transport,wmp_openace::HttpPort&stop);
 bool tramming_available(const Json&data)const;
 void install_tramming_row();
 bool offer_tramming(void*start_button);
 void continue_tramming();
 void install_bed_temperature();
 void refresh_bed_temperature();
 void bind_bed_temperature();
 void start_bed_level(const std::string&stage);
 void update_bed_level(const Json&data);
 void open_probe_editor();
 void probe_editor_created(void*page,std::function<void()> close);
 bool begin_probe_editor(const std::string&request);
 bool probe_editor_action(const std::string&action,const std::string&step="");
 Json probe_editor_delivery(){return probe_editor_delivery(*stock_snapshot());}
 Json probe_editor_delivery(const Json&data);

 void enable_print_cancel(wmp_openace::HttpPort&transport);
 void enable_print_cancel_resolution(wmp_openace::HttpPort&transport);
 std::string resume_command();
 std::string main_resume_hold();
 bool pause_filament_change();
 bool send_resume();
 std::string openace_warning_caption();
 // True takes a refused openACE command away from the stock WARNING popup;
 // the next GUI step shows it (openace_command_error.hpp).
 bool openace_command_error(const char*text);
 bool stock_runout_warning_obsolete(const char*text);
 bool backend_runout_owned();
 void enable_dryer(wmp_openace::HttpPort&transport);
 void enable_attention(wmp_openace::HttpPort&transport){attention_.enable(transport);}
 bool standalone_mapping_owned();
 Json retired_openace_warnings();
 void note_stock_pause_request();
 bool pause_waiting_for_swap()const{return pause_swap_notice_.load();}
 std::string home_activity_caption();
 // True consumes the stock command, so the vendor quick-stop and PLR file
 // removal never run; the cancel worker sends CANCEL_PRINT.
 bool route_print_cancel();
 Json completed_print_summary();
 bool request_completed_thumbnail(const std::string&file,std::uint64_t generation,const Json&revision);
 Json completed_thumbnail(std::uint64_t generation);
 std::string stopped_job_file();
 // Called only during bootstrap, before publishing the runtime pointer.
 void enable_recovery(wmp_openace::HttpPort&command,wmp_openace::HttpPort&stop,wmp_openace::HttpPort&resolution);
 void native_continue_started(std::function<void()>done);
 void finish_native_continue(const Json&result,const std::string&owned_id);
 bool select_recovery(unsigned version,const std::string&file,const std::string&checkpoint,
                      const std::string&checkpoint_hash,const std::string&job_hash);
 void finish_native_discard(const Json&r);
 bool native_discard_active()const{return bool(native_discard_done_);}
 bool native_discard_blocks_prompt();
 bool request_native_discard(std::function<void()>done);
 bool request_recovery_review(unsigned reason);
 // Configure once before Runtime is published to GUI/status threads.
 ~Runtime();
 void enable_background(wmp_openace::HttpPort&commands,wmp_openace::HttpPort&preview,wmp_openace::HttpPort&off);
 void enable_usb(wmp_openace::HttpPort&transport,const std::string&root);
 void set_local_preview(std::function<void(void*,const std::string&)>open){local_preview_=std::move(open);}
 bool prepare_usb_preview(const std::string&path);
 bool usb_preview_created(const StockPreviewWidgets&widgets){usb_parent_=widgets.page;return usb_preview_.attach(widgets);}
 bool prepare_stock_preview(const std::string&path,bool leveling,bool timelapse,bool available);
 // The next stock preview of this path comes from the completion Re-print.
 void arm_reprint_mapping(const std::string&path){reprint_path_=path;}
 bool stock_preview_created(const StockPreviewWidgets&widgets,const std::string&white);
 bool active()const{return cancel_progress_.active()||recovery_progress_.active()||usb_preview_.active()||stock_preview_.active()||text_keyboard_.active()||filament_procedure_.active()||nozzle_editor_.active()||preload_.progress_shown();}
 void set_stock_navigation(std::function<void(const char*)> fn){stock_=std::move(fn);}
 // The current page's status bar, for the running-operations icon.
 void set_statusbar(std::function<void*()> fn){statusbar_=std::move(fn);}
 void enable_manual_commands(wmp_openace::HttpPort&command,wmp_openace::HttpPort&stop);
 void enable_status_subscription(){feed_.reset(new MoonrakerStatusFeed);}
 void worker_step(std::int64_t now)noexcept;
 void gui_step()noexcept;
private:
 StockDiagnostics diagnostics_;
 AttentionSignal attention_;
 StockPausePrompt pause_prompt_;
 StockNotice dock_rehome_notice_;
 std::string dock_rehome_shown_,dock_rehome_prompt_,dock_rehome_waiting_,dock_rehome_message_;
 std::atomic<bool>dock_rehome_pending_{false};
 StockResumeProgress resume_progress_;
 std::string resume_request_session_,resume_request_job_;
 std::int64_t resume_request_until_=0;
 Json resume_pause_requested_,resume_pause_displayed_,resume_pause_notice_operation_;
 std::string resume_pause_notice_;
 std::int64_t resume_pause_notice_until_=0;
 bool resume_pause_refused_=false;
 bool filament_pause_refused(const Json&operation);
 void set_resume_pause_notice(const Json&operation,const std::string&message,bool refused=false);
 static bool filament_pause_stopping(const Json&data);
 static Json filament_pause_context(const Json&data);

 std::string openace_resume_hold(const Json&data);
 bool resume_request_waiting(const Json&data);
 std::unique_ptr<RecoveryResolutionWorker>resolution_worker_;std::string recovery_hold_shown_;Json recovery_hold_view_=Json::object();
 std::unique_ptr<RecoveryRetirementWorker>retirement_worker_;std::string retirement_view_id_,recovery_display_id_;Json recovery_invalid_view_=Json::object();
 std::atomic<unsigned>blocked_recovery_reason_{0};
 std::string saved_print_offer_shown_,saved_print_offer_retry_;
 std::function<void()>native_continue_done_;std::string native_continue_previous_id_;
 std::function<void()>native_discard_done_; // GUI-thread-only popup ownership
 std::unique_ptr<PrintCancelResolutionWorker>cancel_resolution_worker_;std::string cancel_hold_shown_,cancel_hold_session_;Json cancel_hold_view_=Json::object();
 StockProbeEditor probe_editor_panel_;
 std::unique_ptr<ProbeEditorWorker>probe_editor_worker_;
 std::unique_ptr<CalibrationCancelWorker>calibration_cancel_worker_;
 std::unique_ptr<PrintCancelWorker>cancel_worker_;StockRecoveryProgress cancel_progress_;std::atomic<bool>show_cancel_{false};std::string silent_stop_id_;
 std::unique_ptr<RecoveryWorker>recovery_worker_;StockRecoveryProgress recovery_progress_;std::atomic<bool>show_recovery_{false};
 StockCalibrationStatus calibration_status_,guide_calibration_status_;
 StockPrintPreparation print_preparation_;
 OpenAcePrintNotice openace_print_notice_;OpenAceActivity openace_activity_;
 // Operations reachable from the status-bar icon (running_now*.hpp).
 RunningNow running_now_;RunningNowView running_now_view_;std::function<void*()>statusbar_;
 Json running_discarded_=Json::array();std::string pending_reopen_;
 std::string running_scrub_; // the scrub's RunningNow state at the last update_running_now
 void update_running_now(const Json&data);
 // Auto-preload (runtime_preload.hpp): pages in the Filament editor, the
 // load's progress, its RunningNow entries and RELEASE/LOAD G-code.
 PreloadFlow preload_;bool preload_navigate_=false;unsigned preload_wait_=0;
 std::string preload_move_,preload_save_receipt_,preload_saved_,running_preload_;
 std::deque<std::pair<std::string,std::string>>preload_scripts_,preload_replies_; // under mutex_
 void update_preload(const Json&data,bool requested);
 bool preload_idle(const Json&data,bool requested);
 bool open_preload(const std::string&head);
 void preload_action(const std::string&id);
 void preload_leave(const std::string&move);
 void preload_move(const std::string&move);
 bool preload_send(const std::string&kind,const std::string&script);
 // A tap on the icon or a row of its list. Opening an entry views it.
 void open_running(const std::string&key);
 // On the head's tool page (opened by open_running): its procedure dialog.
 void reopen_running();
 void save_calibration();
  // The command's own reply (respond_info), from the G-code store: the last
  // line that is one of WMP_DISCARD_BED_MESH's texts.
  static std::string bed_mesh_discard_reply(const std::string&body);
  // Discard is offered for a pending "default" mesh only while the backend
  // can discard it; PID and shaper results alone can always be set aside.
  static bool calibration_discard_offered(const Json&data);
 // Never restarts Klipper. A new "default" mesh is discarded by the backend
 // (WMP_DISCARD_BED_MESH restores the saved mesh and drops only that
 // pending item); other results stay until the next restart. The badge
 // stays away for every section pending now.
 void discard_calibration();
 // mutex_ held. The latest status is fresh and reports that the backend will
 // admit the early save for this worker's attempt.
 bool early_save_available_locked(const CalibrationBinding&b)const;
 StockIdentification identification_panel_;StockIdentificationFlow identification_flow_;
 StockCalibrationFlow calibration_flow_;std::function<bool(const std::string&)>calibration_sender_;
 bool onboarding_=false;std::function<bool()>finish_onboarding_;
 bool filament_owner_openace_=false;std::string pending_external_load_;
 wmp_openace::HttpPort&http_;wmp_openace::NativeUi&ui_;wmp_openace::UiChannel&channel_;
 wmp_openace::ScreenWorker worker_;wmp_openace::NativeScreen legacy_;OpenAceBackend backend_;StandaloneBackend standalone_,filament_settings_;NativeBackend native_backend_;App app_;bool verified_=false;HomeMini mini_;PrintContext print_context_;bool print_context_ready_=false;
 StockTextKeyboardHost text_keyboard_;
 std::unique_ptr<UsbCopyWorker>usb_worker_;StockUsbPreview usb_preview_;std::string usb_root_,usb_path_;std::uint64_t usb_origin_=0;void*usb_parent_=nullptr;
 Json usb_error_=Json::object();std::function<void(void*,const std::string&)>local_preview_;
 std::uint64_t preview_app_publication_=0;bool preview_app_fresh_=false;
 StockPreviewPage stock_preview_;bool native_preview_session_=false;std::string native_previous_operation_,reprint_path_;
 StockFilamentNative stock_filament_;StockTemperatureKeypad temperature_keypad_;StockFilamentProcedure filament_procedure_;StockNozzleEditor nozzle_editor_;
 StockIdentityEdit stock_identity_;Json stock_edit_operation_;bool stock_ace_edit_=false,stock_material_owned_=false;std::string stock_edit_receipt_,stock_edit_field_;unsigned stock_edit_head_=4;
 StockPickerLifetime stock_picker_;SolidColourPicker solid_colour_;
 FilamentServiceClient filament_client_;std::unique_ptr<ManualCommandWorker>manual_worker_;
 std::unique_ptr<DryerWorker>dryer_worker_;
 bool ace_mode_active_=false,tool_mode_active_=false;unsigned tool_head_=0;int tool_step_=10;std::array<int,4>tool_targets_{{220,220,220,220}};std::string tool_receipt_,tool_busy_action_,tool_busy_head_;
 struct QueuedJog{Request request;Json context;};
 std::deque<QueuedJog> jog_queue_;
 bool tool_jog_queue_active_=false;
 StockNotice filament_refusal_notice_;
 StockNotice maintenance_notice_;std::string recovery_tool_notice_;std::string maintenance_refusal_,factory_command_reason_,openace_refusal_;
 StockNotice factory_reset_notice_;std::atomic<bool>factory_reset_refused_{false},factory_command_refused_{false};
 std::atomic<int>requested_{-1};std::function<void(const char*)>stock_;
 StatusViewer gui_status_,home_mini_status_; // GUI-only readers of status_, under mutex_.
 Json receipt_cache_=Json::object();
 Json subscription_status_; // Worker-owned projection input for the current subscription.
 std::unique_ptr<MoonrakerStatusFeed> feed_;std::int64_t subscription_receipt_=-1;
 OpenAceInventoryView inventory_;std::uint64_t inventory_epoch_=0;
 std::atomic<bool> ace_editor_needed_{false};
 bool previous_editor_demand_=false;
 Json editor_cache_=Json::object(),editor_attempt_;
 bool previous_details_=false,previous_material_visible_=false;
 std::uint64_t preview_feed_epoch_=0;
 Json read_screen_metadata(const std::string&section,const std::string&session,const Json&revision);
 std::string review_session_;Json review_revision_;
 std::string core_session_;Json core_revision_,core_values_;
 OpenAceScreenPoll openace_screen_poll_;MaterialPoll material_poll_;MaterialDetailsPoll material_details_;bool idle_poll_=false;
 std::mutex mutex_;StatusStore status_;Json objects_=Json::array();std::atomic<bool>filament_details_needed_{false},preview_details_needed_{false};std::string discovery_session_;bool discovery_bound_=false,discovery_pending_=false;std::int64_t discovery_at_=-1,last_poll_=-1000;
 // Declared after mutex_, which it references: destroyed before it.
 NozzleScrubCoordinator scrub_{mutex_,calibration_reserved_,calibration_binding_.request,[this]{return *stock_snapshot();},[this]{return double(ui_.now_ms())/1000.0;}};
 // Selection generation is protected by mutex_; metadata generation belongs to the worker.
 std::string off_message_;
 Json completed_thumbnail_;
 std::uint64_t completed_thumbnail_generation_=0;
 std::unique_ptr<BoundedWorker> command_worker_,preview_worker_,off_worker_,resume_pause_worker_;
 wmp_openace::HttpPort *command_http_=nullptr,*preview_http_=nullptr,*off_http_=nullptr;
 void refresh_preview(const std::string&selected,std::uint64_t generation,std::int64_t now,bool subscribed);
 Json inspected_metadata_; // Preview-worker-only cache; reread only after a file stat change.
 std::uint64_t preview_generation_=0,metadata_generation_=0;
 std::string pause_swap_job_;
 std::atomic<bool> pause_swap_notice_{false};
 static std::string paused_swap_job(const Json&snapshot);
 std::string selected_file_,pending_preview_,metadata_path_,metadata_error_;Json metadata_,selected_options_,pending_options_;std::int64_t metadata_at_=-10000;ThumbnailCache thumbnails_;Json thumbnail_;
 const Json&gui_snapshot();
 bool calibration_cancel_available_locked(const Json&data)const;
 Json calibration_cancel_fields_locked(const Json&data);
 void decorate_calibration_cancel_locked(Json&data);
 // The current status for page code: one shared copy per tick.
 StatusSnapshot stock_snapshot();
 void submit_usb_copy();
 void update_usb_preview();
 void update_stock_preview();
 static bool identity_contains(const Json&observed,const Json&requested);
 void save_ace_identity();
 void open_solid_colour(const std::string&colour);
 void begin_ace_colour(int extra=-1);
 static std::string source_difference(const Json&data,const Json&source);
 void save_unit_draft();
 void remove_unit_draft();

 void refresh_unit_map();
 void begin_unit_rename();
 void begin_adoption_name();
 std::pair<Receipt,Json> submit_configured_adoption(const AceAdoption&draft);
 Receipt submit_adoption(const Json&candidate,const Json&context);
 // Heater changes go straight to Klipper on the independent heater transport.
 // They are never held by another operation: the owner must be able to
 // change or switch off a heater at any time. Klipper enforces its limits.
 bool send_heater_target(unsigned head,int value);
 bool send_physical_off(unsigned head){return send_heater_target(head,0);}
 bool apply_tool_temperature(const Json&,unsigned head,int value);
 // RB-15 start-up hold (runtime_hold.hpp): openACE holds the G-code line, so
 // heater, jog and filament-setting sends go through POST /printer/openace/hold,
 // one command at a time; other G-code from the screen is refused locally.
 // hold_head is the held physical head ("h0".."h3"), or "" if not projected.
 static std::string hold_head(const Json&hold);
 static std::string hold_refusal(const Json&hold);
 Json current_hold();
 // Queues one lend; returns "" when queued, else the plain refusal line.
 // page: the reply goes to the filament page line, else to the screen notice.
 std::string send_hold_run(const Json&hold,BoundedWorker*worker,unsigned key,const std::string&command,
                           const Json&params,const std::string&what,const std::string&unconfirmed,bool page);
 Receipt held_management(const std::string&command);
 void install_hold_routes();
 // A queued jog runs only while the head, its mount and the print stay as
 // they were when it was tapped.
 static Json jog_context(const Json&data);
 // Machine controls wait only while an operation is actually running: a
 // request still on its way to Klipper, or a live running operation.
 bool machine_busy(const Json&data)const;
 // A jog is running on this head: ours on its way, or live movement.
 bool jog_running(const Json&data,const std::string&head)const;
 void submit_jog(const Request&request);
 void tool_action(const std::string&action);
 void update_tool_view(){update_tool_view(*stock_snapshot());}
 bool filament_was_visible_=false;
 void update_tool_view(const Json&snapshot,bool prepare_filament=true);
 void update_stock_edit(){update_stock_edit(*stock_snapshot());}
 bool stock_edit_stale();void abandon_stock_edit(const std::string&message);
 std::string stock_edit_stale_receipt_;std::int64_t stock_edit_stale_since_=0,stock_edit_stale_ms_=10000;
 void update_stock_edit(const Json&snapshot);
 static Json dock_rehome_offer(const Json&data);
 void update_dock_rehome(const Json&data,bool allow);
 void update_home(const Json&data,bool data_changed);
 void close(){pending_preview_.clear();}
 void reconcile(Json&out,const std::shared_ptr<const wmp_openace::UiSnapshot>&snapshot);
 void reconcile_operation(Json&out,const std::shared_ptr<const wmp_openace::UiSnapshot>&snapshot,const Json&op);
};
}}
#include "runtime_wiring.hpp"
#include "runtime_navigation.hpp"
#include "runtime_home.hpp"
#include "runtime_calibration.hpp"
#include "runtime_tramming.hpp"
#include "runtime_filament.hpp"
#include "runtime_hold.hpp"
#include "runtime_toolhead.hpp"
#include "runtime_print.hpp"
#include "runtime_preview.hpp"
#include "runtime_running_now.hpp"
#include "runtime_preload.hpp"
#include "runtime_status.hpp"
#include "runtime_gui_step.hpp"
