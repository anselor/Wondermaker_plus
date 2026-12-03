#include "native/print_cancel_worker.hpp"
#include "native/stock_cancel_route.hpp"
#include <cassert>
using namespace wmp_ui;using namespace wmp_ui::native;
struct Http:wmp_openace::HttpPort{
 std::mutex mutex;bool lost=false,defer_abort=false,clear_refused=false;
 unsigned intents=0,clears=0,aborts=0;Json cleared;
 std::string get(const std::string&)override{assert(false);return {};}
 std::string post(const std::string&path,const std::string&body)override{
  std::lock_guard<std::mutex>lock(mutex);auto request=Json::parse(body);
  if(path=="/printer/wmp/print/clear_cancelled"){
   ++clears;cleared=request;
   if(clear_refused)return Json{{"error",{{"message","not cancelled"}}}}.dump();
   return Json{{"result",{{"state","complete"}}}}.dump();
  }
  if(path=="/printer/openace/abort"){
   if(aborts++==0)assert(request.at("id")=="swap_3"&&request.at("intent")=="stop");
   else assert(request.at("id")=="swap_3"&&!request.contains("intent"));
   return Json{{"result",{{"deferred",defer_abort&&aborts==1}}}}.dump();
  }
  assert(path=="/printer/gcode/script"&&request.at("script")=="CANCEL_PRINT");
  ++intents;if(lost)throw std::runtime_error("lost intent response");return "{\"result\":\"ok\"}";
 }
};
void done(PrintCancelWorker&w){auto end=std::chrono::steady_clock::now()+std::chrono::seconds(3);while(w.result().value("delivery_pending",true)&&std::chrono::steady_clock::now()<end)std::this_thread::yield();assert(!w.result().value("delivery_pending",true));}
int main(){
 unsigned routed=0;auto consume=[&]{++routed;return true;};
 for(const auto*command:{" CANCEL_PRINT\n","cancel_print","N123 CANCEL_PRINT","N123cancel_print", "CANCEL_PRINT ; stop",
     "CANCEL_PRINT OTHER=1","M400\nCANCEL_PRINT\nG28", "CANCEL_PRINT\nCANCEL_PRINT","; ignore\ncancel_print\r\n"}){
  auto before=routed;assert(route_stock_cancel(command,consume)&&routed==before+1);
  assert(!route_stock_cancel(command,[]{return false;})); // confirmed other owner retains the whole batch
 }
 const auto before=routed;
 for(const auto*command:{"M25","WMP_RECOVER_FILAMENT","","; CANCEL_PRINT","RESPOND MSG=\"CANCEL_PRINT\"",
     "CANCEL_PRINT1","MY_CANCEL_PRINT","SET_GCODE_VARIABLE MACRO=CANCEL_PRINT VARIABLE=x VALUE=1","G28 ; CANCEL_PRINT"})
  assert(!route_stock_cancel(command,consume));
 assert(routed==before);

 const Json base={{"session_id","session"},{"afc_metadata",{{"owner","standalone"}}}};
 const Json stats={{"filename","folder/part.gcode"},{"state","paused"}};
 // Stop always sends plain CANCEL_PRINT: without status, for any owner,
 // and without any review round trip.
 for(const auto*owner:{"standalone","openace","afc",""}){
  for(bool fresh:{true,false}){
   Http wire;PrintCancelWorker w(wire);auto h=base;h["afc_metadata"]["owner"]=owner;
   w.observe(h,stats,fresh);assert(w.request());done(w);
   assert(wire.intents==1&&w.result().at("state")=="pending");
   // A second press for the same print reopens the pending Stop.
   assert(w.request());done(w);assert(wire.intents==1);
  }
 }
 {Http wire;PrintCancelWorker w(wire);assert(w.request());done(w);assert(wire.intents==1);}
 // A lost reply does not latch: the next press sends CANCEL_PRINT again.
 {
  Http wire;wire.lost=true;PrintCancelWorker w(wire);w.observe(base,stats,true);
  assert(w.request());done(w);assert(w.result().at("state")=="unknown"&&wire.intents==1);
  for(int i=0;i<20;++i){w.observe(base,stats,true);}
  assert(wire.intents==1);
  wire.lost=false;assert(w.request());done(w);assert(wire.intents==2&&w.result().at("state")=="pending");
 }
 // Completion comes from live print_stats.
 {
  Http wire;PrintCancelWorker w(wire);w.observe(base,stats,true);assert(w.request());done(w);
  const auto id=w.result().value("id","");
  auto stopped=stats;stopped["state"]="standby";stopped["filename"]="";
  w.observe_subscribed_print_state(stopped,"other-session");assert(w.result()["state"]=="pending");
  w.observe_subscribed_print_state(stopped,"session");
  assert(w.result()["id"]==id&&w.result()["state"]=="complete"&&w.result()["fresh"]==true);
  // After the print stopped, a new press is a new Stop.
  w.observe(base,stats,true);assert(w.request());done(w);assert(wire.intents==2&&w.result()["id"]!=id);
 }
 // Clearing a cancelled job depends on the live print state only.
 {
  Http wire;PrintCancelWorker w(wire);w.observe(base,stats,true);assert(w.request());done(w);
  auto cancelled=stats;cancelled["state"]="cancelled";
  auto h=base;h["print_cancel"]={{"id","cancel_7"},{"state","complete"}};
  w.observe(h,cancelled,true);assert(w.result().at("state")=="complete"&&w.result().at("clearable")==true);
  w.observe(h,stats,true);assert(!w.request_clear());
  auto changed=h;changed["afc_metadata"]["owner"]="openace";w.observe(changed,cancelled,true);assert(!w.request_clear());
  changed=h;changed["print_submission"]={{"state","pending"}};w.observe(changed,cancelled,true);assert(!w.request_clear());
  w.observe(h,cancelled,false);assert(!w.request_clear());
  wire.clear_refused=true;w.observe(h,cancelled,true);assert(w.request_clear()&&!w.request_clear());done(w);
  assert(w.result().at("clear_complete")==false&&w.result().at("clear_pending")==false);
  wire.clear_refused=false;assert(w.request_clear());done(w);
  assert(w.result().at("clear_complete")==true&&wire.clears==2);
  assert(wire.cleared==Json::object()); // The live print state decides; nothing is named.
  // No saved cancellation id is required.
  Http bare;PrintCancelWorker plain(bare);plain.observe(base,cancelled,true);assert(plain.request_clear());done(plain);
  assert(plain.result().at("clear_complete")==true&&bare.cleared==Json::object());
 }
 // A deferred Stop lets the pullback finish, or can stop the same operation immediately.
 for(bool force:{false,true}){
  Http wire;wire.defer_abort=true;
  PrintCancelWorker worker(wire);
  auto helper=base;
  helper["afc_metadata"]["owner"]="openace";
  Json progress={{"operation",{{"id","swap_3"},{"kind","select"},{"result",nullptr}}}};
  worker.observe(helper,stats,true,false,progress);
  assert(worker.request());done(worker);
  assert(wire.aborts==1&&wire.intents==0&&!worker.stop_pullback_now());
  progress["operation"]["stopping"]=true;
  worker.observe(helper,stats,true,false,progress);
  assert(worker.result().at("stop_pullback_now")==true);
  if(force)assert(worker.stop_pullback_now());
  else{
   progress["operation"]["result"]="stopped";
   worker.observe(helper,stats,true,false,progress);
  }
  done(worker);
  assert(wire.aborts==(force?2u:1u)&&wire.intents==1);
 }
 // A reconnect or replacement print cannot inherit the pending cancellation.
 for(bool changed_session:{false,true}){
  Http wire;wire.defer_abort=true;
  PrintCancelWorker worker(wire);
  auto helper=base, current=stats;
  helper["afc_metadata"]["owner"]="openace";
  Json progress={{"operation",{{"id","swap_3"},{"kind","select"},{"result",nullptr}}}};
  worker.observe(helper,current,true,false,progress);
  assert(worker.request());done(worker);
  assert(wire.aborts==1&&wire.intents==0);
  if(changed_session)helper["session_id"]="new-session";
  else current["filename"]="replacement.gcode";
  progress["operation"]["stopping"]=true;
  worker.observe(helper,current,true,false,progress);
  done(worker);
  assert(worker.result().at("state")=="superseded");
  assert(!worker.stop_pullback_now()&&wire.intents==0);
 }
}
