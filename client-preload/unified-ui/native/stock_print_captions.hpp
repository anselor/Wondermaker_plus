// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_home_labels.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace wmp_ui { namespace native {
// Sample the original duration in 40 ms intervals. LVGL skips its redraw
// callback when two consecutive samples have the same pixel offset.
inline int filename_scroll_offset(int start,int end,int elapsed,int duration) {
 if(elapsed<=0)return start;
 if(duration<=0||elapsed>=duration)return end;
 const int sampled=elapsed-elapsed%40;
 return int(start+(std::int64_t(end)-start)*sampled/duration);
}

#if defined(__aarch64__)
inline int filename_scroll_path(const void* animation) {
 // Firmware 1.1.13 lv_anim_path_linear reads these four consecutive fields.
 int fields[5];
 std::memcpy(fields,static_cast<const char*>(animation)+0x40,sizeof(fields));
 return filename_scroll_offset(fields[0],fields[2],fields[4],fields[3]);
}
inline void pace_filename_scroll() {
 void* label=*reinterpret_cast<void* const*>(0x386d048);
 if(!label)return;
 using Exec=void(*)(void*,int);
 const auto find=stock_function<void*(*)(void*,Exec)>(0x6c4994); // lv_anim_get
 auto* animation=static_cast<char*>(find(label,stock_function<Exec>(0x6dc4e0))); // set_ofs_x_anim
 if(!animation)return;
 using Path=int(*)(const void*);
 Path path;
 std::memcpy(&path,animation+0x38,sizeof(path));
 if(path==stock_function<Path>(0x6c4b08)){ // lv_anim_path_linear
  path=&filename_scroll_path;
  std::memcpy(animation+0x38,&path,sizeof(path));
 }
}
#else
inline void pace_filename_scroll() {}
#endif

// Remaining time of 100 hours or more as days and hours, so the caption stays
// on one line in the half-bar box. Empty below that; the stock text is used.
inline std::string long_remaining_text(int seconds) {
 const int hours=seconds/3600;
 if (hours<100) return {};
 const int days=hours/24;
 std::string text=std::to_string(days)+"d";
 if (days<100) text+=" "+std::to_string(hours%24)+"h";
 return text;
}

// The stock full refresh also publishes the filename and thumbnail. Leave its
// complete path in charge when requested, and when inputs cannot be converted.
inline void refresh_print_captions() {
 if (!stock_function<bool(*)()>(stock_is_printing)()) return;
 const auto full=stock_function<void(*)()>(main_update_printing);
 const bool full_refresh=*reinterpret_cast<const unsigned char*>(0x384e060);
 if (full_refresh) full();
 auto widgets=reinterpret_cast<void* const*>(0x386d050);
 const auto unknown_time=[&](){
  if (!full_refresh) full();
  home_status_label(widgets[3],"— left");
 };

 const auto read_int=[](std::uintptr_t a){return *reinterpret_cast<const int*>(a);};
 const auto read_float=[](std::uintptr_t a){return *reinterpret_cast<const float*>(a);};
 const auto start=read_int(0xe645530);
 const auto position=std::int64_t(read_int(0xe64587c))-start;
 const auto length=std::int64_t(read_int(0xe645534))-start;
 const float duration=read_float(0xe645454);
 const float speed=read_float(0xe645854);
 const int estimated=read_int(0xe64552c);
 const bool interrupted=*reinterpret_cast<const std::string*>(0xe644fd0)=="True";
 const int recovery=interrupted?read_int(0xe645058):0;
 if (!std::isfinite(duration)||duration<0||duration>=float(std::numeric_limits<int>::max())
     ||!std::isfinite(speed)||speed<=0||estimated<0||recovery<0
     ||position>std::numeric_limits<int>::max()||length>std::numeric_limits<int>::max()) {unknown_time();return;}
 const auto elapsed64=std::int64_t(int(duration))+recovery;
 if (elapsed64>std::numeric_limits<int>::max()) {unknown_time();return;}
 int elapsed=int(elapsed64);
 const bool progress_known=position>0&&length>0;
 const float fraction=progress_known?float(position)/float(length):0;
 const int percent=int(std::min(100.f,fraction*100.f));
 char caption[48];
 int total;
 if (percent>=50) {
  total=stock_function<int(*)(int,int,float)>(0x51ef98)(elapsed,estimated,fraction);
 } else {
  const float scaled=float(estimated)/speed;
  if (!std::isfinite(scaled)||scaled>=float(std::numeric_limits<int>::max())) {unknown_time();return;}
  total=int(scaled);
  elapsed=std::min(elapsed,total);
 }
 if (progress_known) {
  if (stock_function<int(*)(void*)>(lv_bar_get_value)(widgets[0])!=percent)
   stock_function<void(*)(void*,int,int)>(lv_bar_set_value)(widgets[0],percent,1);
  std::snprintf(caption,sizeof(caption),"%d%%",percent);
  home_status_label(widgets[1],caption);
 }
 *reinterpret_cast<int*>(0x386ce28)=elapsed;
 const auto time_text=stock_function<std::string(*)(int)>(0x616b78);
 home_status_label(widgets[2],time_text(int(elapsed64)).c_str());
 // Time left follows file progress: print_duration includes START_PRINT
 // preparation (homing, heating, mesh), so estimate minus elapsed reaches
 // zero with most of the print still to go. Without file progress, fall back
 // to estimate minus elapsed. The stock caption showed total time instead
 // (cal_total_time: elapsed / progress from a threshold, else the estimate).
 std::string remaining="— left";
 const double estimate_s=double(estimated)/speed;
 if (estimated>0&&std::isfinite(estimate_s)) {
  // Position 0 of a known file is 0 %, not unknown progress.
  const bool file_known=length>0&&position>=0;
  const double done=file_known?std::min(1.0,double(position)/double(length)):0.0;
  const double left=file_known?estimate_s*(1.0-done):estimate_s-double(elapsed64);
  const int seconds=int(std::min(double(std::numeric_limits<int>::max()),std::max(0.0,left)));
  const auto long_text=long_remaining_text(seconds);
  remaining=seconds>0 && seconds<60 ? "<1m left"
   : (long_text.empty() ? time_text(seconds) : long_text)+" left";
 }
 home_status_label(widgets[3],remaining.c_str());
 const auto layer=std::max(0,stock_function<int(*)()>(0x51f088)());
 const auto layers=stock_function<int(*)()>(0x51f004)();
 std::snprintf(caption,sizeof(caption),"%d/%d",layer,layers);
 home_status_label(widgets[4],caption);
}
}}
