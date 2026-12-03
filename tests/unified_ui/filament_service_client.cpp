#include "filament_service_fixture.hpp"
using namespace wmp_ui;
struct StopRacePort:FilamentPort {
 unsigned stop_attempts=0;std::function<void()>during_submit;
 std::string post(const std::string&path,const std::string&body)override{
  if(path.find("/submit")!=std::string::npos&&during_submit)during_submit();
  if(path.find("/cancel")!=std::string::npos&&++stop_attempts==1)return Json{{"error","Request has not arrived yet"}}.dump();
  return FilamentPort::post(path,body);
 }
};
int main(){
 {
  struct Unconfigured:FilamentPort{
   std::string post(const std::string&path,const std::string&body)override{
    auto reply=Json::parse(FilamentPort::post(path,body));
    reply["result"]["plan"]["supported"]=false;
    reply["result"]["plan"]["reason"]="Configure filament in ACE slot 1 before loading.";
    return reply.dump();
   }
  } port;
  FilamentServiceClient client;
  Json data={{"fresh",true},{"filament_service_protocol",1},{"filament_service_session","wm-session"}};
  assert(client.open(data,"h2","load",{{"kind","ace"},{"unit","ace0"},{"slot",0}}));
  client.deliver(port);
  assert(client.state()["phase"]=="refused"&&client.state()["message"]=="Configure filament in ACE slot 1 before loading.");
  assert(!client.start()&&port.executes==0);
 }
 for(const auto*action:{"load","unload"}){
  FilamentPort port;port.choices=Json::array({{{"id","opaque-slot0"},{"head","h2"},{"kind","ace"},{"unit","ace0"},{"slot",0},{"label","ACE slot 1"}},{{"id","opaque-slot2"},{"head","h2"},{"kind","ace"},{"unit","ace0"},{"slot",2},{"label","ACE slot 3"}}});
  Json data={{"fresh",true},{"owner","openace"},{"filament_service_protocol",1},{"filament_service_session","wm-session"}};
  FilamentServiceClient client;
  assert(client.open(data,"h2",action,{{"kind","ace"},{"unit","ace0"},{"slot",2}}));
  client.deliver(port);assert(client.state()["phase"]=="reviewing");
  client.deliver(port);assert(client.state()["phase"]=="ready");
  assert(client.state()["plan"]["selected_source"]=="opaque-slot2");
  assert(port.executes==0&&port.reviews==2);
  assert(client.start()&&!client.start());client.deliver(port);
  assert(port.executes==1&&client.state()["phase"]=="waiting");
  const auto waiting=port.record;
  assert(client.advance()&&!client.advance());client.deliver(port);
  assert(port.continues==1&&client.state()["phase"]=="complete");
  auto delayed=data;delayed["filament_service"]=waiting;
  client.observe(delayed);assert(client.state()["phase"]=="complete"&&!client.advance());
  client.observe(data);client.deliver(port);assert(port.executes==1&&port.continues==1);
 }
 for(bool before_dispatch:{true,false}){
  StopRacePort port;FilamentServiceClient client;
  port.choices=Json::array({{{"id","source"},{"head","h2"},{"kind","ace"},{"unit","ace0"},{"slot",0},{"label","ACE slot 1"}}});
  Json data={{"fresh",true},{"filament_service_protocol",1},{"filament_service_session","wm-session"}};
  assert(client.open(data,"h2","load"));client.deliver(port);assert(client.start());
  if(before_dispatch){
   assert(client.cancel());client.deliver(port);client.deliver(port,true);
   assert(port.executes==0&&port.stop_attempts==0&&client.state()["phase"]=="refused");
  }else{
   port.during_submit=[&]{assert(client.cancel());client.deliver(port,true);};
   client.deliver(port);
   assert(port.executes==1&&port.stop_attempts==1&&client.state()["phase"]=="pending"&&!client.advance());
   client.deliver(port,true);
   assert(port.stop_attempts==2&&port.cancels==1&&client.state()["phase"]=="interrupted");
   client.deliver(port,true);assert(port.stop_attempts==2&&!client.cancel());
  }
 }
 {
  FilamentPort port;FilamentServiceClient client;
  port.choices=Json::array({{{"id","source"},{"head","h2"},{"kind","ace"},{"label","ACE slot 1"}}});
  Json data={{"fresh",true},{"filament_service_protocol",1},{"filament_service_session","wm-session"}};
  assert(client.open(data,"h2","load"));client.deliver(port);assert(client.start());client.deliver(port);
  assert(client.advance()&&client.cancel());client.deliver(port);client.deliver(port,true);
  assert(port.executes==1&&port.continues==0&&port.cancels==1&&client.state()["phase"]=="interrupted");
 }
}
