// SPDX-License-Identifier: GPL-3.0-or-later
#include "native/stock_completed_display.hpp"
#include <cassert>
using wmp_ui::native::StockCompletedDisplay;
int main(){
 using wmp_ui::native::stock_job_busy;
 for(const auto&host:{"ready","shutdown","disconnected"}){
  for(const auto&job:{"standby","printing","paused","complete","error","cancelled"}){
   for(bool busy:{false,true}){
    const bool expected=std::string(host)=="ready"&&std::string(job)=="complete"?false:busy;
    assert(stock_job_busy(busy,host,job)==expected);
   }
  }
 }
 StockCompletedDisplay display;
 assert(display.visible(true,"complete","coupon.gcode"));
 display.dismiss("complete","coupon.gcode");
 for(int i=0;i<10;++i)assert(!display.visible(true,"complete","coupon.gcode"));
 // Neither a stale popup during printing nor a non-completion dismissal hides a job.
 assert(display.visible(true,"printing","coupon.gcode"));
 display.dismiss("printing","coupon.gcode");
 assert(display.visible(true,"printing","coupon.gcode"));
 assert(display.visible(true,"paused","coupon.gcode"));
 assert(display.visible(true,"complete","coupon.gcode"));
 // A different completed file is independently visible.
 display.dismiss("complete","coupon.gcode");
 assert(display.visible(true,"complete","other.gcode"));
 // Standby resets acknowledgement, including repeating the same filename.
 display.dismiss("complete","other.gcode");
 assert(!display.visible(false,"standby",""));
 assert(display.visible(true,"complete","other.gcode"));
 display.dismiss("complete","");
 assert(display.visible(true,"complete","other.gcode"));
 assert(!display.visible(false,"error","other.gcode"));
 // The completion text: file name, print duration and filament used, each
 // only when the summary is for this file and the value is usable.
 {
  using wmp_ui::Json;using wmp_ui::native::completed_print_text;
  const std::string path="folder/part.gcode";
  Json summary={{"filename",path},{"print_duration",3725.6},{"filament_used",1500.}};
  assert(completed_print_text(summary,path)=="part.gcode\nPrint duration: 1h 02m 05s\nFilament used: 1.50 m");
  summary["print_duration"]=125;summary["filament_used"]=12.;
  assert(completed_print_text(summary,path)=="part.gcode\nPrint duration: 2m 05s\nFilament used: 0.01 m");
  summary["print_duration"]=0;summary["filament_used"]=0;
  assert(completed_print_text(summary,path)=="part.gcode\nPrint duration: 0m 00s\nFilament used: 0.00 m");
  // Another file's summary or no summary: the name only.
  assert(completed_print_text(summary,"other.gcode")=="other.gcode");
  assert(completed_print_text(Json(),path)=="part.gcode"&&completed_print_text(Json::object(),path)=="part.gcode");
  assert(completed_print_text(summary,"").empty());
  // Missing, negative or out-of-range values are left out.
  assert(completed_print_text(Json{{"filename",path}},path)=="part.gcode");
  assert(completed_print_text(Json{{"filename",path},{"print_duration",-1},{"filament_used",-1}},path)=="part.gcode");
  assert(completed_print_text(Json{{"filename",path},{"print_duration",31536000},{"filament_used",1.e9}},path)=="part.gcode");
  assert(completed_print_text(Json{{"filename",path},{"print_duration","60"},{"filament_used",1000}},path)=="part.gcode\nFilament used: 1.00 m");
  // A name too long for the stock dialog is dropped; the values remain.
  const std::string long_path="folder/"+std::string(121,'a')+".gcode";
  assert(completed_print_text(Json{{"filename",long_path},{"print_duration",61}},long_path)=="Print duration: 1m 01s");
 }
}
