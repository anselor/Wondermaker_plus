// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"
#include <cmath>
#include <cstdio>
#include <string>
namespace wmp_ui { namespace native {
// A completed job is terminal, even while its result card remains visible.
// Preserve stock admission for every other state, including disconnected hosts.
inline bool stock_job_busy(bool stock_busy,const std::string&host,const std::string&job){
 return host=="ready"&&job=="complete"?false:stock_busy;
}
inline std::string completed_print_text(const Json& summary,const std::string& path) {
 if(path.empty())return {};
 auto name=path.substr(path.find_last_of('/')+1);
 if(name.size()>120)name.clear(); // The stock dialog has fixed-height text.
 if(!summary.is_object()||summary.value("filename",Json())!=path)return name;
 std::string text=name;
 const auto duration=summary.value("print_duration",Json());
 const auto filament=summary.value("filament_used",Json());
 char value[64];
 if(duration.is_number()){
  const double seconds=duration.get<double>();
  if(seconds>=0&&seconds<31536000){
   const auto elapsed=static_cast<unsigned>(seconds);
   if(elapsed>=3600)std::snprintf(value,sizeof(value),"%uh %02um %02us",elapsed/3600,elapsed/60%60,elapsed%60);
   else std::snprintf(value,sizeof(value),"%um %02us",elapsed/60,elapsed%60);
   text+=(text.empty()?"":"\n")+std::string("Print duration: ")+value;
  }
 }
 if(filament.is_number()){
  const double mm=filament.get<double>();
  if(std::isfinite(mm)&&mm>=0&&mm<1.e9){
   std::snprintf(value,sizeof(value),"%.2f m",mm/1000.);
   text+=(text.empty()?"":"\n")+std::string("Filament used: ")+value;
  }
 }
 return text;
}
// GUI-only acknowledgement. Never changes printer state or command admission.
class StockCompletedDisplay {
public:
 void dismiss(const std::string&state,const std::string&file){
  if(state=="complete"&&!file.empty()){dismissed_=true;file_=file;}
 }
 bool visible(bool stock_visible,const std::string&state,const std::string&file){
  if(state!="complete"||file!=file_){dismissed_=false;file_.clear();}
  return stock_visible&&!dismissed_;
 }
private:
 bool dismissed_=false;std::string file_;
};
}}
