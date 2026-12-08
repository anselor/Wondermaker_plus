// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <nlohmann/json.hpp>
#include "colour_assignment.hpp"
#include "mode_policy.hpp"
#include <algorithm>
#include <functional>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <locale>
#include <map>
#include <set>
#include <string>
#include <vector>
namespace wmp_ui {
using Json = nlohmann::json;
// Backend permission for an explicit repair of this paused tool-change fault.
// Ordinary paused jobs and other owners never gain manual coupling permission.
inline bool paused_toolhead_repair_available(const Json&data){
 const auto permission=data.value("toolchange_pause",Json::object());
 return mode_of(data).live_standalone()
  &&data.value("job",Json::object()).value("state","")=="paused"
  &&permission.is_object()&&permission.value("manual_toolhead_available",Json())==Json(true);
}

// A normal paused job permits only the head/action advertised by its captured
// pause context. The backend revalidates this observation before moving.
inline bool paused_toolhead_action_available(const Json&data,const std::string&head,const std::string&action){
 if(paused_toolhead_repair_available(data))return true;
 if(!data.value("fresh",false)||!mode_of(data).standalone()||data.value("job",Json::object()).value("state","")!="paused")return false;
 const auto permission=data.value("paused_toolhead_actions",Json::object());
 if(!permission.is_object()||permission.value("head","")!=head)return false;
 const auto actions=permission.value("actions",Json::array());
 return (action=="take"||action=="dock")&&actions.is_array()&&std::find(actions.begin(),actions.end(),Json(action))!=actions.end();
}

// Cosmetic text never supplies command authority. Preserve the raw JSON in
// snapshots/drafts; only rendering substitutes an unavailable display value.
inline std::string identity_display_text(const Json&row,const std::string&field,const std::string&fallback){
 if(!row.is_object()||!row.contains(field)||!row[field].is_string())return fallback;
 const auto value=row[field].get<std::string>();
 if(field=="color"&&(value.size()!=7||value[0]!='#'||value.substr(1).find_first_not_of("0123456789abcdefABCDEF")!=std::string::npos))return fallback;
 return value;
}
// Missing diagnostic text is local to its operation; never invent completion
// or lose a valid reason because a backend returned a malformed message.
inline std::string operation_display_text(const Json&row,const std::string&field,const std::string&fallback){
 if(!row.is_object()||!row.contains(field))return fallback;
 return row[field].is_string()?row[field].get<std::string>():fallback+" ["+field+" text unavailable]";
}
// Diagnostic values are bounded control-state labels, never whole payloads,
// filenames, identities, session tokens or configuration revisions.
inline std::string rejection_value(const std::string&value){
 std::string out;for(unsigned char c:value){if(out.size()==64)break;out+=c>=32&&c<127?char(c):'?';}
 return out.empty()?"<empty>":out;
}

// Read-only hub progress belongs to the physical head, regardless of which
// client started selection. It never supplies a command or cancellation token.
inline std::string hub_search_text(const Json&data,const std::string&head="",bool active_only=false)try{
 if(!mode_of(data).openace())return {};
 const auto&h=data.at("hub_search");
 const std::string id=h.at("head"), phase=h.at("phase");
 if(id.size()!=2||id[0]!='h'||id[1]<'0'||id[1]>'3'||(!head.empty()&&id!=head))return {};
 const bool terminal=phase=="confirmed"||phase=="stopped";
 if(active_only&&terminal)return {};
 std::string stage=phase=="probing"?"Feeding":phase=="relieving"?"Backing off":phase=="withdrawing"?"Withdrawing":
                   phase=="arrived"?"At inlet":phase=="confirmed"?"Confirmed":phase=="stopped"?"Stopped":"";
 if(stage.empty())return {};
 auto source=[](const Json&s){
  const std::string unit=s.at("unit");const auto slot=s.at("slot");
  if(unit.empty()||unit.size()>64||!slot.is_number_integer()||slot<0||slot>3)throw std::invalid_argument("source");
  return unit+" / Slot "+std::to_string(slot.get<int>()+1);
 };
 auto mm=[](const Json&v){if(!v.is_number())throw std::invalid_argument("distance");
  const double n=v.get<double>();if(!std::isfinite(n)||n<0||n>1000000)throw std::invalid_argument("distance");
  return std::to_string(static_cast<int>(std::round(n)))+" mm";};
 const auto&inlet=h.at("inlet_present");
 if(!inlet.is_boolean()&&!inlet.is_null())return {};
 return (data.value("fresh",false)?"":"Last known: ")+stage+" - "+head_label(id)+
  "\n"+source(h.at("departing"))+(h.at("measured_withdrawal_mm").is_null()?" / awaiting encoder":" withdrawn "+mm(h.at("measured_withdrawal_mm")))+
  "\n"+source(h.at("incoming"))+" inlet "+(inlet.is_null()?"unreadable":inlet==true?"present":"clear")+
  (phase=="confirmed"&&h.contains("saved_clearance_mm")&&!h.at("saved_clearance_mm").is_null()?" / saved "+mm(h.at("saved_clearance_mm")):"");
}catch(...){return {};}

// Only a coordinated Load/Unload that is running or waiting for the person
// holds other controls. A finished record of any shape is history.
inline bool filament_service_blocked(const Json&data)try{
 const auto record=data.value("filament_service",Json::object());
 if(!record.is_object())return false;
 const auto state=record.value("state","");
 return state=="pending"||state=="running"||state=="waiting";
}catch(...){return false;}
inline std::string filament_service_summary(const Json&data)try{
 if(!filament_service_blocked(data))return "";
 if(!data.value("fresh",false))return "Filament change\nWaiting for printer status";
 const auto record=data.value("filament_service",Json::object());
 const auto head=record.value("head","");const auto action=record.value("action","");
 if(head.size()!=2||head[0]!='h'||head[1]<'0'||head[1]>'3'||(action!="load"&&action!="unload"))return "Filament change\nIn progress";
 const auto title=std::string(action=="load"?"Load":"Unload")+" - "+head_label(head);
 const auto state=record.value("state","");
 if(record.value("cancel_requested",false))return title+"\nStopping...";
 if(state=="waiting"){
  const auto kind=record.value("result",Json::object()).value("waiting",Json::object()).value("kind","");
  return title+(kind=="insert_filament"?"\nInsert filament":kind=="remove_filament"?"\nRemove filament":"\nWaiting for confirmation");
 }
 return title+"\nIn progress";
}catch(...){return "";}
inline bool step_reverse_available(const Json&data,const std::string&head){
 const auto heads=data.value("step_reverse_heads",Json::object());
 return heads.is_object()&&!heads.empty()?heads.value(head,false):data.value("step_reverse",false);
}
inline std::string brand_sort_key(std::string name){
 for(auto&c:name)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
 return name;
}
// Call only when a user action is refused, never from availability polling.
inline void report_rejection(const char*action,const std::string&reason){
 std::string bounded;for(unsigned char c:reason){if(bounded.size()==512)break;bounded+=c>=32&&c<127?char(c):' ';}
 std::fprintf(stderr,"WM+ rejected %s: %s\n",action,bounded.c_str());
}
// Shared by native brand dropdowns. Keep saved spelling, reject list delimiters,
// and sort only after merging so neither Generic nor the selection is pinned.
inline std::vector<std::string> brand_choices(const std::vector<std::string>&catalogue,const std::string&selected){
 std::vector<std::string> result;
 auto add=[&](const std::string&name){
  if(name.empty()||name.size()>64)return;
  for(unsigned char c:name)if(c<32||c==127)return;
  for(const auto&old:result)if(brand_sort_key(old)==brand_sort_key(name))return;
  result.push_back(name);
 };
 add(selected);add("Generic");for(const auto&name:catalogue)add(name);
 std::sort(result.begin(),result.end(),[](const std::string&a,const std::string&b){return brand_sort_key(a)<brand_sort_key(b);});
 return result;
}
// Paused filament access is scoped to the original head and recorded runout heads.
inline bool paused_filament_for(const Json&data,const std::string&head=""){
 const auto pause=data.value("paused_filament",Json::object());const auto origin=pause.value("origin",Json::object());
 const auto id=origin.value("id","");const auto physical=pause.value("head","");
 const auto required=pause.value("filament_required",Json::array());
 const bool permitted=head.empty()||head==physical||(required.is_array()&&head.size()==2&&head[0]=='h'&&head[1]>='0'&&head[1]<='3'&&std::find(required.begin(),required.end(),head)!=required.end());
 return mode_of(data).live_standalone()&&data.value("job",Json::object()).value("state","")=="paused"&&
  pause.value("available",false)&&physical.size()==2&&physical[0]=='h'&&physical[1]>='0'&&physical[1]<='3'&&permitted&&
  origin.value("head","")==physical&&!data.value("session","").empty()&&origin.value("session","")==data.value("session","")&&
  id.size()==32&&id.find_first_not_of("0123456789abcdef")==std::string::npos;
}
// Hand-fed M600: the slicer's replacement for the paused head as one plain
// line, "name (material) colour"; "" when the pause names none.
inline std::string declared_filament_line(const Json&data,const std::string&head=""){
 if(!paused_filament_for(data,head))return "";
 const auto pause=data.value("paused_filament",Json::object());
 const auto declared=pause.value("declared_filament",Json());
 if(!pause.value("filament_change",false)||!declared.is_object()||(!head.empty()&&pause.value("head","")!=head))return "";
 auto text=[&](const char*key){const auto value=declared.value(key,Json());return value.is_string()?value.get<std::string>():std::string();};
 const auto name=text("name"),material=text("material"),colour=text("color");
 if(material.empty())return "";
 return (name.empty()?material:name+" ("+material+")")+(colour.empty()?"":" "+colour);
}
inline bool paused_direct_filament_for(const Json&data,const std::string&head="",const std::string&action=""){
 if(!data.value("fresh",false)||!mode_of(data).openace()||
    data.value("job",Json::object()).value("state","")!="paused")return false;
 for(const auto&plan:data.value("procedures",Json::array())){
  const auto physical=plan.value("head","");
  if(plan.value("paused_direct",false)&&plan.value("source","")=="external:"+physical&&
     (head.empty()||physical==head)&&(action.empty()||plan.value("action","")==action))return true;
 }
 return false;
}
inline bool filament_cosmetic_edit(const Json&before,const Json&after){
 if(!before.is_object()||!after.is_object())return false;
 auto previous=before,next=after;
 for(const auto*key:{"brand","color","additional_colors","appearance"}){previous.erase(key);next.erase(key);}
 return previous==next;
}
inline bool filament_hex_colour(const Json&value){
 if(!value.is_string())return false;
 const auto text=value.get<std::string>();
 return text.size()==7&&text[0]=='#'&&text.find_first_not_of("0123456789abcdefABCDEF",1)==std::string::npos;
}
inline bool filament_colour_list(const Json&value){
 if(!value.is_array())return false;
 for(const auto&entry:value)if(!filament_hex_colour(entry))return false;
 return true;
}
// "color" is the primary colour; "additional_colors" lists the others
// (contract agreed with openACE 2026-11-29). Gradient allows 5 colours in
// total, co-extrusion 3, standard and translucent exactly 1.
inline std::size_t filament_colour_limit(const Json&identity){
 const auto appearance=identity.value("appearance","standard");
 return appearance=="gradient"?5:appearance=="co-extrusion"?3:1;
}
// Write rule: Standard and Translucent clear the extra colours.
inline void filament_write_identity(Json&identity){
 if(identity.is_object()&&filament_colour_limit(identity)==1)identity.erase("additional_colors");
}
inline std::string filament_colours_reason(const Json&identity){
 if(!identity.contains("additional_colors"))return {};
 if(!filament_colour_list(identity["additional_colors"]))return "Extra filament colours must be a list of #RRGGBB values.";
 const auto appearance=identity.value("appearance","standard");
 const std::size_t limit=filament_colour_limit(identity);
 if(1+identity["additional_colors"].size()<=limit)return {};
 return limit==1?"A "+appearance+" filament has one colour.":"A "+appearance+" filament can have at most "+std::to_string(limit)+" colours.";
}
inline std::string filament_recipe_service_reason(const Json&data,const std::string&head){
 if(!mode_of(data).standalone())return {};
 const auto operation=data.value("filament_operation",Json::object());
 const auto state=operation.value("state","");
 if(state!="pending"&&state!="running")return {};
 const auto active=operation.value("head","");
 if(active.size()!=2||active[0]!='h'||active[1]<'0'||active[1]>'3')return "Cannot identify the head used by the active filament operation. Wait for it to finish before changing the recipe.";
 if(active==head)return "Wait for the filament operation on "+head_label(active)+" to finish before changing its recipe.";
 return {};
}
inline bool filament_details_ready(const Json&data){
 return data.value("filament_details_protocol",0)!=1||data.value("filament_details_ready",false);
}
// Backend proves this physical head is unused by the current stream. This is
// additive permission, never an inference from displayed logical mappings.
inline bool filament_recipe_write_allowed(const Json&data,const std::string&head){
 if(!mode_of(data).standalone()||!data.value("fresh",false)||head.size()!=2||head[0]!='h'||head[1]<'0'||head[1]>'3')return false;
 const auto protocol=data.value("filament_recipe_write_protocol",Json());
 const auto writes=data.value("filament_recipe_write",Json());
 if(!protocol.is_number_integer()||protocol!=1||!writes.is_object()||!writes.contains(head)||!writes[head].is_object())return false;
 const auto allowed=writes[head].value("allowed",Json());return allowed.is_boolean()&&allowed==true;
}
inline bool filament_identity_editable(const Json&data,const std::string&head){
 if(filament_recipe_write_allowed(data,head))return true;
 if(filament_service_blocked(data))return false;
 const auto job=data.value("job",Json::object()).value("state","");
 if(job=="idle"||job=="complete")return filament_recipe_service_reason(data,head).empty();
 if(job=="paused"&&mode_of(data).openace())return data.value("fresh",false);
 if(!paused_filament_for(data,head))return false;
 for(const auto*key:{"filament_operation","toolhead_operation"}){const auto state=data.value(key,Json::object()).value("state","");if(state=="running"||state=="unknown")return false;}
 for(const auto&h:data.value("heads",Json::array()))if(h.value("id","")==head)return h.value("loaded",Json::object()).value("state","")=="empty";
 return false;
}
inline Json filament_edit_identity(const Json&source){
 return source.value("last_used_identity",source.value("identity",Json::object()));
}
inline bool filament_source_edit_context_matches(const Json&data,const Json&context,const Json&source){
 if(data.value("owner","")!=context.value("owner",""))return false;
 const auto original_job=context.value("job",Json::object());
 const auto current_job=data.value("job",Json::object());
 if(!original_job.is_object()||!current_job.is_object())return false;
 if(mode_of(data).standalone()){
  for(const auto*key:{"session","identity_revision","job","paused_filament","command_generation"})
   if(data.value(key,Json())!=context.value(key,Json()))return false;
  // Inserting external filament changes routing eligibility, not the draft.
  if(!external_source(source)&&data.value("revision",Json())!=context.value("revision",Json()))return false;
 }
 if(original_job.value("state","")=="paused"&&
    (current_job.value("state","")!="paused"||current_job.value("id","")!=original_job.value("id","")))return false;
 unsigned matches=0;
 for(const auto&current:data.value("sources",Json::array())){
  if(current.value("id","")!=source.value("id",""))continue;
  for(const auto*key:{"kind","unit","slot","head","accepted_identity"})
   if(current.value(key,Json())!=source.value(key,Json()))return false;
  if(filament_edit_identity(current)!=filament_edit_identity(source))return false;
  ++matches;
 }
 return matches==1;
}
inline std::string filament_identity_reason(const Json&data,const std::string&head){
 if(filament_recipe_write_allowed(data,head))return {};
 const auto job=data.value("job",Json::object()).value("state","");
 if(job=="idle"||job=="complete")return filament_recipe_service_reason(data,head);
 if(!data.value("fresh",false))return "Paused filament edit requires fresh status.";
 if(job=="paused"&&mode_of(data).openace())return filament_service_blocked(data)?"Wait for filament service to finish.":"";
 if(!mode_of(data).standalone())return "Filament edit requires idle, complete or paused job; current="+rejection_value(job)+".";
 if(job!="paused")return "Filament edit requires idle, complete or captured paused job; current="+rejection_value(job)+".";
 const auto pause=data.value("paused_filament",Json::object());const auto origin=pause.value("origin",Json::object());const auto physical=pause.value("head","");
 if(!pause.value("available",false))return "Captured paused-filament context is unavailable.";
 if(physical.size()!=2||physical[0]!='h'||physical[1]<'0'||physical[1]>'3')return "Captured paused physical head is malformed.";
 const auto required=pause.value("filament_required",Json::array());
 if(!head.empty()&&head!=physical&&!(required.is_array()&&head.size()==2&&head[0]=='h'&&head[1]>='0'&&head[1]<='3'&&std::find(required.begin(),required.end(),head)!=required.end()))return "Selected head is outside the captured paused context: selected="+rejection_value(head)+", paused="+rejection_value(physical)+".";
 if(origin.value("head","")!=physical)return "Paused origin physical head changed.";
 if(data.value("session","").empty())return "Waiting for the printer...";
 if(origin.value("session","")!=data.value("session",""))return "The printer restarted during the pause. Resume or cancel the print first.";
 const auto id=origin.value("id","");if(id.size()!=32||id.find_first_not_of("0123456789abcdef")!=std::string::npos)return "Paused origin identifier is malformed.";
 for(const auto*key:{"filament_operation","toolhead_operation"}){const auto state=data.value(key,Json::object()).value("state","");if(state=="running"||state=="unknown")return std::string(key)+" prevents paused editing: state="+rejection_value(state)+".";}
 for(const auto&h:data.value("heads",Json::array()))if(h.value("id","")==head)return "Paused filament editing requires empty head; loaded.state="+rejection_value(h.value("loaded",Json::object()).value("state",""))+".";
 return "Selected physical head is unavailable: head="+rejection_value(head)+".";
}
// Slicer estimates belong to the sliced filament, regardless of its destination.
inline std::string filament_usage_text(const Json&slice){
 for(const auto*key:{"filament_used_g","filament_used_mm"}){
  if(!slice.contains(key)||!slice[key].is_number())continue;
  const auto value=slice[key].get<double>();if(!std::isfinite(value)||value<0)continue;
  std::ostringstream text;text.imbue(std::locale::classic());
  text<<std::fixed<<std::setprecision(2)<<value<<(std::string(key)=="filament_used_g"?" g":" mm");return text.str();
 }
 return "";
}
inline std::uint32_t stage_color(int index,int active,bool complete=false){return complete||index<active?0xff999999U:index==active?0xffff6600U:0xffeeeeeeU;}
struct Request { std::string action, revision, owner; Json arguments; };
struct Receipt { std::string id, state, message; }; // pending/refused/unknown; never completion by timer
struct Backend {
 virtual ~Backend() = default;
 virtual std::string unavailable(const std::string& action) const = 0;
 virtual Receipt submit(const Request&) = 0;
};
struct StubBackend : Backend {
 std::string unavailable(const std::string&) const override {
  return "This action is not available on this printer.";
 }
 Receipt submit(const Request&) override {return {"", "refused", "This action is not available on this printer."};}
};
// Print-preview and source-picker controller for native/stock_preview_page.hpp.
class App {
public:
 explicit App(Backend& backend):backend_(backend){}
 // Called once on a native file-preview handoff, not on status refreshes.
 void print_options(bool leveling,bool timelapse,bool available){
  timelapse_available_=available;
  options_={{"leveling",leveling},{"timelapse",available&&timelapse}};
 }
 // Normalized presentation snapshot. This is a WM+ adapter contract, not an
 // assertion that openACE currently publishes these fields.
 void update(Json snapshot) {
  if (!snapshot.is_object() || !snapshot.contains("revision") || !snapshot["revision"].is_string()
      || !snapshot.contains("heads") || !snapshot["heads"].is_array()
      || !snapshot.contains("sources") || !snapshot["sources"].is_array()
      || !snapshot.contains("units") || !snapshot["units"].is_array()) {
   data_["fresh"]=false; notice_="Printer status unavailable"; return;
  }
  if(!valid(snapshot)){data_["fresh"]=false;notice_="Invalid printer status; changes disabled";return;}
  if(!data_.value("revision","").empty()&&(snapshot["revision"]!=data_["revision"]||
     snapshot.value("session","")!=data_.value("session","")||snapshot.value("owner","")!=data_.value("owner","")||
     (mode_of(snapshot).standalone()&&snapshot.value("fresh",false)&&!selection_.empty()))) {
   const auto previous_selection=selection_;
   if(mode_of(snapshot).standalone()&&mode_of(data_).standalone()&&
      snapshot.value("session","")==data_.value("session","")&&snapshot.value("fresh",false)){
    Json kept=Json::object();
    for(auto it=selection_.begin();it!=selection_.end();++it){
     const auto before=selection_binding(data_,file_,it.key(),it.value());
     if(!before.is_null()&&before==selection_binding(snapshot,file_,it.key(),it.value()))kept[it.key()]=it.value();
    }
    selection_=std::move(kept);preview_revision_=snapshot.value("revision","");
   }else{selection_=Json::object();preview_revision_="";}
   if((modal_=="sources"||modal_=="routes")&&(snapshot["revision"]!=data_["revision"]||snapshot.value("session","")!=data_.value("session","")||snapshot.value("owner","")!=data_.value("owner","")||selection_!=previous_selection)){
    modal_.clear();picker_revision_.clear();notice_="Preview or routing changed. Reopen the source chooser and review the assignments.";
   }
  }
  data_=std::move(snapshot);
  if(busy()&&(operation_.value("owner","")!=data_.value("owner","")||operation_.value("session","")!=data_.value("session",""))) {operation_["state"]="unknown";operation_["allowed_actions"]=Json::array();operation_["message"]="The printer restarted. Check the result before trying again.";}
  // Acknowledgement alone never clears pending work; only a matching receipt.
  if (unresolved(operation_) && data_.contains("receipts") && data_["receipts"].is_object()) {
   auto id=operation_.value("id", "");
   if (data_["receipts"].contains(id)) {
    const auto&r=data_["receipts"][id];
    if (r.is_object()) {
     if(data_.value("session","")!=operation_.value("session","")||data_.value("owner","")!=operation_.value("owner","")||r.value("owner","")!=operation_.value("owner","")||r.value("session","")!=operation_.value("session","")||r.value("action","")!=operation_.value("action",""))return;
     auto result=r.value("state", "unknown");
     if(result!="pending"&&result!="partial"&&result!="unknown"&&result!="complete"&&result!="refused"&&result!="failed")result="unknown";
     operation_["state"]=result;operation_["message"]=r.value("message", "");operation_["allowed_actions"]=r.value("allowed_actions",Json::array());
     // Shown in plain words by operation_notice(), for its own file only.
    }
   }
  }
 }
 const Json& data()const{return data_;}
 const Json& operation()const{return operation_;}
 const std::string& page()const{return page_;}
 const std::string& notice()const{return notice_;}
 // Semantic preview data for the stock-widget adapter. No mock coordinates
 // or replacement-page widgets: use the same selections and admission rules
 // as the command path so the native view cannot invent a second mapping.
 Json preview_state()const {
  auto file=find("files",file_);Json rows=Json::array();
  if(file)for(const auto&slice:file->value("sliced",Json::array())){
   const auto id=slice.value("id","");
   auto route=selection_.contains(id)?find("routes",selection_[id]):nullptr;
   auto source=route?find("sources",route->value("source","")):nullptr;
   rows.push_back({{"id",id},{"sliced",slice},
    {"route",route?*route:Json()},{"source",source?*source:Json()},
    {"eligible",route&&eligible(*route,id)}});
  }
  const auto reason=start_problem();
  auto notice=notice_.empty()?operation_notice():notice_;
  if(notice.empty()&&reason.empty()&&file&&!file->value("usage_known",true))notice="Usage unavailable; all filament presets are shown.";
  return {{"file",file?*file:Json()}, {"rows",rows},{"mapping_summary",mapping_summary()},{"options",options_},
   {"timelapse_available",timelapse_available_},{"fresh",data_.value("fresh",false)},
   {"editable",data_.value("fresh",false)&&!busy()&&!mode_of(data_).unknown()&&(data_.value("job",Json::object()).value("state","")=="idle"||data_.value("job",Json::object()).value("state","")=="complete")},
   {"revision",data_.value("revision","")},{"session",data_.value("session","")},
   {"can_start",page_=="preview"&&reason.empty()},
   {"reason",reason},{"notice",notice},{"operation",operation_},{"material_review",!material_review_.is_null()},{"material_warning",material_warning()}};
 }
 Json source_picker_state()const {
  Json out=data_;Json choices=Json::object();
  const bool open=modal_=="sources"||modal_=="routes";
  const bool editable=open&&picker_revision_==data_.value("revision","")&&preview_state().value("editable",false);
  if(open)for(const auto&source:data_.value("sources",Json::array())){
   Json routes=Json::array();
   for(const auto&route:data_.value("routes",Json::array()))if(route.value("source","")==source.value("id","")&&eligible(route,row_))routes.push_back(route);
   choices[source.value("id","")]=routes;
  }
  out["picker_choices"]=choices;out["picker_editable"]=editable;
  out["picker_open"]=open;out["picker_row"]=row_;
  out["picker_route_source"]=modal_=="routes"?source_:"";
  return out;
 }
 // reprint: fill the mapping from the last WM+ print of this file when it
 // still applies (see reuse_last_mapping); otherwise auto-colour as usual.
 void loading_preview(const std::string&path,bool reprint=false){material_review_=Json();file_=path;reprint_=reprint;selection_=Json::object();navigate("preview-loading");}
 bool reprint_pending()const{return reprint_;}
 std::string unavailable(const std::string& action) const {
  if(!data_.value("fresh",false))return "Printer status is unavailable: fresh=false. Refresh before making changes.";
  if(mode_of(data_).unknown())return "Printer control owner is unknown.";
  if (busy()) return "Another operation is unresolved: action="+rejection_value(operation_.value("action",""))+", state="+rejection_value(operation_.value("state",""))+", control.state="+rejection_value(operation_.value("control_request",Json::object()).value("state",""))+", cancel.state="+rejection_value(operation_.value("cancel_request",Json::object()).value("state",""))+".";
  const auto job=data_.value("job",Json::object()).value("state","unknown");
  if(action=="start_print"&&job!="idle"&&job!="complete")return "Another print is active.";
  if (job=="unknown") return "Print state is unknown.";
  if (!data_.value("capabilities",Json::object()).value(action,false)) return "This action is not available on this printer.";
  return backend_.unavailable(action);
 }
 // UI events carry stable IDs, never raw G-code.
 void event(const std::string& id) {
  notice_.clear();
  if(id=="source-picker-back"){if(modal_=="routes"){modal_="sources";source_.clear();}return;}
  if (id=="close") {modal_.clear();return;}
  if (id.compare(0,5,"file:")==0) {
   file_=id.substr(5);selection_=Json::object();preview_revision_=data_.value("revision","");navigate("preview");
   if(page_=="preview"&&!(reprint_&&reuse_last_mapping()))suggest_mapping();
   reprint_=false;return;
  }
  if (id.compare(0,4,"map:")==0) {
   auto file=find("files",file_);bool found=false;if(file)for(const auto&row:file->value("sliced",Json::array()))if(row.value("id","")==id.substr(4))found=true;
   if(page_!="preview"||!found||!preview_state().value("editable",false))return;
   row_=id.substr(4);picker_revision_=data_.value("revision","");modal_="sources";return;
  }
  if (id.compare(0,13,"route-source:")==0) {if(modal_!="sources"||picker_revision_!=data_.value("revision",""))return;source_=id.substr(13);modal_="routes";return;}
  if (id.compare(0,7,"choose:")==0) {if((modal_!="sources"&&modal_!="routes")||picker_revision_!=data_.value("revision","")||!preview_state().value("editable",false))return;auto r=find("routes",id.substr(7));if(!r||!eligible(*r,row_))return;selection_[row_]=r->at("id");preview_revision_=data_.value("revision","");modal_.clear();return;}
  if (id=="leveling" || id=="timelapse") {if(id=="timelapse"&&!timelapse_available_)return;options_[id]=!options_.value(id,false);return;}
  if(id=="material-review-cancel"){material_review_=Json();return;}
  if(id=="start"||id=="material-review-confirm"){
   const auto reason=start_problem();
   if(!reason.empty()){material_review_=Json();notice_=reason;return;}
   const bool confirm=id=="material-review-confirm";
   if(confirm&&(material_review_.is_null()||material_review_!=material_binding())){material_review_=Json();notice_="Print context changed. Review the filament selection again.";return;}
   if(!confirm&&(mode_of(data_).standalone()||!material_warning().empty())){material_review_=material_binding();return;}
   Json args={{"file",file_},{"routes",selection_},{"options",options_}};
   if(mode_of(data_).standalone()&&data_.value("print_material_confirmation_protocol",0)==1)args["material_confirmation"]=confirm;
   material_review_=Json();submit("start_print",args,"job");return;
  }
 }
private:
 Backend& backend_;
 Json material_review_;
 Json data_={{"revision",""},{"owner","unknown"},{"fresh",false},{"heads",Json::array()},{"sources",Json::array()},{"units",Json::array()}},operation_=Json::object(),selection_=Json::object(),options_=Json::object();
 bool timelapse_available_=true,reprint_=false;
 // The mapping of the last start_print this App submitted, for Re-print.
 Json last_print_;
 std::string page_="home",modal_,notice_,source_,file_,row_,preview_revision_,picker_revision_;
 static bool valid(const Json&s) {
  try {
   if(s.value("owner","")!="unknown"&&!mode_of(s).controlled())return false;
   if(!s.contains("session")||!s["session"].is_string()||!s.at("fresh").is_boolean()||!s.at("owner").is_string()||!s.at("job").is_object()||!s.at("job").at("state").is_string()||!s.at("capabilities").is_object())return false;
   for(const auto&v:s["capabilities"])if(!v.is_boolean())return false;
   for(const auto&key:{"heads","sources","units","routes","files","candidates"}) {
    if(!s.contains(key)){continue;}
    if(!s[key].is_array()||s[key].size()>128)return false;
    std::set<std::string>ids;
    for(const auto&row:s[key]){if(!row.is_object()||!row.contains("id")||!row["id"].is_string()||!ids.insert(row["id"].get<std::string>()).second)return false;
     for(const auto&field:{"name","head","source","unit","kind","label","context","logical_name","device_label","mounting"})if(row.contains(field)&&!row[field].is_string())return false;
     for(const auto&field:{"actual","target"})if(row.contains(field)&&!row[field].is_number_integer())return false;
     for(const auto&field:{"available","connected","eligible"})if(row.contains(field)&&!row[field].is_boolean())return false;
     if(ace_source(row)&&(!row.contains("slot")||!row["slot"].is_number_integer()||row["slot"].get<int>()<0||row["slot"].get<int>()>255))return false;
     if(row.contains("identity")){if(!row["identity"].is_object())return false;for(auto it=row["identity"].begin();it!=row["identity"].end();++it)if(!(s["owner"]=="standalone"&&(it.key()=="brand"||it.key()=="color"))&&!(it.key()=="additional_colors"&&filament_colour_list(it.value()))&&!it.value().is_string()&&!((it.key()=="nozzle_temp"||it.key()=="nozzle_temp_min"||it.key()=="nozzle_temp_max"||it.key()=="bed_temp")&&it.value().is_number()))return false;}
     if(row.contains("loaded")){const auto&l=row["loaded"];if(!l.is_object()||!l.at("state").is_string())return false;if(l.contains("source")&&!l["source"].is_string())return false;if(l.contains("identity")){if(!l["identity"].is_object())return false;for(auto it=l["identity"].begin();it!=l["identity"].end();++it)if(!(s["owner"]=="standalone"&&(it.key()=="brand"||it.key()=="color"))&&!(it.key()=="additional_colors"&&filament_colour_list(it.value()))&&!it.value().is_string()&&!((it.key()=="nozzle_temp"||it.key()=="nozzle_temp_min"||it.key()=="nozzle_temp_max"||it.key()=="bed_temp")&&it.value().is_number()))return false;}}
     if(row.contains("assignments")){if(!row["assignments"].is_object())return false;for(const auto&v:row["assignments"])if(!v.is_string())return false;}
     if(row.contains("sliced")){if(!row["sliced"].is_array())return false;for(const auto&v:row["sliced"]){if(!v.is_object())return false;for(auto it=v.begin();it!=v.end();++it){if(it.key()=="filament_used_g"||it.key()=="filament_used_mm"){if(!it.value().is_number()||!std::isfinite(it.value().get<double>())||it.value().get<double>()<0)return false;}else if(it.key()=="color_known"||it.key()=="out_of_range"){if(!it.value().is_boolean())return false;}else if(!it.value().is_string())return false;}}}
     if(row.contains("sliced_rows")){if(!row["sliced_rows"].is_array())return false;for(const auto&v:row["sliced_rows"])if(!v.is_string())return false;}
    }
   }
   if(s["heads"].size()>4)return false;
   for(const auto&field:{"name","source","head","message","hold","id","context"})if(s["job"].contains(field)&&!s["job"][field].is_string())return false;
   if(s["job"].contains("allowed_actions")){if(!s["job"]["allowed_actions"].is_array())return false;for(const auto&v:s["job"]["allowed_actions"])if(!v.is_string())return false;}
   if(s.contains("receipts")){if(!s["receipts"].is_object())return false;for(const auto&r:s["receipts"]){if(!r.is_object()||!r.at("state").is_string())return false;for(const auto&field:{"message","owner","session","action"})if(r.contains(field)&&!r[field].is_string())return false;if(r.contains("allowed_actions")){if(!r["allowed_actions"].is_array())return false;for(const auto&a:r["allowed_actions"])if(!a.is_string())return false;}}}
   for(const auto&field:{"procedures","import_files","brands","materials"})if(s.contains(field)&&!s[field].is_array())return false;
   for(const auto&v:s.value("procedures",Json::array())){if(!v.is_object())return false;for(auto it=v.begin();it!=v.end();++it){if(it.key()=="filament_used_g"||it.key()=="filament_used_mm"){if(!it.value().is_number()||!std::isfinite(it.value().get<double>())||it.value().get<double>()<0)return false;}else if(!it.value().is_string())return false;}}
   for(const auto&field:{"brands","import_files","materials"})for(const auto&v:s.value(field,Json::array()))if(!v.is_string())return false;
   if(s.contains("validated_imports")&&!s["validated_imports"].is_object())return false;
   return true;
  }catch(...){return false;}
 }
 const Json* find(const std::string& collection,const std::string& id)const {
  if(!data_.contains(collection)||!data_[collection].is_array())return nullptr;
  for(const auto&x:data_[collection])if(x.value("id","")==id)return &x;
  return nullptr;
 }
 static bool unresolved(const Json&item) {const auto s=item.value("state","");return s!=""&&s!="complete"&&s!="refused"&&s!="failed";}
 bool busy()const {return unresolved(operation_)&&(operation_.value("state","")!="unknown"||operation_.value("delivery_pending",false));}
 void navigate(const std::string& target) {material_review_=Json();page_=target;modal_.clear();}
 void submit(const std::string& action,Json args,const std::string& origin) {
  auto why=unavailable(action);
  if(!why.empty()){notice_=why;return;}
  auto receipt=backend_.submit({action,data_.value("revision",""),data_.value("owner","unknown"),args});
  notice_=receipt.message;
  if(receipt.state=="refused"||receipt.id.empty())return;
  if(receipt.state!="pending"&&receipt.state!="unknown")receipt.state="unknown";
  operation_={{"id",receipt.id},{"owner",data_.value("owner","")},{"session",data_.value("session","")},{"action",action},{"arguments",args},{"origin",origin},{"state",receipt.state},{"message",receipt.message}};
  modal_.clear();page_="operation";
  if(action=="start_print")remember_print_mapping(receipt.id);
 }
 // Re-print reuse is bound to the exact file revision and, per row, to the
 // route, source, head and filament identity that were printed.
 Json reuse_binding(const std::string&row,const std::string&route_id)const {
  const auto route=find("routes",route_id);if(!route||!eligible(*route,row))return Json();
  const auto source=find("sources",route->value("source",""));
  if(!source||(ace_source(*source)&&source->value("present",Json())!=true))return Json();
  const auto head=find("heads",source->value("head",""));if(!head)return Json();
  const auto loaded=head->value("loaded",Json::object());
  return {{"route",route_id},{"tool",route->value("tool",Json())},{"source",source->value("id","")},
   {"head",source->value("head","")},{"identity",source->value("identity",Json::object())},
   {"loaded",{{"state",loaded.value("state","")},{"source",loaded.value("source","")},{"identity",loaded.value("identity",Json::object())}}}};
 }
 Json reuse_bindings(const Json&routes)const {
  const auto file=find("files",file_);if(!file||!routes.is_object())return Json();
  const auto rows=file->value("sliced",Json::array());
  // Every tool the file selects must be covered, and nothing else.
  if(rows.empty()||rows.size()!=routes.size())return Json();
  Json bindings=Json::object();
  for(const auto&slice:rows){
   const auto id=slice.value("id","");
   if(!routes.contains(id)||!routes[id].is_string())return Json();
   auto binding=reuse_binding(id,routes[id].get<std::string>());
   if(binding.is_null())return Json();
   bindings[id]=std::move(binding);
  }
  return bindings;
 }
 void remember_print_mapping(const std::string&submission){
  last_print_=Json();
  const auto file=find("files",file_);if(!file)return;
  const auto revision=file->value("file_revision",Json());
  auto bindings=reuse_bindings(selection_);
  if(!revision.is_array()||revision.size()!=5||bindings.is_null())return;
  last_print_={{"submission",submission},{"owner",data_.value("owner","")},{"session",data_.value("session","")},
   {"file",file_},{"file_revision",revision},{"routes",selection_},{"bindings",std::move(bindings)},{"options",options_}};
 }
 // The backend's completion record names the submission that printed this
 // exact file. Any change to the file, a head or its filament falls back.
 bool reuse_last_mapping(){
  if(!last_print_.is_object()||!preview_state().value("editable",false))return false;
  const auto file=find("files",file_);if(!file)return false;
  const auto done=data_.value("completed_print",Json());
  if(!done.is_object()||done.value("submission_id","")!=last_print_.value("submission","")
     ||done.value("filename","")!=file_||last_print_.value("file","")!=file_
     ||last_print_.value("owner","")!=data_.value("owner","")||last_print_.value("session","")!=data_.value("session","")
     ||done.value("file_revision",Json())!=last_print_.at("file_revision")
     ||file->value("file_revision",Json())!=last_print_.at("file_revision"))return false;
  const auto&routes=last_print_.at("routes");
  if(reuse_bindings(routes)!=last_print_.at("bindings"))return false;
  selection_=routes;notice_="Using the filament mapping from the last print of this file.";
  // The print options of that run come back with it (leveling, timelapse).
  const auto options=last_print_.value("options",Json::object());
  for(const auto*key:{"leveling","timelapse"})if(options.contains(key)&&options[key].is_boolean())options_[key]=options[key];
  if(!timelapse_available_)options_["timelapse"]=false;
  return true;
 }
 // A metadata revision does not invalidate unrelated selected print rows.
 // Compare the selected row's binding, not live temperature or other heads.
 static Json selection_binding(const Json&data,const std::string&file,const std::string&row,const std::string&route_id){
  auto unique=[](const Json&items,const std::string&id){Json found;for(const auto&item:items)if(item.value("id","")==id){if(!found.is_null())return Json();found=item;}return found;};
  const auto f=unique(data.value("files",Json::array()),file);
  const auto r=unique(data.value("routes",Json::array()),route_id);
  if(!f.is_object()||!r.is_object()||!r.value("eligible",false))return Json();
  const auto slice=unique(f.value("sliced",Json::array()),row);
  const auto source=unique(data.value("sources",Json::array()),r.value("source",""));
  if(!slice.is_object()||!source.is_object()||!source.value("available",false))return Json();
  const auto head=unique(data.value("heads",Json::array()),source.value("head",""));
  const auto rows=r.value("sliced_rows",Json::array());
  if(!head.is_object()||std::find(rows.begin(),rows.end(),row)==rows.end())return Json();
  auto route=r;route.erase("sliced_rows");route.erase("material_warnings");
  return {{"file",file},{"identity",f.value("file_identity",Json())},{"slice",slice},
   {"route",route},{"warning",r.value("material_warnings",Json::object()).value(row,Json())},
   {"source",source},{"head",head.value("id","")},{"loaded",head.value("loaded",Json::object())},
   {"nozzle",head.value("nozzle",Json::object())}};
 }
 std::string mapping_summary()const {
  std::string text;auto file=find("files",file_);if(!file)return text;
  for(const auto&slice:file->value("sliced",Json::array())){
   const auto id=slice.value("id","");auto route=selection_.contains(id)?find("routes",selection_[id]):nullptr;
   if(!route)continue;
   const auto head=route->value("head","");
   if(head.size()!=2||head[0]!='h'||head[1]<'0'||head[1]>'3')continue;
   if(!text.empty())text+='\n';
   text+="T"+id+": "+head_label(head);
  }
  return text;
 }
 Json material_binding()const {auto f=find("files",file_);return {{"file",file_},{"file_identity",f?f->value("file_identity",Json()):Json()},{"routes",selection_},{"options",options_},{"revision",data_.value("revision","")},{"session",data_.value("session","")}};}
 std::string material_warning()const {
  if(!mode_of(data_).standalone()||data_.value("print_material_confirmation_protocol",0)!=1)return "";
  std::string text;for(auto it=selection_.begin();it!=selection_.end();++it){auto r=find("routes",it.value());if(!r)continue;auto warnings=r->value("material_warnings",Json::object());if(warnings.contains(it.key())){if(!text.empty())text+="\n";text+=warnings[it.key()].get<std::string>();}}
  return text;
 }
 bool eligible(const Json& route,const std::string& row)const {
  auto s=find("sources",route.value("source",""));
  if(!s||!s->value("available",false)||s->value("head","").empty()||!route.value("eligible",false))return false;
  auto allowed=route.value("sliced_rows",Json::array());return std::find(allowed.begin(),allowed.end(),row)!=allowed.end();
 }
 // Fill the draft once. Live refreshes may invalidate a choice, but never
 // silently replace a suggestion or an operator edit.
 void suggest_mapping(){
  const auto file=find("files",file_);
  if(!file||!file->value("metadata_error","").empty()||!preview_state().value("editable",false))return;
  // openACE: file tool Tn prints on virtual tool Tn when that route fits.
  if(mode_of(data_).openace())for(const auto&slice:file->value("sliced",Json::array())){
   const auto row=slice.value("id","");const auto route=find("routes","T"+row);
   if(route&&eligible(*route,row))selection_[row]=route->at("id");
  }
  struct Match {std::string row,source,route;int distance;};
  std::vector<Match> matches;
  for(const auto&slice:file->value("sliced",Json::array())){
   const auto row=slice.value("id","");
   if(selection_.contains(row))continue;
   const auto family=mapping_family(slice.value("material",""));
   const int colour=mapping_rgb(slice);
   if(family.empty()||colour<0)continue;
   for(const auto&route:data_.value("routes",Json::array())){
    if(!eligible(route,row))continue;
    const auto source=find("sources",route.value("source",""));
    const auto source_id=source->value("id","");
    auto identity=source->value("identity",Json::object());
    if(ace_source(*source)){
     if(source->value("present",Json())!=true||source->value("color_known",Json(true))!=true)continue;
    }else{
     const auto head=find("heads",source->value("head",""));
     const auto loaded=head?head->value("loaded",Json::object()):Json::object();
     if(loaded.value("state","")!="loaded"||loaded.value("source","")!=source_id||loaded.value("color_known",Json(true))!=true)continue;
     identity=loaded.value("identity",Json::object());
    }
    if(mapping_family(identity.value("material",""))!=family)continue;
    const auto appearance=identity_display_text(identity,"appearance","standard");
    if(appearance!="standard"&&appearance!="translucent")continue;
    const int actual=mapping_rgb(identity);
    if(actual<0)continue;
    matches.push_back({row,source_id,route.value("id",""),mapping_distance(colour,actual)});
   }
  }
  std::map<std::string,std::size_t> rows,sources;
  for(const auto&match:matches){
   if(!rows.count(match.row))rows.emplace(match.row,rows.size());
   if(!sources.count(match.source))sources.emplace(match.source,sources.size());
  }
  if(rows.empty())return;

  // Fill as many rows as possible, then maximize exact matches, then
  // minimize total colour distance. Dummy columns allow unassigned rows.
  const long long approximate=(1LL<<28)*rows.size();
  const long long missing=approximate*(rows.size()+1), ineligible=2*missing;
  const auto source_count=sources.size();
  std::vector<std::vector<long long>> costs(rows.size(),
    std::vector<long long>(source_count+rows.size(),missing));
  std::vector<std::vector<const std::string*>> routes(rows.size(),
    std::vector<const std::string*>(source_count,nullptr));
  for(auto&row:costs)std::fill_n(row.begin(),source_count,ineligible);
  for(const auto&match:matches){
   const auto row=rows.find(match.row),source=sources.find(match.source);
   if(row==rows.end()||source==sources.end())continue;
   auto&cost=costs[row->second][source->second];
   auto&route=routes[row->second][source->second];
   const auto score=match.distance==0?0:approximate+match.distance;
   if(score<cost){cost=score;route=&match.route;}
   else if(score==cost)route=nullptr; // Equivalent route aliases.
  }
  const auto best=minimum_colour_assignment(costs);
  for(const auto&row:rows){
   const auto column=best.columns[row.second];
   if(column>=source_count||!routes[row.second][column])continue;
   auto&cost=costs[row.second][column];
   const auto original=cost;
   cost=ineligible;
   const bool unique=minimum_colour_assignment(costs).cost>best.cost;
   cost=original;
   if(unique)selection_[row.first]=*routes[row.second][column];
  }
 }
 static std::string mapping_family(std::string material){
  const auto first=material.find_first_not_of(" \t");
  if(first==std::string::npos)return "";
  material=material.substr(first,material.find_last_not_of(" \t")-first+1);
  for(char&c:material)if(c>='a'&&c<='z')c=char(c-'a'+'A');
  if(material=="UNKNOWN")return "";
  if(material=="PLA+"||material=="PLA PLUS"||material=="PLA MATTE"||material=="MATTE PLA"||
     material=="PLA TRANSLUCENT"||material=="TRANSLUCENT PLA")return "PLA";
  if(material=="PLA SILK")return "SILK PLA";
  return material;
 }
 static int mapping_rgb(const Json&identity){
  if(identity.value("color_known",Json(true))!=true)return -1;
  const auto value=identity.value("color",Json());
  if(!value.is_string())return -1;
  const auto colour=value.get<std::string>();
  if(colour.size()!=7||colour[0]!='#'||colour.find_first_not_of("0123456789abcdefABCDEF",1)!=std::string::npos)return -1;
  return std::stoi(colour.substr(1),nullptr,16);
 }
 static int mapping_distance(int first,int second){
  const int red=(first>>16)-(second>>16);
  const int green=((first>>8)&255)-((second>>8)&255);
  const int blue=(first&255)-(second&255);
  const int mean_red=((first>>16)+(second>>16))/2;
  return (512+mean_red)*red*red+1024*green*green+(767-mean_red)*blue*blue;
 }
 // An unconfirmed, refused or failed start of this file, in plain words. A
 // start for another file never shows on this file's preview.
 std::string operation_notice()const {
  if(operation_.value("action","")!="start_print"||operation_.value("arguments",Json::object()).value("file","")!=file_)return "";
  const auto state=operation_.value("state","");
  if(state!="unknown"&&state!="refused"&&state!="failed")return "";
  const auto message=operation_.value("message","");
  if(!message.empty())return message;
  return state=="unknown"?"The print start was not confirmed. Check the print screen before starting again.":"The print was not started.";
 }
 // A paired printer's unresolved operation is named plainly; Start stays
 // disabled until it settles and re-enables without reopening the preview.
 std::string start_problem()const {
  if(busy()&&mode_of(data_).openace())return "Wait for the current openACE operation to finish.";
  auto reason=preview_problem();if(reason.empty())reason=unavailable("start_print");
  return reason;
 }
 // openACE preview: a plain reason for a file metadata error.
 static std::string openace_metadata_problem(const std::string&error){
  if(error=="Loading file metadata")return error;
  for(const auto*tools:{"Unsupported tool command","Invalid inspected tool"})
   if(error.compare(0,std::strlen(tools),tools)==0)return "This file uses tools the printer can't map.";
  return "This file's filament information can't be read.";
 }
 std::string preview_problem()const {
  if(preview_revision_!=data_.value("revision",""))return "Configuration changed. Review the filament mapping again.";
  auto f=find("files",file_);if(!f)return "File is unavailable.";
  const auto error=f->value("metadata_error","");
  if(!error.empty())return mode_of(data_).standalone()?error:openace_metadata_problem(error);
  if(f->value("sliced",Json::array()).empty())return "No sliced filament metadata available.";
  if(mode_of(data_).standalone())for(const auto&s:f->value("sliced",Json::array())){
   const auto id=s.value("id","");
   if(id.size()!=1||id[0]<'0'||id[0]>'3')return "Standalone: reslice using tools T0–T3.";
  }
  for(const auto&s:f->value("sliced",Json::array())) {auto id=s.value("id","");if(!selection_.contains(id)&&!s.value("tool_problem","").empty())return s.value("tool_problem","");if(!selection_.contains(id))return f->value("usage_known",true)?"Choose a source for every sliced filament.":"Usage unavailable. Choose a source for every preset.";auto r=find("routes",selection_[id]);if(!r||!eligible(*r,id))return "A selected source is no longer eligible.";}
  return "";
 }
};
}
#include "mode_policy_rules.hpp"
