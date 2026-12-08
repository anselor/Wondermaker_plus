// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"
#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <vector>
namespace wmp_ui { namespace native {
// Operations with a progress view that stay reachable after the person
// leaves that view: one status-bar icon opens the running operation, or a
// short list when several run. Sources report every publication; the
// registry decides what the icon shows.
//
// - running: shown while reported. When a running entry is no longer
//   reported it finished well and clears.
// - failed: kept, with a badge, until its view has been opened. Only an
//   operation seen running in this screen process can fail here, so an old
//   result in status never raises a badge after a screen restart.
// - save: a calibration result waits for Save or Discard; shown while
//   reported.
// - attention: running and waiting on the person (a choice or a step only
//   they can do); shown while reported, otherwise as running.
enum class RunningState{running,failed,save,attention};
struct RunningEntry{std::string key,label,icon;RunningState state;};

class RunningNow {
public:
 // Icon names; the view draws each one. "busy" is the generic icon.
 static constexpr const char*busy="busy";

 // Start a publication pass; every source then reports what it sees.
 void begin(){reported_.clear();}
 void running(const std::string&key,const std::string&label,const std::string&icon=busy){
  report(key,label,icon,RunningState::running);seen_running_.insert(key);viewed_.erase(key);
 }
 // shown: the failure is on screen in its own view right now (viewed).
 void failed(const std::string&key,const std::string&label,const std::string&icon=busy,bool shown=false){
  if(!seen_running_.count(key)&&!find(key))return;
  if(shown){erase(key);viewed_.insert(key);reported_.insert(key);return;}
  if(viewed_.count(key)){reported_.insert(key);return;}
  report(key,label,icon,RunningState::failed);
 }
 void save(const std::string&key,const std::string&label,const std::string&icon=busy){report(key,label,icon,RunningState::save);}
 // Running and waiting on the person.
 void attention(const std::string&key,const std::string&label,const std::string&icon=busy){
  report(key,label,icon,RunningState::attention);seen_running_.insert(key);viewed_.erase(key);
 }
 // A running operation that another entry stands for: no entry of its own
 // (a running one clears; a failure stays until viewed), but it stays known
 // as running and viewed, so a later failure in this process still shows.
 void covered(const std::string&key){
  reported_.insert(key);seen_running_.insert(key);
  const auto it=std::find_if(entries_.begin(),entries_.end(),[&](const RunningEntry&e){return e.key==key&&e.state!=RunningState::failed;});
  if(it!=entries_.end()){entries_.erase(it);++generation_;}
 }
 // End the pass: unreported running and save entries clear; failures stay
 // until viewed. Keys no longer reported forget that they were viewed.
 void end(){
  const auto before=entries_.size();
  entries_.erase(std::remove_if(entries_.begin(),entries_.end(),[this](const RunningEntry&e){
   return !reported_.count(e.key)&&e.state!=RunningState::failed;}),entries_.end());
  if(entries_.size()!=before)++generation_;
  for(auto it=viewed_.begin();it!=viewed_.end();)it=reported_.count(*it)?std::next(it):viewed_.erase(it);
  for(auto it=seen_running_.begin();it!=seen_running_.end();)
   it=reported_.count(*it)||find(*it)?std::next(it):seen_running_.erase(it);
 }
 // The person opened this entry's view: a failure has been seen.
 void viewed(const std::string&key){
  const auto it=std::find_if(entries_.begin(),entries_.end(),[&](const RunningEntry&e){return e.key==key;});
  if(it!=entries_.end()&&it->state==RunningState::failed){entries_.erase(it);++generation_;}
  viewed_.insert(key);
 }
 const std::vector<RunningEntry>&entries()const{return entries_;}
 bool empty()const{return entries_.empty();}
 const RunningEntry*find(const std::string&key)const{
  for(const auto&e:entries_)if(e.key==key)return &e;
  return nullptr;
 }
 // The icon: the one entry's own icon, the generic one for several.
 std::string icon()const{return entries_.size()==1?entries_[0].icon:std::string(busy);}
 // The badge: "failed" before "attention" before "save"; empty for none.
 std::string badge()const{
  bool save=false,attention=false;
  for(const auto&e:entries_){
   if(e.state==RunningState::failed)return "failed";
   if(e.state==RunningState::attention)attention=true;
   if(e.state==RunningState::save)save=true;
  }
  return attention?"attention":save?"save":"";
 }
 // A tap opens the one entry; several open the list (empty key).
 std::string tap()const{return entries_.size()==1?entries_[0].key:std::string();}
 // Changes whenever what the icon or list shows changes.
 std::uint64_t generation()const{return generation_;}

private:
 std::vector<RunningEntry> entries_;
 std::set<std::string> reported_,viewed_,seen_running_;
 std::uint64_t generation_=0;
 void erase(const std::string&key){
  const auto it=std::find_if(entries_.begin(),entries_.end(),[&](const RunningEntry&e){return e.key==key;});
  if(it!=entries_.end()){entries_.erase(it);++generation_;}
 }
 void report(const std::string&key,const std::string&label,const std::string&icon,RunningState state){
  reported_.insert(key);
  for(auto&e:entries_)if(e.key==key){
   if(e.label!=label||e.icon!=icon||e.state!=state){e.label=label;e.icon=icon;e.state=state;++generation_;}
   return;
  }
  entries_.push_back({key,label,icon,state});++generation_;
 }
};

// Calibration results Klipper holds for SAVE_CONFIG (configfile
// save_config_pending_items): bed meshes other than the print mesh, input
// shaper and heater PID sections. Sorted section names.
inline Json calibration_pending_sections(const Json&configfile){
 Json out=Json::array();
 if(!configfile.is_object()||configfile.value("save_config_pending",Json(false))!=true)return out;
 const auto items=configfile.value("save_config_pending_items",Json::object());
 if(!items.is_object())return out;
 for(auto it=items.begin();it!=items.end();++it){
  const auto&name=it.key();
  const bool mesh=name.compare(0,9,"bed_mesh ")==0&&name!="bed_mesh wmp_print";
  const bool heater=name=="extruder"||name=="extruder1"||name=="extruder2"||name=="extruder3"||name=="heater_bed";
  if(mesh||heater||name=="input_shaper")out.push_back(name);
 }
 return out;
}
}}
