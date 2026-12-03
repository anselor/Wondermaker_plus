// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"
#include "status_store.hpp"
#include <set>
#include <cmath>
#include <stdexcept>
namespace wmp_ui { namespace native {
// Retains full initial state and applies Moonraker top-level field replacement.
// Connection and producer lifetimes fence every derived display/metadata read.
class StatusSubscription {
 Json state_=Json::object();std::set<std::string> dirty_;std::uint64_t epoch_=0;
 std::int64_t received_=-1;double eventtime_=-1.;bool bound_=false,ace_=false;
 static void require(bool ok){if(!ok)throw std::runtime_error("Invalid status subscription");}
 static bool natural(const Json&j){return j.is_number_integer()&&j.get<std::int64_t>()>=0;}
 static bool session(const Json&j){return j.is_string()&&!j.get<std::string>().empty()&&j.get<std::string>().size()<=128;}
 static void valid(const Json&status,bool ace){
  require(status.is_object()&&status.contains("wmp_screen")&&status.at("wmp_screen").is_object());
  const auto&wm=status.at("wmp_screen");
  require(wm.value("protocol",Json())==Json(1)&&session(wm.value("session_id",Json()))
   &&natural(wm.value("state_revision",Json()))&&wm.value("observed_ms",Json()).is_number_integer()
   &&wm.value("healthy",Json()).is_boolean()&&wm.value("metadata_revisions",Json()).is_object()
   &&wm.value("owner",Json()).is_string());
  for(const auto&revision:wm.at("metadata_revisions"))require(natural(revision));
  if(status.contains("openace")){
   const auto&legacy=status.at("openace");
   require(legacy.is_object()&&legacy.value("session_id",Json()).is_number_integer());
  }
  if(status.contains("openace_ui")){
   const auto&ui=status.at("openace_ui");
   require(ui.is_object()&&ui.value("schema",Json())==Json(1)&&session(ui.value("session",Json()))
    &&natural(ui.value("revision",Json()))&&natural(ui.value("config_revision",Json()))
    &&(!ui.contains("editor_revision")||natural(ui.at("editor_revision"))));
  }
  if(status.contains("openace_progress")){
   const auto&progress=status.at("openace_progress");
   require(status.contains("openace_ui")&&progress.is_object()&&progress.value("schema",Json())==Json(1)
    &&progress.value("session",Json())==status.at("openace_ui").at("session")
    &&progress.contains("operation")&&(progress.at("operation").is_null()||progress.at("operation").is_object())
    &&(!progress.contains("revision")||natural(progress.at("revision"))));
  }
  if(status.contains("openace_dryer")){
   const auto&dryer=status.at("openace_dryer");
   require(status.contains("openace_ui")&&dryer.is_object()&&dryer.value("schema",Json())==Json(1)
    &&dryer.value("session",Json())==status.at("openace_ui").at("session")
    &&natural(dryer.value("revision",Json()))&&dryer.value("units",Json()).is_object());
  }
  if(ace){
   require(status.contains("openace_live")&&status.at("openace_live").is_object()
    &&status.contains("openace_material_state")&&status.at("openace_material_state").is_object());
   const auto&live=status.at("openace_live");const auto&material=status.at("openace_material_state");
   require(session(live.value("session_id",Json()))&&material.value("session_id",Json())==live.at("session_id")
    &&material.value("legacy_session_id",Json()).is_number_integer()
    &&natural(live.value("config_revision",Json()))&&natural(live.value("fault_sequence",Json()))
    &&(!live.contains("tag_revision")||natural(live.at("tag_revision")))
    &&(!live.contains("management_revision")||natural(live.at("management_revision"))));
  }
 }
 static bool visual(const std::string&object,const std::string&field){return object!="wmp_screen"||(field!="observed_ms"&&field!="state_revision");}
 void mark(const std::string&object,const std::string&field){if(visual(object,field))dirty_.insert(object+"."+field);}
public:
 void connect(std::uint64_t epoch,bool ace){require(epoch>epoch_);epoch_=epoch;ace_=ace;disconnected();}
 void disconnected(){bound_=false;state_=Json::object();dirty_.clear();received_=-1;eventtime_=-1.;}
 std::uint64_t epoch()const{return epoch_;}
 std::int64_t received_at()const{return received_;}
 bool bound()const{return bound_;}
 bool full(std::uint64_t epoch,const Json&status,double eventtime,std::int64_t received){
  if(epoch!=epoch_)return false;
  try{
   require(std::isfinite(eventtime)&&eventtime>=0&&received>=0);valid(status,ace_);
   for(auto obj=status.begin();obj!=status.end();++obj){require(obj.value().is_object());for(auto field=obj.value().begin();field!=obj.value().end();++field)mark(obj.key(),field.key());}
   state_=status;bound_=true;eventtime_=eventtime;received_=received;return true;
  }catch(...){disconnected();return false;}
 }
 bool delta(std::uint64_t epoch,const Json&patch,double eventtime,std::int64_t received){
  if(epoch!=epoch_)return false;
  try{
   require(bound_&&patch.is_object()&&std::isfinite(eventtime)&&eventtime>=eventtime_&&received>=received_);
   // Read only changed fields and small context tokens. A temperature delta
   // must not copy or compare the retained WM operation/metadata trees.
   if(patch.contains("wmp_screen")){
    const auto&change=patch.at("wmp_screen");const auto&old=state_.at("wmp_screen");require(change.is_object());
    const auto value=[&](const char*key)->const Json&{return change.contains(key)?change.at(key):old.at(key);};
    require(value("session_id")==old.at("session_id")&&value("protocol")==old.at("protocol")
     &&natural(value("state_revision"))&&value("state_revision")>=old.at("state_revision")
     &&value("observed_ms").is_number_integer()&&value("observed_ms")>=old.at("observed_ms")
     &&value("healthy").is_boolean());
    if(change.contains("metadata_revisions")){
     const auto&revisions=change.at("metadata_revisions");require(revisions.is_object()&&revisions.size()==old.at("metadata_revisions").size());
     for(auto revision=revisions.begin();revision!=revisions.end();++revision)require(natural(revision.value())
      &&old.at("metadata_revisions").contains(revision.key())&&revision.value()>=old.at("metadata_revisions").at(revision.key()));
    }
   }
   for(const auto*object:{"openace_live","openace_material_state"})if(ace_&&patch.contains(object)){
    require(patch.at(object).is_object());const auto&change=patch.at(object);
    if(change.contains("session_id"))require(change.at("session_id")==state_.at(object).at("session_id"));
    for(const auto*revision:{"config_revision","fault_sequence","tag_revision","management_revision"})if(change.contains(revision)){
     require(natural(change.at(revision))&&state_.at(object).contains(revision)&&change.at(revision)>=state_.at(object).at(revision));
    }
   }
   for(auto object=patch.begin();object!=patch.end();++object){
    require(state_.contains(object.key())&&object.value().is_object());
    for(auto field=object.value().begin();field!=object.value().end();++field){
     require(state_.at(object.key()).contains(field.key()));
     const auto&previous=state_.at(object.key()).at(field.key());
     // Legacy ACE fields belong to one producer lifetime too. A partial
     // update from a restarted producer cannot renew the prior inventory.
     if(object.key()=="openace"&&field.key()=="session_id")require(previous==field.value());
     if(object.key()=="openace_ui"||object.key()=="openace_progress"||object.key()=="openace_dryer"){
      if(field.key()=="session"||field.key()=="schema")require(previous==field.value());
      if(field.key()=="revision"||field.key()=="config_revision"||field.key()=="editor_revision")
       require(natural(field.value())&&field.value()>=previous);
     }
     if(previous!=field.value()){
      state_[object.key()][field.key()]=field.value();mark(object.key(),field.key());
     }
    }
   }
   valid(state_,ace_);eventtime_=eventtime;received_=received;return true;
  }catch(...){disconnected();return false;}
 }
 bool fresh(std::int64_t now)const{
  if(!bound_||!StatusFreshness::current(StatusFreshness::age(received_,now)))return false;
  const auto&wm=state_.at("wmp_screen");const auto observed=wm.at("observed_ms").get<std::int64_t>();
  // Klipper eventtime and its heartbeat share the reactor clock. The local
  // receipt and now share the UI clock. Their absolute epochs may differ.
  const double producer_age=eventtime_*1000.0-observed;
  return wm.at("healthy")==Json(true)&&observed>=0&&producer_age>=0
   &&producer_age+(now-received_)<=double(StatusFreshness::fresh_ms);
 }
 bool take_dirty(){const bool changed=!dirty_.empty();dirty_.clear();return changed;}
 const std::set<std::string>&dirty()const{return dirty_;}
 const Json&status()const{return state_;}
};
}}
