// Offline delivery candidate. No installer references this file yet.
#include "bootstrap_hooks.hpp"
#include "screen_runtime.hpp"
#include "loopback_http.hpp"
#include <atomic>
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>
#include <new>
namespace wmp_openace {
namespace {
using namespace bootstrap;
static std::atomic<TimerCreate> original_create{nullptr};
static std::atomic<ScreenRuntime*> runtime{nullptr};
static void notify(void*)noexcept {auto*r=runtime.load(std::memory_order_acquire);if(r)r->gui_step();}
static const RefreshBridge& bridge(){
 static const RefreshBridge value(reinterpret_cast<TimerCallback>(stock_refresh_entry),&notify,true);return value;
}
extern "C" void screen_refresh_wrapper(void*timer)noexcept {
 screen_diagnostics().refresh_calls.fetch_add(1,std::memory_order_relaxed);bridge().invoke(timer);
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
static bool install_timer_hook()noexcept {
 auto&d=screen_diagnostics();
 constexpr std::uintptr_t entry=timer_create_entry;
 const auto code=timer_trampoline();
 if(!code)return false;
 long page=sysconf(_SC_PAGESIZE);
 if(page<=0){d.error.store(errno);d.bootstrap.store(DiagnosticBootstrap::PageFailed);munmap(reinterpret_cast<void*>(code),32);return false;}
 auto start=entry&~(std::uintptr_t(page)-1),end=(entry+16+page-1)&~(std::uintptr_t(page)-1);
 if(mprotect(reinterpret_cast<void*>(start),end-start,PROT_READ|PROT_WRITE|PROT_EXEC)){
  d.error.store(errno);d.bootstrap.store(DiagnosticBootstrap::EntryProtectFailed);
  munmap(reinterpret_cast<void*>(code),32);return false;
 }
 original_create.store(code,std::memory_order_release);
 write_jump(reinterpret_cast<void*>(entry),reinterpret_cast<std::uintptr_t>(&screen_timer_wrapper));
 __builtin___clear_cache(reinterpret_cast<char*>(entry),reinterpret_cast<char*>(entry+16));
 // If restoring RX fails the already-published trampoline must stay alive.
 (void)mprotect(reinterpret_cast<void*>(start),end-start,PROT_READ|PROT_EXEC);
 d.bootstrap.store(DiagnosticBootstrap::HookReady);
 return true;
}
#endif
}
// Intended only for process-start LD_PRELOAD, not hot injection. The final
// shared object is NODELETE: callbacks and the process-lifetime worker cannot
// outlive their code. The existing C Resume/heater hooks are linked unchanged.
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
  auto*http=new LoopbackHttp;
  auto*screen=new ScreenRuntime(*http,*ui,*channel);
  runtime.store(screen,std::memory_order_release);
  if(!install_timer_hook()){runtime.store(nullptr,std::memory_order_release);diagnostic_log().emit(0);return;}
  pthread_t thread;
  const int rc=pthread_create(&thread,nullptr,&worker_main<ScreenRuntime>,screen);
  if(!rc){d.bootstrap.store(DiagnosticBootstrap::Running);pthread_detach(thread);}
  else{d.error.store(rc);d.bootstrap.store(DiagnosticBootstrap::WorkerFailed);diagnostic_log().emit(0);}
 }catch(...){d.bootstrap.store(DiagnosticBootstrap::Exception);diagnostic_log().emit(0);} // Never unwind into process startup.
#endif
}
}
