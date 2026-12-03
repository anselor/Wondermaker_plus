// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
namespace wmp_ui { namespace native {
// One worker thread with a single-slot mailbox, the observed helper status and
// the published result, all guarded by one mutex. Accessors marked "locked"
// require the caller to hold mutex(). The job callback is entered with the
// lock held and may release it around network calls; it must return with the
// lock held (it is reacquired if the job throws). busy() covers the whole job.
// Declare a HelperWorker after every owner field the job callback uses, so
// the thread starts after and is joined before those fields.
template<class Req,class Res>
class HelperWorker {
public:
 using Clock=std::chrono::steady_clock;
 using Lock=std::unique_lock<std::mutex>;
 using Job=std::function<void(Lock&,Req&)>;
 HelperWorker(const char*context,Job job,Res initial=Res())
  :context_(context),job_(std::move(job)),result_(std::move(initial)),thread_([this]{loop();}){}
 ~HelperWorker(){{std::lock_guard<std::mutex>lock(mutex_);quit_=true;}wake_.notify_all();thread_.join();}
 HelperWorker(const HelperWorker&)=delete;
 HelperWorker&operator=(const HelperWorker&)=delete;
 std::mutex&mutex()const{return mutex_;}
 // Mailbox (locked). post() replaces an unstarted job; callers refuse while active().
 void post(Req request){queued_=std::move(request);pending_=true;wake_.notify_all();}
 void drop(){queued_=Req();pending_=false;}
 const Req&queued()const{return queued_;}
 bool pending()const{return pending_;}
 bool busy()const{return busy_;}
 bool active()const{return busy_||pending_;}
 bool stopping()const{return quit_;}
 // Published result (locked).
 Res&result(){return result_;}
 const Res&result()const{return result_;}
 // Helper status (locked). An unchanged snapshot only refreshes the timestamp.
 void observe(const Json&helper,bool fresh,bool unchanged=false){
  if(!unchanged||helper_.empty())helper_=helper;
  fresh_=fresh;observed_=Clock::now();
 }
 const Json&helper()const{return helper_;}
 bool fresh()const{return fresh_&&Clock::now()-observed_<std::chrono::seconds(2);}
 std::string stale_reason()const{
  if(!fresh_)return "Status is not fresh.";
  const auto age=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-observed_).count();
  if(age>=2000)return "Status expired: age_ms="+std::to_string(age)+", limit_ms=2000.";
  return {};
 }
 bool reject(const std::string&why)const{report_rejection(context_,why);return false;}
private:
 const char*context_;Job job_;
 mutable std::mutex mutex_;std::condition_variable wake_;
 bool quit_=false,pending_=false,busy_=false,fresh_=false;
 Req queued_{};Res result_;Json helper_=Json::object();Clock::time_point observed_{};
 std::thread thread_;
 void loop()noexcept{
  Lock lock(mutex_);
  for(;;){
   wake_.wait(lock,[this]{return quit_||pending_;});if(quit_)return;
   Req request=std::move(queued_);queued_=Req();pending_=false;busy_=true;
   try{job_(lock,request);}catch(...){}
   if(!lock.owns_lock())lock.lock();
   busy_=false;
  }
 }
};
}}
