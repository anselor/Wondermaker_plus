// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Screen side of attention alerts: any touch while an alert is active posts
// one wmp/attention/ack per episode (AttentionAck).
//
// Touch: LVGL resets the display's inactive time on every press of the
// pointer device, on any page, layer or popup, before the press reaches a
// widget. A decrease of lv_disp_get_inactive_time between two GUI ticks is a
// touch. Reading it takes no event from any widget. The ack goes on its own
// connection and worker thread: a G-code script that waits on the G-code
// mutex (a Load waiting for filament) never delays it.
#include "attention_status.hpp"
#include "bounded_worker.hpp"
#include "stock_api.hpp"
#include "../../openace-compat/screen1113/source/client/worker_bridge.hpp"
#include <atomic>
#include <cstdint>
#include <memory>
namespace wmp_ui { namespace native {

class TouchWatch {
 std::uint32_t inactive_=0;bool primed_=false;
public:
 // True when the screen was touched since the previous call.
 bool tick(){
  const auto inactive=stock_function<std::uint32_t(*)(void*)>(lv_disp_get_inactive_time)(nullptr);
  const bool touched=primed_&&inactive<inactive_;
  inactive_=inactive;primed_=true;return touched;
 }
};

class AttentionSignal {
 AttentionAck ack_;TouchWatch touch_;
 wmp_openace::HttpPort*http_=nullptr;std::unique_ptr<BoundedWorker>worker_;
 std::atomic<bool>failed_{false};std::atomic<unsigned>sent_{0};
public:
 static constexpr const char*ack_path="/printer/wmp/attention/ack";
 void enable(wmp_openace::HttpPort&http){if(worker_)return;http_=&http;worker_.reset(new BoundedWorker);}
 void stop(){if(worker_)worker_->request_stop();worker_.reset();}
 ~AttentionSignal(){stop();}
 // GUI tick with the projected screen data (attention_status in "attention").
 void tick(const Json&data){
  const bool touched=touch_.tick();
  if(failed_.exchange(false))ack_.failed();
  if(!ack_.step(data.value("attention",Json::object()),touched)||!worker_)return;
  worker_->submit(0,[this]{
   bool ok=false;
   try{ok=Json::parse(http_->post(ack_path,"{}")).value("result",Json::object()).value("state","")=="ok";}catch(...){}
   if(ok)sent_.fetch_add(1);else failed_.store(true);
  });
 }
 unsigned acknowledged()const{return sent_.load();}
};
}}
