#include "native/manual_command_worker.hpp"
#include <cassert>
#include <future>
using namespace wmp_ui;
struct BlockingCommand: wmp_openace::HttpPort {
 std::mutex mutex;std::condition_variable wake;bool entered=false,released=false,done=false;unsigned calls=0;
 std::string get(const std::string&)override{assert(false);return "";}
 std::string post(const std::string&path,const std::string&)override{
  assert(path=="/printer/gcode/script");std::unique_lock<std::mutex>lock(mutex);
  ++calls;entered=true;wake.notify_all();wake.wait(lock,[this]{return released;});done=true;wake.notify_all();
  throw std::runtime_error("lost response after terminal readback");
 }
 void wait(){std::unique_lock<std::mutex>lock(mutex);assert(wake.wait_for(lock,std::chrono::seconds(3),[this]{return entered;}));}
 void release(){std::lock_guard<std::mutex>lock(mutex);released=true;wake.notify_all();}
};
struct Stop: wmp_openace::HttpPort {
 std::mutex mutex;std::condition_variable wake;unsigned calls=0;
 std::string get(const std::string&)override{assert(false);return "";}
 std::string post(const std::string&path,const std::string&body)override{
  // Klipper stops the extrusion running now and answers with state alone.
  assert(path=="/printer/wmp/extruder/cancel");assert(Json::parse(body)==Json::object());
  {std::lock_guard<std::mutex>lock(mutex);++calls;wake.notify_all();}
  return R"({"result":{"state":"accepted"}})";
 }
 void wait(){std::unique_lock<std::mutex>lock(mutex);assert(wake.wait_for(lock,std::chrono::seconds(3),[this]{return calls==1;}));}
};
int main(){
 StandaloneBackend backend;BlockingCommand command;Stop stop;
 Json data={{"owner","openace"},{"session","ace"},{"revision","r"},{"fresh",true},
  {"capabilities",{{"step",true}}},{"extruder_service_session","helper"},{"job",{{"state","idle"}}},
  {"attachment",{{"state","attached"},{"head","h2"}}},{"heads",Json::array({{{"id","h2"},{"active",true},{"can_extrude",true}}})}};
 backend.observe(data);Request request={"step","r","openace",{{"head","h2"},{"mm",10}}};
 auto ticket=backend.submit(request);assert(ticket.state=="pending");
 {
  native::ManualCommandWorker worker(backend,command,stop);worker.notify();command.wait();
  data["extruder_service"]={{"session","helper"},{"id",ticket.id},{"head","h2"},{"requested_mm",10},{"state","running"}};
  // Status readback and Stop both finish while command HTTP is still blocked.
  auto poll=std::async(std::launch::async,[&]{backend.observe(data);return backend.can_stop_step(ticket.id);});
  assert(poll.wait_for(std::chrono::seconds(1))==std::future_status::ready&&poll.get());
  backend.observe(data,std::chrono::steady_clock::now()-std::chrono::seconds(3));
  assert(!backend.can_stop_step(ticket.id));assert(!backend.cancel_filament(ticket.id));
  backend.observe(data);
  assert(!backend.cancel_filament("wrong"));
  assert(backend.cancel_filament(ticket.id));assert(!backend.cancel_filament(ticket.id));
  worker.notify();stop.wait();
  data["extruder_service"].update({{"state","interrupted"},{"settled_mm",10},{"motion_settled",true},{"assist_cleanup","confirmed"}});
  backend.observe(data);assert(data["receipts"][ticket.id]["state"]=="failed");
  assert(backend.submit(request).state=="refused"); // Old HTTP still owns delivery.
  command.release();
 } // Join both workers before checking the late transport exception.
 backend.observe(data);assert(data["receipts"][ticket.id]["state"]=="failed");
 assert(command.calls==1&&stop.calls==1);
 assert(!backend.can_stop_step(ticket.id));
 assert(backend.submit(request).state=="pending"); // A new deliberate request.
}
