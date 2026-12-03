// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"
#include <cstdint>
#include <memory>
namespace wmp_ui { namespace native {
// The one freshness rule for published printer status: status is fresh while
// its publication says so and it is at most 2 s old; it may still be shown
// (display_fresh) for 4 s while Klipper reports ready.
struct StatusFreshness {
 static constexpr std::int64_t fresh_ms=2000,display_ms=4000;
 static std::int64_t age(std::int64_t received,std::int64_t now){return received>=0&&now>=received?now-received:-1;}
 static bool current(std::int64_t age_ms){return age_ms>=0&&age_ms<=fresh_ms;}
 static bool fresh(bool published_fresh,std::int64_t age_ms){return published_fresh&&current(age_ms);}
 static bool display(const Json&data,std::int64_t age_ms){
  return age_ms>=0&&age_ms<=display_ms&&data.is_object()&&data.value("printer_state","")=="ready";
 }
 // Write status_age_ms, fresh and display_fresh into a view of `data`.
 static void apply(Json&view,bool published_fresh,std::int64_t age_ms){
  view["status_age_ms"]=age_ms;view["fresh"]=fresh(published_fresh,age_ms);view["display_fresh"]=display(view,age_ms);
 }
};

// An immutable status view shared by every reader of one publication.
using StatusSnapshot=std::shared_ptr<const Json>;

// Single owner of the published status snapshot. The publisher replaces the
// data and advances the publication; readers take a view with freshness
// applied once. The GUI view is cached per publication and its generation
// advances whenever the payload or a freshness boundary changes.
// Callers serialise access (Runtime holds its mutex around every call).
class StatusStore {
 Json data_=Json(),raw_=Json();std::int64_t received_=-1;
 std::uint64_t publication_=0,heater_base_=0,revision_=0;
 StatusSnapshot snapshot_;std::uint64_t snapshot_revision_=0;std::int64_t snapshot_now_=0;Json snapshot_extra_;
 Json gui_=Json::object();bool gui_initialized_=false,gui_published_fresh_=false;
 std::uint64_t gui_publication_=0,gui_generation_=0;
public:
 // Publisher side.
 const Json&data()const{return data_;}
 // Mutable access for the publisher; invalidates cached snapshots.
 Json&edit(){++revision_;return data_;}
 const Json&raw()const{return raw_;}
 Json&raw(){return raw_;}
 std::int64_t received()const{return received_;}
 void received(std::int64_t at){received_=at;++revision_;}
 std::uint64_t publication()const{return publication_;}
 void advance(){++publication_;++revision_;}
 std::uint64_t heater_base()const{return heater_base_;}
 void heater_base(std::uint64_t base){heater_base_=base;}
 // Publish a new payload and advance the publication.
 void publish(Json data,std::int64_t received){data_=std::move(data);received_=received;++publication_;++revision_;}

 // Reader side.
 std::int64_t age(std::int64_t now)const{return StatusFreshness::age(received_,now);}
 // The publication is at most 2 s old (whatever its own fresh flag says).
 bool current(std::int64_t now)const{return StatusFreshness::current(age(now));}
 // Published fresh and at most 2 s old.
 bool fresh(std::int64_t now)const{return data_.is_object()&&StatusFreshness::fresh(data_.value("fresh",false),age(now));}
 bool display_fresh(std::int64_t now)const{return StatusFreshness::display(data_,age(now));}
 // A copy of the published data with freshness applied.
 Json view(std::int64_t now)const{
  if(!data_.is_object())return Json::object();
  auto view=data_;StatusFreshness::apply(view,data_.value("fresh",false),age(now));
  return view;
 }
 // A shared view with freshness applied and `extra` fields merged in. The
 // copy is made once per revision, time and extra; repeated readers in the
 // same tick share it.
 StatusSnapshot snapshot(std::int64_t now,const Json&extra){
  if(!snapshot_||snapshot_revision_!=revision_||snapshot_now_!=now||snapshot_extra_!=extra){
   auto copy=view(now);
   if(data_.is_object())for(auto it=extra.begin();it!=extra.end();++it)copy[it.key()]=it.value();
   snapshot_=std::make_shared<const Json>(std::move(copy));
   snapshot_revision_=revision_;snapshot_now_=now;snapshot_extra_=extra;
  }
  return snapshot_;
 }
 // GUI-thread view: recopied only when the publication changes. A
 // heater-only publication (from heater_base) copies just the heads and
 // receipts. The generation advances when anything shown may change.
 const Json&gui(std::int64_t now){
  bool changed=!gui_initialized_||publication_!=gui_publication_;
  if(changed){
   if(gui_initialized_&&heater_base_&&gui_publication_>=heater_base_&&gui_publication_<publication_){
    gui_["heads"]=data_.at("heads");
    if(data_.contains("receipts"))gui_["receipts"]=data_.at("receipts");
    else gui_.erase("receipts");
   }else gui_=data_.is_object()?data_:Json::object();
   gui_published_fresh_=data_.is_object()&&data_.value("fresh",false);
   gui_publication_=publication_;gui_initialized_=true;
  }
  const auto age_ms=age(now);
  const bool fresh=StatusFreshness::fresh(gui_published_fresh_,age_ms);
  const bool display=age_ms>=0&&age_ms<=StatusFreshness::display_ms&&gui_.value("printer_state","")=="ready";
  changed=changed||fresh!=gui_.value("fresh",false)||display!=gui_.value("display_fresh",false);
  gui_["status_age_ms"]=age_ms;gui_["fresh"]=fresh;gui_["display_fresh"]=display;
  if(changed)++gui_generation_;
  return gui_;
 }
 std::uint64_t gui_generation()const{return gui_generation_;}
};
// A GUI consumer's view of the store: remembers which generation it last saw.
class StatusViewer {
 std::uint64_t seen_=0;bool changed_=false,initialized_=false;
public:
 const Json&observe(StatusStore&store,std::int64_t now){
  const auto&view=store.gui(now);
  changed_=!initialized_||store.gui_generation()!=seen_;
  seen_=store.gui_generation();initialized_=true;
  return view;
 }
 bool changed()const{return changed_;}
};
}}
