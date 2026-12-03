#include "native/calibration_cancel_worker.hpp"
#include <cassert>
#include <chrono>
using namespace wmp_ui;using namespace wmp_ui::native;
struct Http:wmp_openace::HttpPort{
 std::mutex mutex;std::condition_variable wake;bool entered=false,released=false,lost=false,refused=false,echo=false,identification=false;unsigned calls=0;Json payload;
 std::string get(const std::string&)override{assert(false);return {};}
 std::string post(const std::string&path,const std::string&body)override{
  std::unique_lock<std::mutex>lock(mutex);assert(path==(identification?"/printer/wmp/identification/cancel":"/printer/wmp/calibration/cancel"));
  ++calls;payload=Json::parse(body);entered=true;wake.notify_all();wake.wait(lock,[this]{return released;});
  if(lost)throw std::runtime_error("reply lost");
  if(refused)return R"({"error":{"message":"refused"}})";
  // Current Klipper answers with state alone; an older one echoed the body.
  auto result=echo?payload:Json::object();result["state"]="requested";
  return Json{{"result",result}}.dump();
 }
 void wait(){std::unique_lock<std::mutex>lock(mutex);assert(wake.wait_for(lock,std::chrono::seconds(3),[this]{return entered;}));}
 void release(){std::lock_guard<std::mutex>lock(mutex);released=true;wake.notify_all();}
};
int main(){
 const Json binding={{"session",std::string(32,'a')},{"request",std::string(32,'b')}};
 for(unsigned route=0;route<2;++route)for(unsigned mode=0;mode<4;++mode){
  const bool identification=route==1;
  const auto request=binding;
  // Only the calibration request id is sent; identification sends nothing.
  const Json body=identification?Json::object():Json{{"request",binding["request"]}};
  Http http;http.identification=identification;http.lost=mode==1;http.refused=mode==2;http.echo=mode==3;
  CalibrationCancelWorker worker(http);
  assert(!worker.request(Json::object()));
  auto ticketed=request;ticketed["ticket"]="1";assert(!worker.request(ticketed));
  auto send=[&](const Json&r){return identification?worker.request_identification(r):worker.request(r);};
  assert(send(request));http.wait();assert(http.payload==body);
  assert(send(request)&&http.calls==1); // no duplicate POST
  auto other=request;other["request"]=std::string(32,'c');assert(!send(other));
  assert(worker.result()["delivery_pending"]==true);
  http.release();
  const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
  while(worker.result()["delivery_pending"]==true&&std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
  assert(worker.result()["delivery_pending"]==false);
  const bool failed=mode==1||mode==2;
  assert(worker.result()["acknowledged"]==!failed);
  if(mode==1)assert(worker.result()["message"].get<std::string>().find("unconfirmed")!=std::string::npos);
  if(mode==2)assert(worker.result()["message"]=="refused");
  assert(http.calls==1); // A timeout or refusal never triggers an automatic retry.
  if(failed){
   http.lost=http.refused=false;
   assert(send(request));
   const auto again=std::chrono::steady_clock::now()+std::chrono::seconds(3);
   while(worker.result()["delivery_pending"]==true&&std::chrono::steady_clock::now()<again)std::this_thread::yield();
   assert(worker.result()["acknowledged"]==true);
  }
  for(unsigned i=0;i<10;++i)assert(send(request));
  assert(http.calls==(failed?2u:1u));
 }
}
