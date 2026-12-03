// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// What the printer's published mode allows, decided in one place. Views ask
// the policy ("is openACE in charge", "is this an ACE slot", "may Head 2
// load from A3, and if not why") instead of comparing owner and kind strings.
// It reads only the status it was built from; it holds no state of its own.
#include "head_label.hpp"
#include <nlohmann/json.hpp>
#include <string>
namespace wmp_ui {
using Json = nlohmann::json;

// Who publishes printer control: WM+ alone (standalone) or openACE. A missing
// owner or "unknown" is Unknown; any other value is Other.
enum class ControlOwner {Unknown,Standalone,OpenAce,Other};
// Where a filament source feeds from.
enum class SourceKind {Other,Ace,External};

// Whether an action is allowed and, when it is not, what to do instead.
struct Permission {
 bool allowed;std::string reason;
 Permission():allowed(true){}
 Permission(bool ok,std::string why):allowed(ok),reason(std::move(why)){}
 static Permission refuse(std::string why){return Permission(false,std::move(why));}
 explicit operator bool()const{return allowed;}
};

inline SourceKind source_kind(const Json&source){
 if(!source.is_object())return SourceKind::Other;
 const auto kind=source.value("kind","");
 return kind=="ace"?SourceKind::Ace:kind=="external"?SourceKind::External:SourceKind::Other;
}
inline bool ace_source(const Json&source){return source_kind(source)==SourceKind::Ace;}
inline bool external_source(const Json&source){return source_kind(source)==SourceKind::External;}

class ModePolicy {
 const Json*data_;ControlOwner owner_;bool fresh_;
 static ControlOwner owner_of(const Json&data){
  if(!data.is_object())return ControlOwner::Unknown;
  const auto owner=data.value("owner","unknown");
  return owner=="standalone"?ControlOwner::Standalone:owner=="openace"?ControlOwner::OpenAce:
   owner=="unknown"?ControlOwner::Unknown:ControlOwner::Other;
 }
 std::string job()const{return data_->is_object()?data_->value("job",Json::object()).value("state",""):std::string();}
public:
 // The policy refers to `data`; build it where the status is in hand.
 explicit ModePolicy(const Json&data):data_(&data),owner_(owner_of(data)),fresh_(data.is_object()&&data.value("fresh",false)){}
 ControlOwner owner()const{return owner_;}
 bool fresh()const{return fresh_;}
 bool standalone()const{return owner_==ControlOwner::Standalone;}
 bool openace()const{return owner_==ControlOwner::OpenAce;}
 // WM+ or openACE controls the printer (not unknown, not another owner).
 bool controlled()const{return standalone()||openace();}
 bool unknown()const{return owner_==ControlOwner::Unknown;}
 bool live_standalone()const{return fresh_&&standalone();}
 bool live_openace()const{return fresh_&&openace();}
 bool live_controlled()const{return fresh_&&controlled();}

 // Features that exist in one mode only.
 // Saved filament appearance and the WM+ filament catalogue are standalone.
 bool filament_appearance()const{return standalone();}
 bool filament_catalogue()const{return standalone();}
 // openACE units, unit setup and the per-slot temperature editor.
 bool ace_units()const{return openace();}
 // WM+ records its own filament and toolhead operations under the printer
 // session; with openACE they carry the print helper's session.
 const char*operation_session_key()const{return openace()?"print_helper_session":"session";}
 std::string operation_session()const{return data_->is_object()?data_->value(operation_session_key(),""):std::string();}
 // Step-by-step progress: WM+ drives the steps (standalone, or a WM-owned
 // physical step under openACE).
 bool numbered_steps(const Json&operation)const{return standalone()||operation.value("physical_owner","")=="wm";}

 // Filament actions on one physical head (h0..h3).
 // Load or Unload: a physical reason from live status, or none.
 Permission filament_action(const std::string&head,const std::string&action,const Json&source)const;
 // Edit what is in a head (its filament settings).
 Permission filament_edit(const std::string&head)const;
 // Load of an ACE slot on a head loaded from another ACE slot is a swap.
 static bool swap(const Json&loaded,const std::string&source);
 // Mount/Dock from the Tools page.
 bool toolhead_action(bool pending)const;
 // Nozzle settings from the Tools page.
 bool nozzle_edit(bool pending)const;
};
inline ModePolicy mode_of(const Json&data){return ModePolicy(data);}
}
