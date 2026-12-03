// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../standalone_backend.hpp"
#include "../filament_service_client.hpp"
#include <condition_variable>
#include <thread>
namespace wmp_ui { namespace native {
// Polling and LVGL remain on their existing threads. Commands and cancellation
// use independent connections so a yielding Klipper operation cannot block Stop.
class ManualCommandWorker {
 StandaloneBackend&backend_;wmp_openace::HttpPort&command_,&stop_;
 FilamentServiceClient*filament_;
 std::mutex mutex_;std::condition_variable wake_;bool quit_=false,command_ready_=false,stop_ready_=false;
 std::thread command_thread_,stop_thread_;
 void loop(bool control)noexcept{
  for(;;){
   {std::unique_lock<std::mutex>lock(mutex_);
    wake_.wait(lock,[this,control]{return quit_||(control?stop_ready_:command_ready_);});
    if(quit_)return;
    (control?stop_ready_:command_ready_)=false;
   }
   // Movement delivery consumes each queue entry once, including on transport
   // failure. The separate control client may retain an unacknowledged Stop
   // intent for the same request until a later status wake confirms it.
   try{if(filament_)filament_->deliver(control?stop_:command_,control);if(control)backend_.deliver_stop(stop_);else backend_.deliver(command_,false);}
   catch(...){backend_.invalidate();}
  }
 }
public:
 ManualCommandWorker(StandaloneBackend&backend,wmp_openace::HttpPort&command,wmp_openace::HttpPort&stop,FilamentServiceClient*filament=nullptr)
  :backend_(backend),command_(command),stop_(stop),filament_(filament){
  command_thread_=std::thread([this]{loop(false);});
  try{stop_thread_=std::thread([this]{loop(true);});}
  catch(...){{std::lock_guard<std::mutex>lock(mutex_);quit_=true;}wake_.notify_all();command_thread_.join();throw;}
 }
 ~ManualCommandWorker(){
  {std::lock_guard<std::mutex>lock(mutex_);quit_=true;}wake_.notify_all();
  command_thread_.join();stop_thread_.join();
 }
 ManualCommandWorker(const ManualCommandWorker&)=delete;
 ManualCommandWorker&operator=(const ManualCommandWorker&)=delete;
 void notify(){
  {std::lock_guard<std::mutex>lock(mutex_);command_ready_=stop_ready_=true;}
  wake_.notify_all();
 }
};
}}
