// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Auto-preload (printer.wm_material.preload, protocol 1), read for the screen.
// Hand-fed filament pushed into a head is gripped there by Klipper; the
// screen offers a page per held head and a Load of all of them. A missing
// key, enabled false or another protocol means the screen does nothing. On
// an openACE printer the heads load through openACE (load_direct), and only
// when openace_ui.features lists "preload" (projected as openace_preload).
#include "../model.hpp"
#include "../head_label.hpp"
#include "filament_progress_view.hpp"
#include "filament_procedure_review.hpp"
#include <algorithm>
#include <map>
#include <string>
#include <vector>
namespace wmp_ui { namespace native {

struct PreloadHead{std::string head,state,error;bool fed;}; // fed: filament reached the nozzle (no Release)
struct PreloadStatus {
 bool on=false;       // the screen acts on this status
 bool openace=false;  // heads load through openACE
 std::vector<PreloadHead> heads; // head-number order
 std::string load_state="idle",current,load_error;
 std::vector<std::string> queue,done;
 std::map<std::string,std::string> skipped; // listed heads no longer held: Klipper's line
 long long revision=-1;
 const PreloadHead*find(const std::string&id)const{
  for(const auto&h:heads)if(h.head==id)return &h;
  return nullptr;
 }
 std::string state(const std::string&id)const{const auto*h=find(id);return h?h->state:std::string();}
 std::string error(const std::string&id)const{const auto*h=find(id);return h?h->error:std::string();}
 // A head with a page: held in the head, or held after a failed load.
 bool held(const std::string&id)const{const auto s=state(id);return s=="gripped"||s=="failed";}
 std::vector<std::string> pages()const{
  std::vector<std::string> out;for(const auto&h:heads)if(held(h.head))out.push_back(h.head);
  return out;
 }
 bool running()const{return on&&load_state=="running";}
 bool ended()const{return on&&(load_state=="complete"||load_state=="failed"||load_state=="stopped");}
};

inline bool preload_head_id(const Json&value){
 if(!value.is_string())return false;
 const auto&id=value.get_ref<const std::string&>();
 return id.size()==2&&id[0]=='h'&&id[1]>='0'&&id[1]<='3';
}

inline PreloadStatus preload_status(const Json&data){
 PreloadStatus s;
 if(!data.is_object())return s;
 const auto found=data.find("preload");
 if(found==data.end()||!found->is_object())return s;
 const auto&p=*found;
 if(p.value("enabled",Json())!=Json(true)||p.value("protocol",Json())!=Json(1))return s;
 s.openace=mode_of(data).openace();
 if(s.openace&&data.value("openace_preload",Json())!=Json(true))return s;
 s.on=true;
 const auto text=[](const Json&row,const char*key){const auto v=row.value(key,Json());return v.is_string()?v.get<std::string>():std::string();};
 for(const auto&row:p.value("heads",Json::array())){
  if(!row.is_object()||!preload_head_id(row.value("head",Json()))||s.find(row.at("head").get<std::string>()))continue;
  s.heads.push_back({row.at("head").get<std::string>(),text(row,"state"),text(row,"error"),row.value("fed",Json())==Json(true)});
 }
 std::sort(s.heads.begin(),s.heads.end(),[](const PreloadHead&a,const PreloadHead&b){return a.head<b.head;});
 const auto load=p.value("load",Json::object());
 if(load.is_object()){
  const auto state=text(load,"state");if(!state.empty())s.load_state=state;
  if(preload_head_id(load.value("current",Json())))s.current=load.at("current").get<std::string>();
  s.load_error=text(load,"error");
  const auto skipped=load.value("skipped",Json::object());
  if(skipped.is_object())for(auto it=skipped.begin();it!=skipped.end();++it)
   if(preload_head_id(Json(it.key()))&&it.value().is_string())s.skipped[it.key()]=it.value().get<std::string>();
  for(const auto*key:{"queue","done"}){
   auto&list=std::string(key)=="queue"?s.queue:s.done;
   for(const auto&id:load.value(key,Json::array()))
    if(preload_head_id(id)&&std::find(list.begin(),list.end(),id.get<std::string>())==list.end())list.push_back(id.get<std::string>());
  }
 }
 const auto revision=p.value("revision",Json());
 if(revision.is_number_integer())s.revision=revision.get<long long>();
 return s;
}

// What the filament editor draws on a preload page: the title, the line
// above its notice and the header actions RELEASE, PREVIOUS and NEXT, or
// LOAD in NEXT's place on the last page and on a failed head's page.
struct PreloadPage {
 bool on=false;
 std::string head,title,notice;
 bool single=false,first=true,last=true,retry=false,releasing=false,fed=false;
 bool operator==(const PreloadPage&o)const{
  return on==o.on&&head==o.head&&title==o.title&&notice==o.notice&&single==o.single&&first==o.first&&
   last==o.last&&retry==o.retry&&releasing==o.releasing&&fed==o.fed;
 }
 bool operator!=(const PreloadPage&o)const{return !(*this==o);}
 bool load()const{return last||retry;}
};

// "Head 1, 2, 4".
inline std::string preload_heads_text(const std::vector<std::string>&heads){
 std::string out;
 for(const auto&id:heads){if(!preload_head_id(Json(id)))continue;out+=out.empty()?head_label(id):", "+std::to_string(id[1]-'0'+1);}
 return out;
}
inline std::string preload_load_title(const std::vector<std::string>&heads){return "Loading "+preload_heads_text(heads);}

// The step of the head loading now, from the progress of its path: the WM+
// filament operation (standalone) or openACE's load_direct (origin preload).
struct PreloadStep {
 std::string word="Loading";   // Heating, Loading or Purging
 std::string heading;          // "Head 2 - Heat nozzle"
 Json heat=Json::object();     // filament_temperature_detail while heating
 std::string operation;        // openACE operation id (its Stop)
 bool held=false;              // openACE holds the stop until a pull-back ends
 std::string step;             // openACE operation step, e.g. "tip_shape"
};
inline Json preload_openace_operation(const Json&data,const std::string&head){
 const auto progress=data.find("openace_progress");
 if(progress==data.end()||!progress->is_object())return Json();
 if(data.contains("session")&&progress->value("session",Json())!=data.at("session"))return Json();
 const auto op=progress->value("operation",Json());
 if(!op.is_object()||op.value("origin",Json())!=Json("preload")||op.value("head",Json())!=Json(head))return Json();
 return op;
}
inline PreloadStep preload_step(const Json&data,const PreloadStatus&s,const std::string&head){
 PreloadStep step;step.heading=head_label(head);
 std::string phase;
 if(s.openace){
  const auto op=preload_openace_operation(data,head);
  if(op.is_object()){
   step.operation=op.value("id","");
   step.held=op.value("result",Json(false)).is_null()&&op.value("stopping",Json())==Json(true);
   if(op.value("step",Json()).is_string())step.step=op.value("step","");
   for(const auto&row:op.value("phases",Json::array()))if(row.value("state","")=="active")phase=row.value("key","");
   static const char*const captions[][3]={{"position","Loading","Prepare head"},{"heat","Heating","Heat nozzle"},
    {"push","Loading","Feed filament"},{"purge","Purging","Purge nozzle"}};
   for(const auto&c:captions)if(phase==c[0]){step.word=c[1];step.heading+=std::string(" - ")+c[2];}
   if(phase=="heat")step.heat=filament_temperature_detail(data,head);
  }
  return step;
 }
 const auto op=data.value("filament_operation",Json::object());
 const auto state=op.is_object()?op.value("state",""):std::string();
 if(!op.is_object()||op.value("head","")!=head||(state!="running"&&state!="pending"))return step;
 phase=op.value("phase","");
 step.word=phase=="heating"?"Heating":phase=="purging"||phase=="wiping"?"Purging":"Loading";
 const auto rows=op.value("steps",Json::array());int active=-1;
 if(rows.is_array())for(unsigned i=0;i<rows.size();++i)if(rows[i].is_object()&&rows[i].value("phase","")==phase)active=int(i);
 if(active>=0){
  const auto label=filament_progress_view(rows,active,false).value("heading","");
  if(!label.empty())step.heading+=" - "+label;
 }
 if(phase=="heating")step.heat=filament_temperature_detail(data,head);
 // openACE may hold the stop of a WM+ load it drives.
 const auto progress=data.value("openace_progress",Json::object());
 const auto ace=progress.is_object()?progress.value("operation",Json()):Json();
 if(ace.is_object()&&ace.value("head","")==head&&ace.value("result",Json(false)).is_null()&&ace.value("stopping",Json())==Json(true)){
  step.held=true;step.operation=ace.value("id","");
 }
 return step;
}

// The progress panel view: one row per head in queue order (Waiting,
// Heating, Loading, Purging, Loaded, or the head's error as written) and the
// current head's step and heat reading as the heading.
inline Json preload_progress_view(const Json&data,const PreloadStatus&s,const std::vector<std::string>&fallback){
 const auto&queue=s.queue.empty()?fallback:s.queue;
 Json view={{"steps",Json::array()}};
 const bool running=s.running();
 for(const auto&id:queue){
  std::string word="Waiting",state="pending";
  const auto head_state=s.state(id);
  if(std::find(s.done.begin(),s.done.end(),id)!=s.done.end()||head_state=="loaded"){word="Loaded";state="complete";}
  else if(head_state=="failed"&&!s.error(id).empty()){word=s.error(id);state="failed";}
  else if(s.skipped.count(id)){word=s.skipped.at(id);state="failed";}
  else if(running&&id==s.current){word=preload_step(data,s,id).word;state="running";}
  view["steps"].push_back({{"label",head_label(id)+" - "+word},{"state",state}});
 }
 if(running&&!s.current.empty()){
  const auto step=preload_step(data,s,s.current);
  view["heading"]=step.heading;
  for(auto it=step.heat.begin();it!=step.heat.end();++it)view[it.key()]=it.value();
 }
 return view;
}

// The result of a load that did not load every head: one line per head from
// its error or its skip line, else the load's error.
inline std::string preload_result_text(const PreloadStatus&s,const std::vector<std::string>&heads){
 std::string out;
 std::vector<std::string> listed=heads;
 for(const auto&row:s.skipped)if(std::find(listed.begin(),listed.end(),row.first)==listed.end())listed.push_back(row.first);
 for(const auto&id:listed){
  auto e=s.error(id);if(e.empty()&&s.skipped.count(id))e=s.skipped.at(id);
  if(!e.empty())out+=(out.empty()?"":"\n")+e;
 }
 if(out.empty())out=s.load_error;
 if(out.empty())out=s.load_state=="stopped"?"Stopped.":"The load did not finish.";
 return out;
}
}}
