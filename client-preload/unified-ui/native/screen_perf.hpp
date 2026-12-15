// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Screen CPU timing (WM-76), measurement only: no behaviour depends on it.
// Each section keeps its total, count, longest single run and the runs over
// 50 ms, in relaxed atomics (the GUI thread and the status worker write;
// the GUI thread reads). steady_clock only; nothing here allocates.
//   stock      the vendor refresh callback without WM+ gui_step
//   gui_step   WM+ gui_step, split into the laps below
//   worker_*   the status worker: whole poll, Moonraker query, decode and
//              projection, and delivery
// Once a minute the GUI thread writes one line to wmp-screen.log and starts
// a new interval. A refresh over 100 ms writes its own line with the slowest
// gui_step lap of that refresh.
#include "../screen_log.hpp"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
namespace wmp_ui { namespace native {
enum class Perf:unsigned{stock,gui_step,scrub,home,notices,recovery,controls,calibration,resume,preparation,openace,
 running,preload,previews,filament,worker_poll,worker_query,worker_project,worker_full,worker_deliver,count};
inline const char*perf_name(Perf p){
 static const char*names[]={"stock","gui_step","scrub","home","notices","recovery","controls","calibration","resume","preparation","openace",
  "running","preload","previews","filament","worker_poll","worker_query","worker_project","worker_full","worker_deliver"};
 return names[unsigned(p)];
}
struct PerfCounter{std::atomic<std::uint64_t>total_us{0},count{0},max_us{0},over50{0};};
struct ScreenPerf{
 PerfCounter c[unsigned(Perf::count)];
 std::uint64_t interval_start_us=0; // GUI thread only
 // The current refresh's slowest gui_step lap (GUI thread only).
 Perf tick_slowest=Perf::count;std::uint64_t tick_slowest_us=0;
};
inline ScreenPerf&screen_perf(){static ScreenPerf value;return value;}
inline std::uint64_t perf_now_us(){
 return std::uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
inline void perf_add(Perf p,std::uint64_t us){
 auto&c=screen_perf().c[unsigned(p)];
 c.total_us.fetch_add(us,std::memory_order_relaxed);c.count.fetch_add(1,std::memory_order_relaxed);
 if(us>50000)c.over50.fetch_add(1,std::memory_order_relaxed);
 auto seen=c.max_us.load(std::memory_order_relaxed);
 while(us>seen&&!c.max_us.compare_exchange_weak(seen,us,std::memory_order_relaxed)){}
}
// Laps through gui_step: lap(p) charges the time since the previous lap to p.
class PerfLaps{
 std::uint64_t at_;
public:
 PerfLaps():at_(perf_now_us()){}
 void lap(Perf p){
  const auto now=perf_now_us(),us=now-at_;at_=now;perf_add(p,us);
  auto&s=screen_perf();if(us>s.tick_slowest_us){s.tick_slowest_us=us;s.tick_slowest=p;}
 }
};
// One refresh: the vendor callback total and the part spent in gui_step.
// Called on the GUI thread after each refresh; writes the minute line and
// any slow-refresh line.
inline void perf_refresh(std::uint64_t total_us,std::uint64_t gui_us){
 auto&s=screen_perf();
 perf_add(Perf::stock,total_us>gui_us?total_us-gui_us:0);perf_add(Perf::gui_step,gui_us);
 if(total_us>100000){
  char line[160];
  std::snprintf(line,sizeof line,"WM+ slow screen refresh: %llu ms (stock %llu ms, gui_step %llu ms; slowest %s %llu ms)",
   (unsigned long long)(total_us/1000),(unsigned long long)((total_us>gui_us?total_us-gui_us:0)/1000),(unsigned long long)(gui_us/1000),
   s.tick_slowest==Perf::count?"none":perf_name(s.tick_slowest),(unsigned long long)(s.tick_slowest_us/1000));
  screen_log(line);
 }
 s.tick_slowest=Perf::count;s.tick_slowest_us=0;
 const auto now=perf_now_us();
 if(!s.interval_start_us){s.interval_start_us=now;return;}
 if(now-s.interval_start_us<60000000)return;
 // name=total_ms/count/max_ms/over50 for each section with any runs.
 char line[1600];int used=std::snprintf(line,sizeof line,"WM+ screen time over %llu s:",(unsigned long long)((now-s.interval_start_us)/1000000));
 for(unsigned i=0;i<unsigned(Perf::count)&&used>0&&used<int(sizeof line)-80;++i){
  auto&c=s.c[i];
  const auto count=c.count.exchange(0,std::memory_order_relaxed),total=c.total_us.exchange(0,std::memory_order_relaxed);
  const auto max=c.max_us.exchange(0,std::memory_order_relaxed),over=c.over50.exchange(0,std::memory_order_relaxed);
  if(!count)continue;
  used+=std::snprintf(line+used,sizeof line-std::size_t(used)," %s=%llu/%llu/%llu/%llu",perf_name(Perf(i)),
   (unsigned long long)(total/1000),(unsigned long long)count,(unsigned long long)(max/1000),(unsigned long long)over);
 }
 screen_log(line);s.interval_start_us=now;
}
}}
