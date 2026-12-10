// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// WM+ screen notices on the printer: one timestamped line each in
// /home/t13dp/printer_data/logs/wmp-screen.log, moved to wmp-screen.log.1
// once it passes 256 KB (two files at most). The client's stdout and stderr
// go to /dev/null, so this is the evidence a device-only refusal leaves.
// Silently skipped when the file cannot be opened; created on the first
// line, never at startup. WMP_SCREEN_LOG overrides the path; tests set it,
// or leave it unset to log nowhere. C library calls only (getenv, mutex,
// fopen, fprintf), so the reset guard's emulated boundary test can stub them.
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <mutex>
#include <string>
namespace wmp_ui {
constexpr long kScreenLogLimit=256*1024;
__attribute__((visibility("hidden"))) inline const char*screen_log_path(){
 if(const char*path=std::getenv("WMP_SCREEN_LOG"))return path;
#if defined(__aarch64__)&&!defined(WMP_NATIVE_TEST)
 return "/home/t13dp/printer_data/logs/wmp-screen.log";
#else
 return nullptr;
#endif
}
// One line: the parts written one after another.
// Hidden: called directly, never through the PLT (the reset guard's
// emulated boundary test stubs only C library imports).
__attribute__((visibility("hidden"))) inline void screen_log(const char*a,const char*b="",const char*c="",const char*d=""){
 static std::mutex mutex;
 const char*path=screen_log_path();if(!path||!*path)return;
 std::lock_guard<std::mutex>lock(mutex);
 auto*file=std::fopen(path,"a");if(!file)return;
 if(std::fseek(file,0,SEEK_END)==0&&std::ftell(file)>=kScreenLogLimit){
  std::fclose(file);
  char old[512];if(std::snprintf(old,sizeof old,"%s.1",path)<int(sizeof old))std::rename(path,old);
  file=std::fopen(path,"a");if(!file)return;
 }
 char stamp[32]="";const std::time_t now=std::time(nullptr);std::tm local{};
 if(localtime_r(&now,&local))std::strftime(stamp,sizeof stamp,"%Y-%m-%d %H:%M:%S",&local);
 std::fprintf(file,"%s %s%s%s%s\n",stamp,a,b,c,d);std::fclose(file);
}
__attribute__((visibility("hidden"))) inline void screen_log(const std::string&line){screen_log(line.c_str());}
}
