// Native unified screen candidate derived from the existing WM+ bootstrap.
// Separate build; does not replace the sealed installed artifact.
#include <cstdlib>
#include "../typed_management.hpp"
#include "native1113_port.hpp"
#include "runtime.hpp"
#include "stock_runout_gate.hpp"
#include "ui/stock_navigation_tabs.hpp"
#include "stock_preview_event_gate.hpp"
#include "stock_preview_loading.hpp"
#include "stock_reprint_gate.hpp"
#include "stock_printed_blob.hpp"
#include "stock_completed_display.hpp"
#include "stock_home_labels.hpp"
#include "stock_statusbar_warnings.hpp"
#include "stock_print_captions.hpp"
#include "stock_job_busy_hook.hpp"
#include "stock_async.hpp"
#include "stock_service_event.hpp"
#include "stock_maintenance_command.hpp"
#include "stock_cancel_route.hpp"
#include "stock_exclude_cancel.hpp"
#include "stock_mapping_backup.hpp"
#include "stock_resume_preheat.hpp"
#include "stock_startup_restart.hpp"
#include "loopback_http.hpp"
#include "usb_copy_http.hpp"
#include "bootstrap_hooks.hpp"
#include "setup_completion.hpp"
#include "touch_frame_hook.hpp"
#include "hook_transaction.hpp"
#include <atomic>
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>
#include <new>
#include <memory>
#include <cerrno>
#include <cstdio>
#include <cstring>
namespace wmp_openace {
using ScreenRuntime=wmp_ui::native::Runtime;
namespace {
using namespace bootstrap;
static std::atomic<TimerCreate> original_create{nullptr};
static std::atomic<ScreenRuntime*> runtime{nullptr};
using StockPage=void(*)(const char*);using StockEvent=void(*)(void*);
using StockShell=std::string(*)(std::string);
static std::atomic<StockShell> original_shell{nullptr};
static std::atomic<void(*)()> original_exclude_object{nullptr};
static std::atomic<StockPage> original_page{nullptr};
using StockMenu=void(*)(void*,unsigned char);
static std::atomic<StockMenu> original_sidebar{nullptr},original_filelist_menu{nullptr},original_setting_menu{nullptr};
static std::atomic<bool> video_page_destination{false};
extern "C" void unified_page_to(const char*)noexcept;
static wmp_ui::native::StockNavigationTabs&navigation_tabs(){
 static auto*value=new wmp_ui::native::StockNavigationTabs;
 return *value;
}
template<std::size_t N>static std::array<void*,N> menu_buttons(std::uintptr_t address){
 std::array<void*,N>result{};auto*source=reinterpret_cast<void*volatile*>(address);
 for(std::size_t i=0;i<N;++i)result[i]=source[i];
 return result;
}
extern "C" void unified_sidebar(void*parent,unsigned char selected)noexcept{try{
 auto original=original_sidebar.load();if(original)original(parent,video_page_destination.load()?1:selected);
}catch(...){} }
extern "C" void unified_filelist_menu(void*parent,unsigned char selected)noexcept{try{
 auto original=original_filelist_menu.load();if(!original)return;original(parent,selected);
 navigation_tabs().files(menu_buttons<3>(wmp_ui::native::stock_filelist_buttons),selected==3);
}catch(...){} }
extern "C" void unified_setting_menu(void*parent,unsigned char selected)noexcept{try{
 if(selected==2){unified_filelist_menu(parent,3);return;}
 auto original=original_setting_menu.load();if(!original)return;
 auto*r=runtime.load();original(parent,selected==1&&r&&r->tools_active()?2:selected);
 navigation_tabs().settings(menu_buttons<5>(wmp_ui::native::stock_setting_buttons));
}catch(...){} }

static std::atomic<StockEvent> original_main_event{nullptr};
static std::atomic<StockEvent> original_preview{nullptr};
static std::atomic<StockEvent> original_preview_event{nullptr};
static std::atomic<void(*)()> original_filament_pause{nullptr};
static std::atomic<void(*)()> original_preview_metadata{nullptr};
static std::atomic<void(*)(std::string)> original_loading_popup{nullptr};
static wmp_ui::native::StockPreviewEventGate preview_event_gate;
static std::atomic<StockEvent> original_filament_setup{nullptr};
static std::atomic<StockEvent> original_filament_event{nullptr};
static std::atomic<StockEvent> original_material_pick{nullptr};
static std::atomic<StockEvent> original_colour_pick{nullptr};
static std::atomic<StockEvent> original_about_setup{nullptr};
static std::atomic<StockEvent> original_calibration_setup{nullptr};
static std::atomic<void(*)()> original_calibration_worker{nullptr};
static std::atomic<StockEvent> original_identification_setup{nullptr};
static std::atomic<StockEvent> original_nozzle_flow_event{nullptr};
static std::atomic<StockEvent> original_maintenance_event{nullptr};
static std::atomic<StockEvent> original_guide_calibration_event{nullptr};
static std::atomic<StockEvent> original_home_event{nullptr};
static std::atomic<StockEvent> original_factory_event{nullptr};
static std::atomic<StockEvent> original_knife_event{nullptr};
static std::atomic<void(*)(std::string)> original_command_sender{nullptr};
static std::atomic<void(*)(int)> original_draw_pop{nullptr};
static std::atomic<void(*)(char*)> original_warning_callback{nullptr};
static std::atomic<void(*)(void*)> original_statusbar_refresh{nullptr};
static std::atomic<void(*)(int)> original_popup_build{nullptr};
static std::atomic<StockEvent> original_popup_event{nullptr};
static wmp_ui::native::StockReprintGate reprint_gate;
static std::atomic<std::uint64_t> popup_generation{0};
static wmp_ui::native::StockCompletedDisplay completed_display;
static std::atomic<bool(*)()> original_is_printing{nullptr};
#include "bootstrap_home_refresh.hpp"
#include "bootstrap_popup_hooks.hpp"
#include "bootstrap_statusbar_hooks.hpp"
// Recovery hooks share the native installation transaction. A second constructor
// must not silently reject them after command_sender has already been patched.
// The recovery-fix module calls this only after binding the native checkpoint
// to the selected filename. Copy bounded arguments synchronously; the runtime
// worker owns subsequent review/delivery, and LVGL runs only on its GUI timer.
extern "C" __attribute__((visibility("default"))) int wmp_managed_recovery_ready(unsigned version)noexcept{
 return version==1&&runtime.load(std::memory_order_acquire)?1:0;
}
extern "C" __attribute__((visibility("default"))) int wmp_managed_recovery_select(
 unsigned version,const char*file,const char*checkpoint,const char*checkpoint_hash,const char*job_hash)noexcept{
 try{
  if(!file||!checkpoint||!checkpoint_hash||!job_hash||(version!=1&&version!=2))return 0;
  if(strnlen(file,4096)>=4096)return 0;
  if(version==1&&(strnlen(checkpoint,32)>=32||strnlen(checkpoint_hash,17)!=16||strnlen(job_hash,17)!=16))return 0;
  auto*screen=runtime.load(std::memory_order_acquire);
  return screen&&screen->select_recovery(version,file,checkpoint,checkpoint_hash,job_hash)?1:0;
 }catch(...){return 0;}
}
// Blocked legacy selections have no executable request. Queue only presentation;
// review/discard still require separate explicit actions from the user.
extern "C" __attribute__((visibility("default"))) int wmp_managed_recovery_review(unsigned version,unsigned reason)noexcept{
 try{
  auto*screen=runtime.load(std::memory_order_acquire);
  return version==1&&screen&&screen->request_recovery_review(reason)?1:0;
 }catch(...){return 0;}
}
// The native reset worker deletes recovery/job/file state before its first
// shell command. Never delegate until the managed reset transaction exists.
extern "C" void unified_factory_reset() noexcept {
 if(auto*screen=runtime.load(std::memory_order_acquire))screen->request_factory_reset_refusal();
}
extern "C" void unified_runout_purge() noexcept {}
extern "C" void unified_resume_check() noexcept {}
extern "C" void unified_filament_pause() noexcept {
 try {auto*r=runtime.load();if(r&&r->backend_runout_owned())return;}catch(...){}
 if(auto original=original_filament_pause.load())original();
}
extern "C" void unified_resume_prepare() noexcept {
 try {
  auto*screen=runtime.load(std::memory_order_acquire);
  if(screen){screen->send_resume();return;}
  auto send=original_command_sender.load();if(send)send("RESUME");
 }catch(...){}
}
extern "C" void unified_exclude_object()noexcept {
 try{
  const auto&name=*reinterpret_cast<const std::string*>(0x4634ef0);
  wmp_ui::native::exclude_with_managed_cancel(name,
   [](const std::string&value){return reinterpret_cast<bool(*)(const std::string&)>(0x545598)(value);},
   []{auto*r=runtime.load();return !r||r->route_print_cancel();},
   []{auto original=original_exclude_object.load();if(original)original();});
 }catch(...){}
}
extern "C" __attribute__((noinline)) std::string unified_shell(std::string command){
 const auto caller=reinterpret_cast<std::uintptr_t>(__builtin_extract_return_addr(__builtin_return_address(0)));
 auto*screen=runtime.load();
 if(wmp_ui::native::suppress_file_setup_completion(caller,command,screen&&screen->onboarding_active()))return {};
 if(wmp_ui::native::suppress_startup_restart(caller,command))return {};
 if(wmp_ui::native::suppress_startup_discovery(caller,command))return {};
 const char*defaults_owner=std::getenv("WMP_DEFAULTS_OWNER");
 if(wmp_ui::native::suppress_startup_defaults(caller,command,defaults_owner&&std::string(defaults_owner)=="1"))return {};
 auto original=original_shell.load();
 if(!original)throw std::runtime_error("Stock shell trampoline unavailable");
 return original(std::move(command));
}
// Forwards one stock command on behalf of the send that returns to caller.
static void forward_stock_command(std::uintptr_t caller,const std::string&command){
 auto original=original_command_sender.load();if(!original)return;
 const auto preheat=wmp_ui::native::stock_resume_preheat_command(caller,command);
 if(preheat!=command){original(preheat);return;}
 auto*r=runtime.load();
 if(r&&r->refuse_unbound_guide_calibration_send(caller))return;
 if(r&&r->suppress_cancelled_calibration_send(caller))return;
 // A stock heater change during an openACE start-up hold goes through its lend.
 if(r&&r->route_stock_heater(command))return;
 // A stopped brush run ends the offset stage: its probing and park sends are not
 // forwarded. The withheld park clears the vendor's pairing-failed byte only
 // when that byte is 1 and fresh status shows early_save_available; the worker
 // then goes on to its SAVE_CONFIG. Otherwise the byte is left as it is.
 // The park send first holds the worker for the nozzle re-check; the commands
 // sent during that hold leave through the same wrapper as the scrub's.
 if(r&&caller==wmp_ui::native::offset_park){
  if(r->withhold_offset_send(caller,[r,original](const std::string&inner){
   original(r->stock_calibration_command_for_worker(wmp_ui::native::offset_park,inner));}))return;
 }else if(r&&r->withhold_offset_send(caller))return;
 original(r?r->stock_calibration_command_for_worker(caller,command):wmp_ui::native::stock_calibration_command(caller,command));
 // The offset stage begins with this G28. A bound nozzle scrub holds the
 // vendor worker here; its commands leave through the same wrapper, so they
 // carry the worker's session, request and next sequence numbers.
 if(r&&caller==wmp_ui::native::offset_home)
  r->nozzle_scrub_at_offset_stage([r,original](const std::string&inner){
   original(r->stock_calibration_command_for_worker(wmp_ui::native::offset_home,inner));});
}
extern "C" __attribute__((noinline)) void unified_command_sender(std::string command){
 if(wmp_ui::native::route_stock_cancel(command,[]{auto*screen=runtime.load();return !screen||screen->route_print_cancel();}))return;
 const auto caller=reinterpret_cast<std::uintptr_t>(__builtin_extract_return_addr(__builtin_return_address(0)));
 if(caller==0x63dc20){
  auto*screen=runtime.load();
  if(wmp_ui::native::suppress_stock_mapping_backup(caller,command,screen&&screen->standalone_mapping_owned()))return;
 }
 if(wmp_ui::native::refuse_factory_confirmation(caller,
    []{auto*r=runtime.load();return r&&r->stock_maintenance_allowed();},
    []{auto*r=runtime.load();if(r)r->request_factory_command_refusal();}))return;
 if(command=="PAUSE")if(auto*screen=runtime.load())screen->note_stock_pause_request();
 forward_stock_command(caller,command);
}
#include "bootstrap_page_hooks.hpp"
// WM-76 timing only: the part of each vendor refresh spent in WM+.
static std::uint64_t notify_us=0;
static void notify(void*)noexcept {const auto started=wmp_ui::native::perf_now_us();navigation_tabs().refresh();auto*r=runtime.load(std::memory_order_acquire);if(r)r->gui_step();refresh_completed_popup();notify_us=wmp_ui::native::perf_now_us()-started;}
static const RefreshBridge& bridge(){
 static const RefreshBridge value(reinterpret_cast<TimerCallback>(stock_refresh_entry),&notify,true);return value;
}
extern "C" void screen_refresh_wrapper(void*timer)noexcept {
 static std::int64_t previous=-1;
 auto milliseconds=[]()->std::int64_t{timespec t{};return clock_gettime(CLOCK_MONOTONIC,&t)?-1:std::int64_t(t.tv_sec)*1000+t.tv_nsec/1000000;};
 const auto started=milliseconds();
 const auto perf_started=wmp_ui::native::perf_now_us();notify_us=0;
 screen_diagnostics().refresh_calls.fetch_add(1,std::memory_order_relaxed);bridge().invoke(timer);
 record_gui_timing(previous,started,milliseconds());previous=started;
 try{wmp_ui::native::perf_refresh(wmp_ui::native::perf_now_us()-perf_started,notify_us);}catch(...){}
}
extern "C" void*screen_timer_wrapper(TimerCallback requested,std::uint32_t period,void*data)noexcept {
 auto&d=screen_diagnostics();d.timer_calls.fetch_add(1,std::memory_order_relaxed);
 auto original=original_create.load(std::memory_order_acquire);
 if(!original)return nullptr; // Never installed until original trampoline exists.
 try{auto selected=bridge().select(requested,period,data,&screen_refresh_wrapper);
  if(selected!=requested)d.timer_matches.fetch_add(1,std::memory_order_relaxed);
  return original(selected,period,data);}
 catch(...){return nullptr;}
}
#if defined(__aarch64__)
struct HookMemoryOps {
 bool protect(std::uintptr_t address,std::size_t size,bool writable)noexcept {
  return mprotect(reinterpret_cast<void*>(address),size,
                  PROT_READ|PROT_EXEC|(writable?PROT_WRITE:0))==0;
 }
 void flush(std::uintptr_t address,std::size_t size)noexcept {
  __builtin___clear_cache(reinterpret_cast<char*>(address),reinterpret_cast<char*>(address+size));
 }
 void failure(const char*operation,std::uintptr_t address)noexcept {
  const int error=errno;auto&d=screen_diagnostics();
  d.error.store(error);d.address.store(address);d.bootstrap.store(DiagnosticBootstrap::EntryProtectFailed);
  std::fprintf(stderr,"WM+ native hook %s failed at 0x%lx: errno=%d; entry bytes and page permissions are separate outcomes\n",
               operation,static_cast<unsigned long>(address),error);
 }
};
struct NavigationHook {std::uintptr_t entry;void* trampoline;};
static NavigationHook navigation_hooks[]={{0x553b6c,nullptr},{0x519a34,nullptr},{0x537710,nullptr},{0x4f6dec,nullptr},{0x4f667c,nullptr},{0x4f86b8,nullptr},{0x4f8020,nullptr},{0x536958,nullptr},{0x538c7c,nullptr},{0x535958,nullptr},{0x539474,nullptr},{0x50d044,nullptr},{0x50e83c,nullptr},{0x50ecf0,nullptr},{0x50c9bc,nullptr},{0x4b0510,nullptr},{0x529218,nullptr},{0x4b4768,nullptr},{0x614338,nullptr},{0x4b6470,nullptr},{0x52a4cc,nullptr},{0x52a1e4,nullptr},{0x510350,nullptr},{0x50fb98,nullptr},{0x5100c8,nullptr},{0x51a7b4,nullptr},{0x5328b4,nullptr},{0x61b2c4,nullptr},{0x5352e0,nullptr},{0x532da8,nullptr},{0x5303e4,nullptr},{0x64fc84,nullptr},{0x4c41a4,nullptr},{0x4c76dc,nullptr},{0x53d150,nullptr},{0x548078,nullptr},{0x4c6490,nullptr},{0x545924,nullptr},{0x73ca58,nullptr},{0x4b7558,nullptr},{0x51ebf8,nullptr},{0x542308,nullptr},{0x5252f4,nullptr},{0x525a38,nullptr},{0x519600,nullptr},{wmp_ui::native::filament_pause,nullptr},{0x50b7f8,nullptr},{0x526770,nullptr},{0x54c93c,nullptr},{wmp_ui::native::main_filament_updates,nullptr},{wmp_ui::native::stock_control_refresh,nullptr},{wmp_ui::native::stock_statusbar_refresh,nullptr}};
// One timer hook plus every navigation hook; adding an entry grows the transaction.
// Each call is the fourth instruction in its verified 16-byte patch window.
static constexpr std::uintptr_t print_align_calls[]={0x51e4ec,0x51e55c};
constexpr std::size_t startup_hook_count=1+sizeof(print_align_calls)/sizeof(print_align_calls[0])+sizeof(navigation_hooks)/sizeof(navigation_hooks[0]);
using HookTransaction=wmp_ui::native::HookTransaction<HookMemoryOps,startup_hook_count>;
static bool prepare_print_alignment(HookTransaction& transaction) noexcept {
 for (auto call:print_align_calls) {
  std::uint32_t words[4];
  std::memcpy(words,reinterpret_cast<void*>(call-12),sizeof(words));
  const auto target=wmp_ui::native::lv_obj_align_to;
  if (words[3]!=(0x94000000u | ((target-call)/4))) return false;
  words[3]=0xd503201f; // NOP: position_print_captions owns this alignment.
  if (!transaction.add(call-12,words)) return false;
 }
 return true;
}
static bool prepare_navigation_hooks(HookTransaction&transaction)noexcept {
 using namespace wmp_ui::native;
 const std::uintptr_t replacements[]={reinterpret_cast<std::uintptr_t>(&unified_page_to),reinterpret_cast<std::uintptr_t>(&unified_main_event),reinterpret_cast<std::uintptr_t>(&unified_draw_preview),reinterpret_cast<std::uintptr_t>(&unified_setup_filament),reinterpret_cast<std::uintptr_t>(&unified_filament_event),reinterpret_cast<std::uintptr_t>(&unified_material_pick),reinterpret_cast<std::uintptr_t>(&unified_colour_pick),reinterpret_cast<std::uintptr_t>(&unified_preview_event),reinterpret_cast<std::uintptr_t>(&unified_preview_metadata),reinterpret_cast<std::uintptr_t>(&unified_loading_popup),reinterpret_cast<std::uintptr_t>(&unified_schedule_preview_metadata),reinterpret_cast<std::uintptr_t>(&unified_setup_filament_guide),reinterpret_cast<std::uintptr_t>(&unified_retired_guide_worker),reinterpret_cast<std::uintptr_t>(&unified_retired_guide_worker),reinterpret_cast<std::uintptr_t>(&unified_filament_guide_event),reinterpret_cast<std::uintptr_t>(&unified_setup_about),reinterpret_cast<std::uintptr_t>(&unified_nozzle_flow_event),reinterpret_cast<std::uintptr_t>(&unified_maintenance_event),reinterpret_cast<std::uintptr_t>(&unified_command_sender),reinterpret_cast<std::uintptr_t>(&unified_setup_calibration),reinterpret_cast<std::uintptr_t>(&unified_setup_identification),reinterpret_cast<std::uintptr_t>(&unified_retired_identification_event),reinterpret_cast<std::uintptr_t>(&unified_retired_identification_worker),reinterpret_cast<std::uintptr_t>(&unified_setup_guide_identification),reinterpret_cast<std::uintptr_t>(&unified_retired_guide_identification_refresh),reinterpret_cast<std::uintptr_t>(&unified_resume_prepare),reinterpret_cast<std::uintptr_t>(&unified_runout_purge),reinterpret_cast<std::uintptr_t>(&unified_resume_check),reinterpret_cast<std::uintptr_t>(&unified_draw_pop),reinterpret_cast<std::uintptr_t>(&unified_popup_build),reinterpret_cast<std::uintptr_t>(&unified_popup_event),reinterpret_cast<std::uintptr_t>(&unified_shell),reinterpret_cast<std::uintptr_t>(&unified_factory_event),reinterpret_cast<std::uintptr_t>(&unified_legacy_probe_event),reinterpret_cast<std::uintptr_t>(&unified_legacy_probe_event),reinterpret_cast<std::uintptr_t>(&unified_factory_reset),reinterpret_cast<std::uintptr_t>(&unified_knife_event),reinterpret_cast<std::uintptr_t>(&unified_exclude_object),reinterpret_cast<std::uintptr_t>(&unified_evdev_frame),reinterpret_cast<std::uintptr_t>(&unified_calibration_worker),reinterpret_cast<std::uintptr_t>(&unified_main_refresh),reinterpret_cast<std::uintptr_t>(&unified_sidebar),reinterpret_cast<std::uintptr_t>(&unified_filelist_menu),reinterpret_cast<std::uintptr_t>(&unified_setting_menu),reinterpret_cast<std::uintptr_t>(&unified_is_printing),reinterpret_cast<std::uintptr_t>(&unified_filament_pause),reinterpret_cast<std::uintptr_t>(&unified_guide_calibration_event),reinterpret_cast<std::uintptr_t>(&unified_home_event),reinterpret_cast<std::uintptr_t>(&unified_warning_callback),wmp_ui::native::main_common_return,reinterpret_cast<std::uintptr_t>(&unified_control_refresh),reinterpret_cast<std::uintptr_t>(&unified_statusbar_refresh)};
 // Profile initialization verified the complete file and all 32-byte windows.
 // The first eleven hooks, About and Nozzle Flow call through to stock code; their reviewed
 // prologues contain no PC-relative instructions. The guide hooks completely
 // replace stock behavior and must not copy their ADRP instructions to trampolines.
 for(auto&h:navigation_hooks){
  if(&h>=navigation_hooks+11&&h.entry!=0x4b0510&&h.entry!=0x529218&&h.entry!=0x4b4768&&h.entry!=0x614338&&h.entry!=0x4b6470&&h.entry!=0x52a4cc&&h.entry!=0x5352e0&&h.entry!=0x532da8&&h.entry!=0x5303e4&&h.entry!=0x64fc84&&h.entry!=0x4c41a4&&h.entry!=0x4c6490&&h.entry!=0x545924&&h.entry!=0x4b7558&&h.entry!=0x542308&&h.entry!=0x5252f4&&h.entry!=0x525a38&&h.entry!=stock_is_printing&&h.entry!=filament_pause&&h.entry!=guide_calibration_event&&h.entry!=home_event&&h.entry!=warning_callback&&h.entry!=stock_statusbar_refresh)continue;
  const std::size_t size=h.entry==filament_pause?44:h.entry==stock_is_printing?40:32;
  h.trampoline=mmap(nullptr,size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
  if(h.trampoline==MAP_FAILED){h.trampoline=nullptr;screen_diagnostics().error.store(errno);screen_diagnostics().address.store(h.entry);screen_diagnostics().bootstrap.store(DiagnosticBootstrap::MmapFailed);return false;}
  if(h.entry==filament_pause)stock_runout_trampoline(h.trampoline,reinterpret_cast<void*>(h.entry));
  else if(h.entry==stock_is_printing)stock_job_busy_trampoline(h.trampoline,reinterpret_cast<void*>(h.entry));
  else {std::memcpy(h.trampoline,reinterpret_cast<void*>(h.entry),16);write_jump(static_cast<char*>(h.trampoline)+16,h.entry+16);}
  __builtin___clear_cache(static_cast<char*>(h.trampoline),static_cast<char*>(h.trampoline)+size);
  if(mprotect(h.trampoline,size,PROT_READ|PROT_EXEC)){screen_diagnostics().error.store(errno);screen_diagnostics().address.store(h.entry);screen_diagnostics().bootstrap.store(DiagnosticBootstrap::TrampolineProtectFailed);return false;}
 }
 original_warning_callback.store(reinterpret_cast<void(*)(char*)>(navigation_hooks[48].trampoline));
 original_statusbar_refresh.store(reinterpret_cast<void(*)(void*)>(navigation_hooks[51].trampoline));
 original_home_event.store(reinterpret_cast<StockEvent>(navigation_hooks[47].trampoline));
 original_guide_calibration_event.store(reinterpret_cast<StockEvent>(navigation_hooks[46].trampoline));
 original_filament_pause.store(reinterpret_cast<void(*)()>(navigation_hooks[45].trampoline));
 original_sidebar.store(reinterpret_cast<StockMenu>(navigation_hooks[41].trampoline));
 original_filelist_menu.store(reinterpret_cast<StockMenu>(navigation_hooks[42].trampoline));
 original_setting_menu.store(reinterpret_cast<StockMenu>(navigation_hooks[43].trampoline));
 original_is_printing.store(reinterpret_cast<bool(*)()>(navigation_hooks[44].trampoline));
 original_exclude_object.store(reinterpret_cast<void(*)()>(navigation_hooks[37].trampoline));
 original_knife_event.store(reinterpret_cast<StockEvent>(navigation_hooks[36].trampoline));
 original_factory_event.store(reinterpret_cast<StockEvent>(navigation_hooks[32].trampoline));
 original_shell.store(reinterpret_cast<StockShell>(navigation_hooks[31].trampoline));
 original_popup_build.store(reinterpret_cast<void(*)(int)>(navigation_hooks[29].trampoline));
 original_popup_event.store(reinterpret_cast<StockEvent>(navigation_hooks[30].trampoline));
 original_draw_pop.store(reinterpret_cast<void(*)(int)>(navigation_hooks[28].trampoline));
 original_page.store(reinterpret_cast<StockPage>(navigation_hooks[0].trampoline));
 original_main_event.store(reinterpret_cast<StockEvent>(navigation_hooks[1].trampoline));
 original_preview.store(reinterpret_cast<StockEvent>(navigation_hooks[2].trampoline));
 original_filament_setup.store(reinterpret_cast<StockEvent>(navigation_hooks[3].trampoline));
 original_filament_event.store(reinterpret_cast<StockEvent>(navigation_hooks[4].trampoline));
 original_material_pick.store(reinterpret_cast<StockEvent>(navigation_hooks[5].trampoline));
 original_colour_pick.store(reinterpret_cast<StockEvent>(navigation_hooks[6].trampoline));
 original_preview_event.store(reinterpret_cast<StockEvent>(navigation_hooks[7].trampoline));
 original_preview_metadata.store(reinterpret_cast<void(*)()>(navigation_hooks[8].trampoline));
 original_loading_popup.store(reinterpret_cast<void(*)(std::string)>(navigation_hooks[9].trampoline));
 original_about_setup.store(reinterpret_cast<StockEvent>(navigation_hooks[15].trampoline));
 original_nozzle_flow_event.store(reinterpret_cast<StockEvent>(navigation_hooks[16].trampoline));
 original_maintenance_event.store(reinterpret_cast<StockEvent>(navigation_hooks[17].trampoline));
 original_identification_setup.store(reinterpret_cast<StockEvent>(navigation_hooks[20].trampoline));
 original_calibration_setup.store(reinterpret_cast<StockEvent>(navigation_hooks[19].trampoline));
 original_calibration_worker.store(reinterpret_cast<void(*)()>(navigation_hooks[39].trampoline));
 original_command_sender.store(reinterpret_cast<void(*)(std::string)>(navigation_hooks[18].trampoline));
 static_assert(sizeof(replacements)/sizeof(replacements[0])==sizeof(navigation_hooks)/sizeof(navigation_hooks[0]),"hook count mismatch");
 for(unsigned i=0;i<sizeof(navigation_hooks)/sizeof(navigation_hooks[0]);++i){auto&h=navigation_hooks[i];
  unsigned char replacement[16];write_jump(replacement,replacements[i]);
  if(!transaction.add(h.entry,replacement))return false;
 }
 return true;
}
static bool prepare_timer_hook(HookTransaction&transaction)noexcept {
 const auto code=timer_trampoline();
 if(!code)return false;
 original_create.store(code,std::memory_order_release);
 unsigned char replacement[16];write_jump(replacement,reinterpret_cast<std::uintptr_t>(&screen_timer_wrapper));
 return transaction.add(timer_create_entry,replacement);
}
#endif
}
// Intended only for process-start LD_PRELOAD, not hot injection. The final
// shared object is NODELETE: callbacks and the process-lifetime worker cannot
// outlive their code. Unified native hooks own Resume dispatch; the linked
// C compatibility constructor does not install competing hooks in this build.
extern "C" __attribute__((constructor)) void wmp_openace_screen_initialize()noexcept {
#if defined(__aarch64__)
 auto&d=screen_diagnostics();d.bootstrap.store(DiagnosticBootstrap::Started);
 try {
  // Heap ownership is deliberately process-lifetime; no off-GUI destructor can
  // invoke LVGL after its display/task has been deleted.
  (void)bridge(); // Construct callback policy off the GUI thread before publication.
  UiChannel*channel=nullptr;
  auto*ui=open_port(channel);
  if(!ui)return;
  auto*http=new UnifiedLoopbackHttp;
  auto*screen=new ScreenRuntime(*http,*ui,*channel);
  screen->enable_status_subscription();
  screen->print_preparation_navigation(reinterpret_cast<const char*>(0x463c500));
  if(!screen->initialize())return;
  auto*manual_http=new UnifiedLoopbackHttp;auto*manual_stop_http=new UnifiedLoopbackHttp;
  screen->enable_manual_commands(*manual_http,*manual_stop_http);
  auto*dryer_http=new UnifiedLoopbackHttp;screen->enable_dryer(*dryer_http);
  auto*usb_http=new wmp_ui::native::UsbCopyHttp;
  screen->enable_usb(*usb_http,"/home/t13dp/printer_data/gcodes/USB");
  auto*recovery_http=new UnifiedLoopbackHttp;auto*recovery_stop_http=new UnifiedLoopbackHttp;
  auto*resolution_http=new UnifiedLoopbackHttp;
  screen->enable_recovery(*recovery_http,*recovery_stop_http,*resolution_http);
  auto*probe_editor_http=new UnifiedLoopbackHttp;auto*probe_stop_http=new UnifiedLoopbackHttp;
  screen->enable_probe_editor(*probe_editor_http,*probe_stop_http);
  auto*calibration_cancel_http=new UnifiedLoopbackHttp;screen->enable_calibration_cancel(*calibration_cancel_http);
  auto*command_http=new UnifiedLoopbackHttp;auto*preview_http=new UnifiedLoopbackHttp;auto*off_http=new UnifiedLoopbackHttp;
  screen->enable_background(*command_http,*preview_http,*off_http);
  auto*cancel_http=new UnifiedLoopbackHttp;screen->enable_print_cancel(*cancel_http);
  auto*attention_http=new UnifiedLoopbackHttp;screen->enable_attention(*attention_http);
  auto*cancel_resolution_http=new UnifiedLoopbackHttp;screen->enable_print_cancel_resolution(*cancel_resolution_http);
  screen->set_local_preview([](void*parent,const std::string&path){
   *reinterpret_cast<unsigned char*>(0xe643270)=0;
   *reinterpret_cast<std::string*>(0xe643278)=path;
   unified_draw_preview(parent);
  });
  screen->set_calibration_sender([](const std::string&command){auto sender=original_command_sender.load();if(!sender)return false;sender(command);return true;});
#ifndef WMP_NATIVE_TEST
  // The stock status bar holds its warning label (draw_statusbar).
  screen->set_statusbar([]()->void*{auto*label=*reinterpret_cast<void**>(wmp_ui::native::stock_warning_label);
   return wmp_ui::native::stock_object_valid(label)?wmp_ui::native::stock_function<void*(*)(void*)>(wmp_ui::native::lv_obj_get_parent)(label):nullptr;});
#endif
  screen->set_stock_navigation([](const char*name){video_page_destination.store(name&&std::strcmp(name,"camera_page")==0);auto original=original_page.load();if(original)original(name);});
  screen->set_finish_onboarding([](){return wmp_ui::native::finish_setup("/home/t13dp");});
  const long page=sysconf(_SC_PAGESIZE);
  if(page<=0){d.error.store(errno);d.bootstrap.store(DiagnosticBootstrap::PageFailed);diagnostic_log().emit(0);return;}
  HookMemoryOps memory;HookTransaction transaction(memory,static_cast<std::size_t>(page));
  // Prepare all trampolines and entry pages before publishing a single jump.
  // Published stubs stay alive even on rollback: callbacks may be in flight.
  if(!prepare_timer_hook(transaction)||!prepare_navigation_hooks(transaction)||!prepare_print_alignment(transaction)||!transaction.prepare()){
   transaction.rollback();diagnostic_log().emit(0);return;
  }
  navigation_tabs().tools=[](){if(auto*r=runtime.load())r->open_tools();};
  navigation_tabs().video=[](){unified_page_to("camera_page");};
  navigation_tabs().refresh_video_files=[](){wmp_ui::native::stock_function<void(*)()>(wmp_ui::native::stock_refresh_udisk)();};
  runtime.store(screen,std::memory_order_release);
  while(transaction.patch_next()){}
  d.bootstrap.store(DiagnosticBootstrap::HookReady);
  pthread_t thread;
  const int rc=pthread_create(&thread,nullptr,&worker_main<ScreenRuntime>,screen);
  if(!rc){
   const bool permissions_restored=transaction.commit();
   if(permissions_restored)d.bootstrap.store(DiagnosticBootstrap::Running);
   else std::fprintf(stderr,"WM+ native hooks active; restoring executable page permissions failed\n");
   pthread_detach(thread);diagnostic_log().emit(0);
  }else{
   d.error.store(rc);d.bootstrap.store(DiagnosticBootstrap::WorkerFailed);
   const bool permissions_restored=transaction.rollback();
   runtime.store(nullptr,std::memory_order_release);
   std::fprintf(stderr,"WM+ native worker creation failed: rc=%d; stock entry bytes restored; RX permissions %s\n",rc,permissions_restored?"restored":"FAILED");
   diagnostic_log().emit(0);
  }
 }catch(...){runtime.store(nullptr,std::memory_order_release);d.bootstrap.store(DiagnosticBootstrap::Exception);diagnostic_log().emit(0);} // Never unwind into process startup.
#endif
}
}
