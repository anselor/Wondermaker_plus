// SPDX-License-Identifier: GPL-3.0-or-later
#include "native/dryer_worker.hpp"
#include <cassert>
#include <vector>
using namespace wmp_ui;
struct Http:wmp_openace::HttpPort{
 std::mutex mutex;std::condition_variable wake;std::vector<std::string>paths;Json first;
 bool entered=false,release=false,lost=false;
 std::string get(const std::string&)override{assert(false);return {};}
 std::string post(const std::string&path,const std::string&body)override{
  auto request=Json::parse(body);request["action"]=path.substr(path.rfind('/')+1);
  {std::unique_lock<std::mutex>lock(mutex);paths.push_back(path);
   if(paths.size()==1){first=request;entered=true;wake.notify_all();wake.wait(lock,[this]{return release;});}}
  if(lost)throw std::runtime_error("Lost HTTP reply");
  if(path=="/printer/gcode/script")return R"({"result":"ok"})";
  request["result"]={{"state",request["action"]=="start"?"pending":"acknowledged"},{"reason",""}};
  return Json{{"result",request}}.dump();
 }
 void unblock(){{std::lock_guard<std::mutex>lock(mutex);release=true;}wake.notify_all();}
};
Json snapshot(){return {{"owner","openace"},{"fresh",true},{"dryer_protocol",1},{"dryer_session","wm"},
 {"dryers",{{"ace0",{{"unit","ace0"},{"session",1},{"supported",true},{"connected",true},{"state","stop"},
  {"limits",{{"minimum_c",15},{"maximum_c",65},{"maximum_minutes",1440}}}}}}}};}
template<class F>void until(F predicate){for(unsigned n=0;n<2000;++n){if(predicate())return;std::this_thread::sleep_for(std::chrono::milliseconds(1));}assert(false);}
int main(){
 {
  Http http;native::DryerWorker worker(http);auto data=snapshot();worker.observe(data);
  assert(!worker.submit("ace0",true,66,60));assert(!worker.submit("ace0",true,45,1441));
  assert(worker.submit("ace0",true,45,1440));
  {std::unique_lock<std::mutex>lock(http.mutex);http.wake.wait(lock,[&]{return http.entered;});}
  assert(!worker.submit("ace0",true,45,1440));
  assert(worker.submit("ace0",false,0,0));assert(worker.submit("ace0",false,0,0));
  http.unblock();until([&]{return worker.result("ace0").value("result",Json::object()).value("state","")=="acknowledged";});
  {std::lock_guard<std::mutex>lock(http.mutex);assert(http.paths==std::vector<std::string>({"/printer/wmp/dryer/start","/printer/wmp/dryer/stop"}));}
  data["dryers"]["ace0"]["connected"]=false;worker.observe(data);assert(!worker.submit("ace0",true,45,60));
 }
 {
  Http http;http.lost=true;native::DryerWorker worker(http);auto data=snapshot();worker.observe(data);assert(worker.submit("ace0",true,45,60));
  {std::unique_lock<std::mutex>lock(http.mutex);http.wake.wait(lock,[&]{return http.entered;});}
  auto receipt=http.first;receipt["result"]={{"state","acknowledged"},{"reason",""}};
  data["dryer_operations"]={{"ace0",receipt}};worker.observe(data);http.unblock();
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
  assert(worker.result("ace0")["result"]["state"]=="acknowledged");
  data["dryer_session"]="new";data["dryer_operations"]=Json::object();worker.observe(data);assert(worker.result("ace0").empty());
 }
 {
  Http http;http.release=true;native::DryerWorker worker(http);auto data=snapshot();
  data["dryer_operations"]={{"ace0",{{"id","old"},{"session","wm"},{"unit","ace0"},{"unit_session",1},{"action","start"},{"result",{{"state","pending"},{"reason",""}}}}}};
  worker.observe(data);assert(!worker.submit("ace0",true,45,60));assert(worker.submit("ace0",false,0,0));
  until([&]{return worker.result("ace0")["result"]["state"]=="acknowledged";});
  data["dryers"]["ace0"]["session"]=2;worker.observe(data);assert(worker.result("ace0").empty());
  assert(worker.submit("ace0",false,0,0));
  until([&]{return worker.result("ace0")["result"]["state"]=="acknowledged";});
  assert(worker.result("ace0")["unit_session"]==2);
 }
 {
  Http http;http.release=true;native::DryerWorker worker(http);auto data=snapshot();
  auto&dryer=data["dryers"]["ace0"];
  dryer["native_openace"]=true;
  dryer["policy"]={{"choices",Json::array({{{"material","PLA"},{"effective",40},{"minutes",480}}})}};
  worker.observe(data);
  assert(!worker.submit("ace0",true,40,480));
  assert(!worker.submit("ace0",true,0,480,"ABS"));
  assert(worker.submit("ace0",true,0,480,"PLA"));
  until([&]{return worker.result("ace0")["result"]["state"]=="acknowledged";});
  std::lock_guard<std::mutex>lock(http.mutex);
  const auto script=http.first["script"].get<std::string>();
  assert(http.paths==std::vector<std::string>({"/printer/gcode/script"}));
  assert(script.find("OPENACE_DRY UNIT=ace0 MATERIAL=PLA MINUTES=480 ID=")==0);
  assert(script.find(" TEMP=")==std::string::npos);
 }

}
