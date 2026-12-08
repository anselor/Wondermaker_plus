// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Attention alerts (klipper_extras/wmp_attention.py), read for the screen.
// Klipper publishes wmp_screen.attention (also printer.wmp_attention):
// {active, owners, waits, shake}. owners are the waits alerting now
// (filament:hN, pause, openace, calibration, clearance, scrub); waits are all
// waits on the person. shake is the saved "shake the head" setting.
// "known" is false when Klipper publishes no attention record (a backend
// without wmp_attention); the screen then neither acks nor offers the setting.
#include "../model.hpp"
#include <string>
namespace wmp_ui { namespace native {

inline Json attention_names(const Json&value){
 Json out=Json::array();
 if(!value.is_array())return out;
 for(const auto&name:value)if(name.is_string()&&!name.get<std::string>().empty()&&name.get<std::string>().size()<=64)out.push_back(name);
 return out;
}

inline Json attention_status(const Json&raw){
 Json out={{"known",false},{"active",false},{"owners",Json::array()},{"waits",Json::array()},{"shake",false}};
 if(!raw.is_object()||!raw.contains("active")||!raw.at("active").is_boolean())return out;
 out["known"]=true;
 out["owners"]=attention_names(raw.value("owners",Json()));
 out["waits"]=attention_names(raw.value("waits",Json()));
 out["active"]=raw.at("active").get<bool>()&&!out["owners"].empty();
 const auto shake=raw.value("shake",Json());
 out["shake"]=shake.is_boolean()&&shake.get<bool>();
 return out;
}

// One ack per alert episode. An episode is the alert while active with one
// set of owners and waits; it ends when active goes false or the owners or
// waits change. step() is called once per GUI tick with the status of that
// tick and whether the screen was touched since the previous tick. A touch
// acks the episode that was alerting at the previous tick, so a touch made
// before an alert reached the screen never acks it.
class AttentionAck {
 std::string episode_;bool sent_=false;
public:
 bool step(const Json&attention,bool touched){
  const bool ack=touched&&!episode_.empty()&&!sent_;
  if(ack)sent_=true;
  if(!attention.is_object()||!attention.value("active",false)){episode_.clear();sent_=false;return ack;}
  const auto key=Json::array({attention.value("owners",Json::array()),attention.value("waits",Json::array())}).dump();
  if(key!=episode_){episode_=key;sent_=false;}
  return ack;
 }
 // The ack did not reach Klipper: the next touch in the same episode tries again.
 void failed(){if(!episode_.empty())sent_=false;}
 bool alerting()const{return !episode_.empty();}
};
}}
