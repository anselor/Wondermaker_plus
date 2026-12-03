// SPDX-License-Identifier: GPL-3.0-or-later
// Start-up pieces shared by the screen1113 and unified bootstraps.
#pragma once
#include "native1113_port.hpp"
#include "worker_bridge.hpp"
#include "refresh_bridge.hpp"
#include "timer_windows.hpp"
#include "screen_diagnostics.hpp"
#include <cerrno>
#include <cstring>
#include <ctime>
#include <sys/mman.h>
namespace wmp_openace {
namespace bootstrap {
using TimerCallback=RefreshBridge::Callback;
using TimerCreate=void*(*)(TimerCallback,std::uint32_t,void*);
constexpr std::uintptr_t timer_create_entry=0x6cf084;
constexpr std::uintptr_t stock_refresh_entry=0x553de8;
#if defined(__aarch64__)
inline ScreenDiagnosticLog&diagnostic_log(){static ScreenDiagnosticLog log;return log;}
// LDR x16,#8; BR x16; followed by the 64-bit destination: 16 bytes.
inline void write_jump(void*destination,std::uintptr_t address){
 const std::uint32_t code[]={0x58000050U,0xd61f0200U};
 std::memcpy(destination,code,8);std::memcpy(static_cast<char*>(destination)+8,&address,8);
}
// Verifies the stock timer-create and refresh windows, then returns an
// executable copy of the first 16 timer-create bytes that continues at
// entry+16. Records the failure and returns nullptr otherwise.
inline TimerCreate timer_trampoline()noexcept {
 auto&d=screen_diagnostics();
 if(std::memcmp(reinterpret_cast<void*>(timer_create_entry),timer_window,32)){
  d.bootstrap.store(DiagnosticBootstrap::TimerMismatch);d.address.store(timer_create_entry);return nullptr;}
 if(std::memcmp(reinterpret_cast<void*>(stock_refresh_entry),refresh_window,32)){
  d.bootstrap.store(DiagnosticBootstrap::RefreshMismatch);d.address.store(stock_refresh_entry);return nullptr;}
 void*code=mmap(nullptr,32,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
 if(code==MAP_FAILED){d.error.store(errno);d.bootstrap.store(DiagnosticBootstrap::MmapFailed);return nullptr;}
 std::memcpy(code,reinterpret_cast<void*>(timer_create_entry),16);write_jump(static_cast<char*>(code)+16,timer_create_entry+16);
 __builtin___clear_cache(static_cast<char*>(code),static_cast<char*>(code)+32);
 if(mprotect(code,32,PROT_READ|PROT_EXEC)){d.error.store(errno);d.bootstrap.store(DiagnosticBootstrap::TrampolineProtectFailed);munmap(code,32);return nullptr;}
 return reinterpret_cast<TimerCreate>(code);
}
// Creates the UI channel and native port. Returns nullptr, after releasing
// both, when this process is not the profiled stock client.
inline Native1113Port*open_port(UiChannel*&channel){
 auto&d=screen_diagnostics();
 channel=new UiChannel;
 auto*ui=new Native1113Port([channel](const std::string&c){return channel->enqueue(c);});
 if(!ui->initialize()){
  d.bootstrap.store(DiagnosticBootstrap::ProfileRejected);
  // Inherited LD_PRELOAD also reaches stock helper executables. Only a
  // recognized client with a mismatched native window needs a failure file.
  if(d.address.load(std::memory_order_relaxed)){(void)diagnostic_log().open_process_file();diagnostic_log().emit(0);}
  delete ui;delete channel;channel=nullptr;return nullptr;
 }
 (void)diagnostic_log().open_process_file();
 return ui;
}
// Process-lifetime background worker: one runtime step and one diagnostic
// emission every 250 ms.
template<class Runtime>
void*worker_main(void*arg)noexcept {
 auto*r=static_cast<Runtime*>(arg);
 for(;;){
  try {timespec t{};if(!clock_gettime(CLOCK_MONOTONIC,&t)){
   const auto now=std::int64_t(t.tv_sec)*1000+t.tv_nsec/1000000;
   r->worker_step(now);diagnostic_log().emit(now);}
  }catch(...){}
  timespec wait{0,250000000};while(nanosleep(&wait,&wait)&&errno==EINTR){}
 }
}
#endif
}
}
