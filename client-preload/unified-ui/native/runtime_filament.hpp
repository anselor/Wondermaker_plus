// SPDX-License-Identifier: GPL-3.0-or-later
// Runtime filament controllers: identity edit, stock pickers, ACE identity, units and adoption.
#pragma once
#include "runtime.hpp"
namespace wmp_ui { namespace native {
inline bool Runtime::begin_stock_edit(unsigned head,const std::string&field){
   if(stock_filament_.import_active()||filament_procedure_.active())return false;
   update_tool_view();update_stock_edit();
   solid_colour_.close();stock_picker_.close();
   auto data=*stock_snapshot();
   if(!stock_edit_receipt_.empty()){stock_filament_.message("Waiting for the previous settings save confirmation.");return false;}
   if(!stock_identity_.begin(data,"h"+std::to_string(head),field)){
    stock_filament_.message(stock_identity_.reason());return false;
   }
   stock_ace_edit_=false;stock_material_owned_=true;stock_edit_field_=field;stock_edit_head_=head;stock_filament_.message("");return true;
 }
inline void Runtime::stock_picker_cancel(){
 // ACE colour edits are drafts until Save filament. Closing a reopened
 // picker must not invalidate the earlier draft and leave Save inert.
 if(!stock_ace_edit_)stock_identity_.cancel();
 stock_picker_.retire();
}
inline bool Runtime::stock_material_pick(const std::string&material){
 return stock_identity_pick("material",material);
}
inline bool Runtime::stock_colour_pick(unsigned index){
 if(!stock_material_owned_)return false;
 const auto*colour=stock_solid_colour(index);
 if(!colour){stock_filament_.message("Textured colour profiles are not supported yet; choose a solid colour.");return true;}
 if(stock_ace_edit_){
  if(!stock_identity_.active()||stock_edit_field_!="color")return true;
  stock_filament_.ace_controls().colour_draft(stock_identity_.draft().value("id",""),colour);return true;
 }
 return stock_identity_pick("color",colour);
}
inline bool Runtime::stock_identity_pick(const std::string&field,const std::string&value){
 update_tool_view();update_stock_edit();
 if(!stock_material_owned_)return false;
 if(!stock_edit_receipt_.empty()){
  stock_identity_.cancel();stock_filament_.message("Wait for the filament settings to finish saving.");return true;
 }
 if(stock_filament_.ace_controls().adoption_unresolved()){
  stock_filament_.message("ACE registration needs confirmation before another change.");return true;
 }
 if(field!=stock_edit_field_)return true;
 if(!stock_identity_.active())return true; // Do not replace a pending receipt on a duplicate click.
 auto data=*stock_snapshot();
 if(stock_ace_edit_){
  Json raw;{std::lock_guard<std::mutex>lock(mutex_);data=status_.data().is_object()?status_.view(ui_.now_ms()):Json();raw=status_.raw();}
  if(!data.is_object())data=Json::object();
  backend_.update(raw,data.value("revision",""),data.value("fresh",false));
 }
 auto receipt=stock_identity_.choose(data,value,stock_ace_edit_?static_cast<Backend&>(backend_):static_cast<Backend&>(filament_settings_));
 {
  stock_edit_operation_={{"id",receipt.id},{"state",receipt.state},{"message",receipt.message},{"owner",data.value("owner","")},{"session",data.value("session","")},{"action","save_identity"},{"arguments",{{"draft",stock_identity_.draft()}}}};
  if(stock_ace_edit_)stock_filament_.ace_controls().colour_result(stock_identity_.draft().value("id",""),receipt.message);
 }
 stock_edit_receipt_=receipt.id;stock_filament_.message(receipt.message);
 return true;
}
// Readback of a save. Colours compare by RGB (any case) and opacity; an
// opacity between Clear and Solid read back as solid counts as saved, since
// current openACE builds keep only 00 (the editor then shows what was read).
inline bool Runtime::identity_contains(const Json&observed,const Json&requested){
 if(!observed.is_object()||!requested.is_object())return false;
 for(auto it=requested.begin();it!=requested.end();++it){
  if(!observed.contains(it.key()))return false;
  if(it.key()=="color"&&it.value().is_string()&&observed.at("color").is_string()){
   std::uint32_t want=0,seen=0;unsigned a=0,b=0;
   if(!filament_colour_parts(it.value().get<std::string>(),want,a)||!filament_colour_parts(observed.at("color").get<std::string>(),seen,b))return false;
   const unsigned asked=filament_alpha(requested),got=filament_alpha(observed);
   if(want!=seen||(asked!=got&&!(got==kFilamentSolid&&asked>kFilamentClear)))return false;
   continue;
  }
  if(observed.at(it.key())!=it.value())return false;
 }
 return true;
}
inline void Runtime::save_ace_identity(){
 update_tool_view();update_stock_edit();auto&view=stock_filament_.ace_controls();
 const auto op=app_.operation();
 if(!ace_mode_active_){reject_action("filament SAVE","ACE filament controls are not active.");return;}
 if(!stock_filament_.visible()){reject_action("filament SAVE","Filament page is not visible.");return;}
 if(!view.identity_ready()){reject_action("filament SAVE",view.identity_reason());return;}
 if(!stock_edit_receipt_.empty()){reject_action("filament SAVE","Wait for the filament settings to finish saving.");return;}
 if(view.adoption_unresolved()){reject_action("filament SAVE","Unit adoption is unresolved.");return;}
 if(op.value("state","")=="pending"||op.value("delivery_pending",false)){reject_action("filament SAVE","Printer operation is unresolved: state="+rejection_value(op.value("state","")));return;}
 Json data,raw;{std::lock_guard<std::mutex>lock(mutex_);data=status_.data().is_object()?status_.view(ui_.now_ms()):Json();raw=status_.raw();}
 if(!data.is_object()){reject_action("filament SAVE","Printer status object is unavailable.");return;}
 const auto context=view.selected_source_context();const auto source=view.selected_source();
 if(!filament_source_edit_context_matches(data,context,source)){reject_action("filament SAVE","Filament source or editing context changed since editor entry.");return;}
 if(!stock_identity_.begin_source(data,source.value("id",""),"brand")){reject_action("filament SAVE",stock_identity_.reason());return;}
 backend_.update(raw,data.value("revision",""),data.value("fresh",false));
 const bool standalone=mode_of(data).standalone();
 auto fields=view.draft_identity();
 for(auto it=fields.begin();it!=fields.end();){
  const auto&key=it.key();
  const bool common=key=="brand"||key=="material"||key=="color"||key=="nozzle_temp"||(!standalone&&key=="transparent");
  const bool appearance=standalone&&(key=="appearance"||key=="additional_colors");
  const bool recipe=standalone&&(key=="nozzle_temp_min"||key=="nozzle_temp_max"||key=="bed_temp");
  if(common||appearance||recipe)++it;else it=fields.erase(it);
 }
 const auto receipt=stock_identity_.choose_fields(data,fields,standalone?static_cast<Backend&>(filament_settings_):static_cast<Backend&>(backend_));
 // A preload page moves on after its save (runtime_preload.hpp); it is not a Load.
 const bool preload=view.preload_page().on;
 const bool load_after_save=view.loading()&&!preload;
 stock_ace_edit_=true;
 stock_edit_operation_={{"id",receipt.id},{"state",receipt.state},{"message",receipt.message},{"owner",data.value("owner","")},{"session",data.value("session","")},{"action","save_identity"},{"arguments",{{"draft",stock_identity_.draft()}}}};
 stock_edit_operation_["load_after_save"]=load_after_save;stock_edit_operation_["preload_after_save"]=preload;
 stock_edit_operation_["load_context"]={{"job",data.value("job",Json::object())},{"paused_filament",data.value("paused_filament",Json::object())}};
 stock_edit_receipt_=receipt.id;view.colour_result(source.value("id",""),receipt.message);view.identity_pending(receipt.state=="pending"||receipt.state=="unknown");stock_filament_.message(receipt.message);
}
inline void Runtime::open_solid_colour(const std::string&colour){
 if(!solid_colour_.show(surface::tab_pane(stock_filament_.page()),colour)){
  stock_identity_.cancel();reject_action("filament COLOUR","Colour picker could not be opened.");return;
 }
 stock_picker_opened(solid_colour_.modal());
}
// For the log: which fields of a source differ from the same id in data
// ("identity.color: \"#00B140\" -> \"#00b140\""), or that it is gone.
inline std::string Runtime::source_difference(const Json&data,const Json&source){
 const auto id=source.value("id","");
 for(const auto&s:data.value("sources",Json::array()))if(s.value("id","")==id){
  std::string out;
  const auto compare=[&](const Json&a,const Json&b,const std::string&prefix){
   std::set<std::string>keys;for(auto it=a.begin();it!=a.end();++it)keys.insert(it.key());for(auto it=b.begin();it!=b.end();++it)keys.insert(it.key());
   for(const auto&k:keys){
    const auto was=a.contains(k)?a.at(k):Json("<missing>"),now=b.contains(k)?b.at(k):Json("<missing>");
    if(k=="identity"&&was.is_object()&&now.is_object())continue;
    if(was!=now)out+=prefix+k+": "+was.dump()+" -> "+now.dump()+"; ";
   }
  };
  compare(source,s,"");
  if(source.value("identity",Json()).is_object()&&s.value("identity",Json()).is_object())compare(source.at("identity"),s.at("identity"),"identity.");
  return out.empty()?"No field differs.":out;
 }
 return "Source "+rejection_value(id)+" is gone.";
}
inline void Runtime::begin_ace_colour(int extra){
 update_tool_view();update_stock_edit();auto data=*stock_snapshot();
 if(stock_filament_.ace_controls().adoption_unresolved()){stock_filament_.message("ACE registration needs confirmation before another change.");return;}
 const auto source=stock_filament_.ace_controls().selected_source();const auto context=stock_filament_.ace_controls().selected_source_context();
 if(!source.is_object()){reject_action("filament COLOUR","Filament source draft is missing.");return;}
 if(!stock_filament_.visible()){reject_action("filament COLOUR","Filament page is not visible.");return;}
 if(!stock_edit_receipt_.empty()){reject_action("filament COLOUR","Wait for the filament settings to finish saving.");return;}
 for(const auto*key:{"owner","session","revision","identity_revision"})if(data.value(key,"")!=context.value(key,"")){
  // The values go to wmp-screen.log with the refusal (bounded to 512 characters).
  reject_action("filament COLOUR",std::string(key)+" changed since editor entry. entry="+rejection_value(context.value(key,""))+" now="+rejection_value(data.value(key,"")));return;
 }
 bool exact=false;for(const auto&s:data.value("sources",Json::array()))if(s==source)exact=true;
 if(!exact){reject_action("filament COLOUR","Reviewed filament source changed. "+source_difference(data,source));return;}
 if(!stock_identity_.begin_source(data,source.value("id",""),"color")){reject_action("filament COLOUR",stock_identity_.reason());return;}
 stock_picker_.close();stock_ace_edit_=true;stock_material_owned_=true;
 stock_edit_field_=extra<0?"color":"extra-color-"+std::to_string(extra);
 if(extra>=0){open_solid_colour(stock_filament_.ace_controls().additional_colour(unsigned(extra)));return;}
 auto colour=stock_filament_.ace_controls().draft_colour();if(colour.empty())colour=identity_display_text(filament_edit_identity(source),"color","");
 open_solid_colour(colour);
}
inline void Runtime::save_unit_draft(){
 update_tool_view();update_stock_edit();
 auto&view=stock_filament_.ace_controls();
 if(!ace_mode_active_){reject_action("unit SAVE","ACE controls are not active.");return;}
 if(!stock_filament_.visible()){reject_action("unit SAVE","Filament page is not visible.");return;}
 const auto operation=app_.operation();
 if(!stock_edit_receipt_.empty()){reject_action("unit SAVE","Wait for the filament settings to finish saving.");return;}
 if(view.adoption_unresolved()){reject_action("unit SAVE","Unit adoption is unresolved.");return;}
 if(operation.value("state","")=="pending"||operation.value("delivery_pending",false)){reject_action("unit SAVE","Printer operation is unresolved: state="+rejection_value(operation.value("state","")));return;}
 Json data,raw;
 {std::lock_guard<std::mutex>lock(mutex_);data=status_.data().is_object()?status_.view(ui_.now_ms()):Json();raw=status_.raw();}
 if(!data.is_object()){reject_action("unit SAVE","Printer status object is unavailable.");return;}
 if(!AceUnitPreview::idle(data)){reject_action("unit SAVE","Slot assignments can only be saved while idle.");return;}
 if(!view.unit_draft_valid(data)){reject_action("unit SAVE",view.unit_draft_reason(data));return;}
 const auto draft=view.unit_draft();
 bool assignments_changed=false;
 for(const auto&unit:data.value("units",Json::array()))if(unit.value("id","")==draft.value("id",""))assignments_changed=unit.value("assignments",Json::object())!=draft.value("assignments",Json::object());
 if(assignments_changed&&!data.value("capabilities",Json::object()).value("save_assignments",false)){view.unit_message("Slot assignment saving is unavailable.");return;}
 if(assignments_changed&&!view.reviewed_mapping().is_object()){view.unit_message("Slot assignments changed. Review the current assignments before saving.");return;}
 const std::string action=assignments_changed?"save_assignments":"save_unit";
 backend_.update(raw,data.value("revision",""),data.value("fresh",false));
 const auto receipt=backend_.submit({action,data.value("revision",""),"openace",{{"draft",draft},{"edit",view.reviewed_mapping()},{"helper_session",data.value("tool_map_session","")}}});
 view.unit_message(receipt.message);
 if(receipt.state!="pending"||receipt.id.empty())return;
 stock_ace_edit_=true;
 stock_edit_operation_={{"id",receipt.id},{"state",receipt.state},{"message",receipt.message},{"owner","openace"},{"session",data.value("session","")},{"action",action},{"arguments",{{"draft",draft}}}};
 if(assignments_changed){
  stock_edit_operation_["arguments"]["mapping"]=backend_.mapping_request();
  stock_edit_operation_["readback_deadline"]=ui_.now_ms()+10000;
  view.unit_assignment_result(draft,receipt.message,"pending");
 }
 stock_edit_receipt_=receipt.id;
}
inline void Runtime::remove_unit_draft(){
 update_tool_view();update_stock_edit();auto&view=stock_filament_.ace_controls();
 const auto data_view=stock_snapshot();const auto&data=*data_view;const auto draft=view.unit_draft();
 if(!data.value("fresh",false)||!ace_mode_active_||!stock_filament_.visible()||!stock_edit_receipt_.empty()||machine_busy(data)||view.adoption_unresolved()||filament_procedure_.active()||!AceUnitPreview::idle(data)||!data.value("capabilities",Json::object()).value("remove_unit",false))return;
 const auto unit=draft.value("id","");
 if(unit.empty())return;
 Json raw;{std::lock_guard<std::mutex>lock(mutex_);raw=status_.raw();}
 backend_.update(raw,data.value("revision",""),data.value("fresh",false));
 const auto receipt=backend_.submit({"remove_unit",data.value("revision",""),"openace",{{"unit",unit}}});
 stock_filament_.message(receipt.message);
 if(receipt.state!="pending"||receipt.id.empty())return;
 stock_ace_edit_=true;stock_edit_receipt_=receipt.id;
 stock_edit_operation_={{"id",receipt.id},{"state",receipt.state},{"owner","openace"},{"session",data.value("session","")},{"action","remove_unit"},{"arguments",{{"draft",draft},{"unit",unit}}}};
}
inline void Runtime::refresh_unit_map(){
 update_tool_view();update_stock_edit();const auto data_view=stock_snapshot();const auto&data=*data_view;
 if(!ace_mode_active_||!stock_filament_.visible()||!data.value("fresh",false)||!mode_of(data).openace()||!stock_edit_receipt_.empty()||machine_busy(data))return;
 const auto record=data.value("tool_map_operation",Json::object());
 if(record.value("state","")!="unknown"||!record.value("readback_allowed",false))return;
 Json raw;{std::lock_guard<std::mutex>lock(mutex_);raw=status_.raw();}
 backend_.update(raw,data.value("revision",""),true);
 const auto receipt=backend_.submit({"refresh_assignments",data.value("revision",""),"openace",{{"record",record}}});
 stock_filament_.message(receipt.message);if(receipt.state!="pending"||receipt.id.empty())return;
 stock_ace_edit_=true;stock_edit_receipt_=receipt.id;
 stock_edit_operation_={{"id",receipt.id},{"state",receipt.state},{"owner","openace"},{"session",data.value("session","")},{"action","save_assignments"},{"arguments",{{"draft",Json::object()},{"mapping",backend_.mapping_request()}}}};
 stock_edit_operation_["readback_deadline"]=ui_.now_ms()+10000;
}
inline void Runtime::begin_unit_rename(){
 update_tool_view();update_stock_edit();const auto captured_view=stock_snapshot();const auto&captured=*captured_view;
 const auto draft=stock_filament_.ace_controls().unit_draft();const auto operation=app_.operation();
 if(!ace_mode_active_){reject_action("unit RENAME","ACE controls are not active.");return;}
 if(!stock_filament_.visible()){reject_action("unit RENAME","Filament page is not visible.");return;}
 if(!draft.is_object()){reject_action("unit RENAME","Unit draft is missing.");return;}
 if(!captured.value("fresh",false)){reject_action("unit RENAME","Printer status is not fresh.");return;}
 if(!mode_of(captured).openace()){reject_action("unit RENAME","openACE ownership required; current="+rejection_value(captured.value("owner","")));return;}
 if(!AceUnitPreview::idle(captured)){reject_action("unit RENAME","Job must be idle or complete; current="+rejection_value(captured.value("job",Json::object()).value("state","")));return;}
 if(!stock_edit_receipt_.empty()){reject_action("unit RENAME","Wait for the filament settings to finish saving.");return;}
 if(stock_filament_.ace_controls().adoption_unresolved()){reject_action("unit RENAME","Unit adoption is unresolved.");return;}
 if(operation.value("state","")=="pending"||operation.value("delivery_pending",false)){reject_action("unit RENAME","Printer operation is unresolved: state="+rejection_value(operation.value("state","")));return;}
 if(!text_keyboard_.open(stock_filament_.page(),draft.value("name",""),[this,draft](const std::string&name){
  const auto now_view=stock_snapshot();const auto&now=*now_view;
  auto&view=stock_filament_.ace_controls();
  if(!ace_mode_active_){reject_action("unit RENAME confirm","ACE controls are not active.");return false;}
 if(!stock_filament_.visible()){reject_action("unit RENAME confirm","Filament page is not visible.");return false;}
 if(!now.value("fresh",false)){reject_action("unit RENAME confirm","Printer status is not fresh.");return false;}
 if(!AceUnitPreview::idle(now)){reject_action("unit RENAME confirm","Job must be idle or complete; current="+rejection_value(now.value("job",Json::object()).value("state","")));return false;}
 if(view.unit_draft()!=draft){reject_action("unit RENAME confirm","Unit draft changed since keyboard entry.");return false;}
  if(!view.rename_draft(name)){
   if(!view.unit_draft_valid(now))return reject_action("unit RENAME confirm",view.unit_draft_reason(now));
   if(name.size()>64||(!name.empty()&&name.find_first_not_of(' ')==std::string::npos))return reject_action("unit RENAME confirm","Enter a description up to 64 bytes, or clear the field to remove it.");
   return reject_action("unit RENAME confirm","Unit name contains a control character.");
  }
  return true;
 }))stock_filament_.message("The stock text keyboard could not be opened.");
}
inline void Runtime::begin_adoption_name(){
 const auto&draft=stock_filament_.ace_controls().adoption_draft();
 const auto data_view=stock_snapshot();const auto&data=*data_view;
 if(!ace_mode_active_||!stock_filament_.visible()||!draft.atomic()||!draft.can_confirm(data))return;
 const auto candidate=draft.atomic_candidate(), context=draft.context();
 if(!text_keyboard_.open(stock_filament_.page(),draft.settings().value("name",""),[this,candidate,context](const std::string&name){
  auto&view=stock_filament_.ace_controls();
  const auto&current=view.adoption_draft();
  return ace_mode_active_&&stock_filament_.visible()&&current.atomic_candidate()==candidate&&
   current.context()==context&&current.can_confirm(*stock_snapshot())&&view.adoption_name(name);
 }))stock_filament_.message("The stock text keyboard could not be opened.");
}
inline std::pair<Receipt,Json> Runtime::submit_configured_adoption(const AceAdoption&draft){
 Json data,raw;
 {std::lock_guard<std::mutex>lock(mutex_);data=status_.data().is_object()?status_.view(ui_.now_ms()):Json();raw=status_.raw();}
 if(!ace_mode_active_||!stock_filament_.visible()||!data.is_object()||!draft.atomic()||!draft.can_confirm(data))
  return {{"","refused","Adoption review changed. Reopen the discovered unit."},Json()};
 const auto operation=app_.operation();
 if(machine_busy(*stock_snapshot())||!stock_edit_receipt_.empty()||
    (operation.is_object()&&(operation.value("state","")=="pending"||operation.value("delivery_pending",false))))
  return {{"","refused","Wait for the current action to finish."},Json()};
 backend_.update(raw,data.value("revision",""),true);
 const auto receipt=backend_.submit({"adopt_atomic",data.value("revision",""),"openace",
  {{"candidate",draft.atomic_candidate()},{"settings",draft.settings()},{"helper_session",data.at("print_helper_session")}}});
 return {receipt,receipt.id.empty()?Json():backend_.mapping_request()};
}
inline Receipt Runtime::submit_adoption(const Json&candidate,const Json&context){
 Json data,raw;
 {std::lock_guard<std::mutex>lock(mutex_);data=status_.data().is_object()?status_.view(ui_.now_ms()):Json();raw=status_.raw();}
 if(!data.is_object())return {"","refused","Printer status is unavailable."};
 if(!stock_edit_receipt_.empty()||machine_busy(data))return {"","refused",!stock_edit_receipt_.empty()?"Wait for the filament settings to finish saving.":"Wait for the current operation to finish."};
 const auto old=app_.operation();if(old.is_object()&&(old.value("state","")=="pending"||old.value("delivery_pending",false)))return {"","refused","Operation requires reconciliation: state="+rejection_value(old.value("state",""))+"."};
 for(const auto*key:{"owner","session","revision"})if(data.value(key,"").empty()||data.value(key,"")!=context.value(key,""))return {"","refused","Adoption context "+std::string(key)+" is missing or changed."};
 if(data.value("openace_editor_revision",Json())!=context.value("openace_editor_revision",Json()))return {"","refused","Editor data changed; reopen the review."};
 const auto action=candidate.value("action",std::string("adopt"));
 if(action!="adopt")return {"","refused","Unsupported unit action."};
 if(!data.value("fresh",false)||!mode_of(data).openace()||!AceUnitPreview::idle(data)||!data.value("capabilities",Json::object()).value(action,false))return {"","refused","Unit setup requires fresh idle openACE status and backend support."};
 bool observed=false;
 for(const auto&c:data.value("candidates",Json::array()))if(c==candidate)observed=true;
 if(!observed)return {"","refused","This discovery changed; reopen adoption."};
 backend_.update(raw,data.value("revision",""),true);
 return backend_.submit({action,data.value("revision",""),"openace",candidate});
}
inline bool Runtime::stock_edit_stale(){
 const auto now=ui_.now_ms();
 if(stock_edit_stale_receipt_!=stock_edit_receipt_){stock_edit_stale_receipt_=stock_edit_receipt_;stock_edit_stale_since_=now;}
 return now-stock_edit_stale_since_>=stock_edit_stale_ms_;
}
inline void Runtime::abandon_stock_edit(const std::string&message){
 // Keep the outcome unknown, cancel any deferred Load, and require a new
 // review instead of blocking maintenance or polling forever.
 stock_edit_operation_["state"]="unknown";stock_edit_operation_["message"]=message;
 stock_edit_operation_["load_after_save"]=false;stock_edit_operation_["preload_after_save"]=false;
 stock_edit_receipt_.clear();stock_ace_edit_=false;
 stock_identity_.cancel();stock_picker_.close();text_keyboard_.close();
 stock_filament_.ace_controls().identity_pending(false);
 stock_filament_.ace_controls().discard_drafts();stock_filament_.message(message);
}
inline void Runtime::update_stock_edit(const Json&snapshot){
 if(!snapshot.value("fresh",false))return;
 // Copy the status only while a receipt is tracked: this runs every GUI
 // step while a result is awaited.
 const bool reconcile=stock_ace_edit_&&!stock_edit_receipt_.empty();
 Json reconciled;
 if(reconcile){reconciled=snapshot;reconcile_operation(reconciled,channel_.latest(),stock_edit_operation_);}
 const auto&data=reconcile?reconciled:snapshot;
 // A settings receipt belongs to one backend session. After a restart or
 // ownership change it cannot authorize readback or a deferred Load, and must
 // not keep unrelated maintenance blocked forever. Preserve the unknown
 // outcome, but discard the old draft and require an explicit new edit.
 const auto owner=data.value("owner","");const auto session=data.value("session","");
 if(stock_ace_edit_&&!stock_edit_receipt_.empty()&&stock_edit_operation_.value("id","")==stock_edit_receipt_
    &&(owner=="standalone"||owner=="openace")&&!session.empty()
    &&!stock_edit_operation_.value("session","").empty()
    &&(owner!=stock_edit_operation_.value("owner","")||session!=stock_edit_operation_.value("session",""))){
  const std::string message="The printer restarted. Check the filament settings and save again if needed.";
  stock_edit_operation_["state"]="unknown";stock_edit_operation_["message"]=message;
  stock_edit_operation_["load_after_save"]=false;
  stock_edit_receipt_.clear();stock_ace_edit_=false;
  stock_identity_.cancel();stock_picker_.close();text_keyboard_.close();
  stock_filament_.ace_controls().identity_pending(false);
  stock_filament_.ace_controls().discard_drafts();stock_filament_.message(message);
 }
 if(mode_of(data).standalone()){
  std::array<std::string,4> materials;
  std::array<std::string,4> brands;std::vector<std::string>brand_catalogue=data.value("brands",Json::array()).get<std::vector<std::string>>();
  std::array<const char*,4> colours{{nullptr,nullptr,nullptr,nullptr}};
  std::array<std::uint32_t,4> tints{{0,0,0,0}};
  for(const auto&source:data.value("sources",Json::array())){
   auto head=source.value("head","");
   if(external_source(source)&&head.size()==2&&head[0]=='h'&&head[1]>='0'&&head[1]<='3'){
    materials[head[1]-'0']=source.value("identity",Json::object()).value("material","");
    brands[head[1]-'0']=identity_display_text(source.value("identity",Json::object()),"brand","Generic");
    brand_catalogue.push_back(brands[head[1]-'0']);
#if defined(__aarch64__)
    auto colour=identity_display_text(source.value("identity",Json::object()),"color","");
    int index=stock_colour_index(colour);
    if(index<0&&stock_rgb(colour,tints[head[1]-'0']))index=0;
    if(index>=0)colours[head[1]-'0']=reinterpret_cast<const std::string*>(0x38626e8)[index].c_str();
#endif
   }
  }
  stock_filament_.material_labels(materials);
  stock_filament_.brands(brands,brand_catalogue);
  stock_filament_.colour_sources(colours);
  stock_filament_.colour_tints(tints);
 }
 if(stock_edit_receipt_.empty())return;
 const auto receipts=data.find("receipts");
 if(receipts==data.end()||!receipts->is_object()||!receipts->contains(stock_edit_receipt_)){
  // A result that never shows up (restart, newer request) stops tracking
  // once nothing is running, as tool receipts do.
  if(!machine_busy(data)&&stock_edit_stale())
   abandon_stock_edit("The filament settings were not confirmed. Check them and save again if needed.");
  return;
 }
 const auto&r=receipts->at(stock_edit_receipt_);auto state=r.value("state","");
 if(stock_ace_edit_){
  const auto&draft=stock_edit_operation_.at("arguments").at("draft");
  if(stock_edit_operation_.value("action","")=="remove_unit"){
   stock_filament_.message(r.value("message","Waiting for removal result."));stock_edit_operation_["state"]=state;
   if(state=="complete"||state=="refused"||state=="unknown"){
    stock_filament_.ace_controls().unit_saved(draft);stock_edit_receipt_.clear();
   }
   return;
  }
  if(stock_edit_operation_.value("action","")=="save_assignments"){
   stock_filament_.ace_controls().unit_assignment_result(
    draft,r.value("message","Waiting for mapping result."),state);
   stock_edit_operation_["state"]=state;
   if(state=="complete"||state=="refused"||state=="unknown"){
    stock_edit_receipt_.clear();
   }
   return;
  }
  if(data.value("owner","")!=stock_edit_operation_.value("owner","")||data.value("session","")!=stock_edit_operation_.value("session",""))state="unknown";
  if(stock_edit_operation_.value("action","")=="save_unit"){
   if(state=="complete"){
    bool matched=false;
    for(const auto&unit:data.value("units",Json::array()))if(unit.value("id","")==draft.value("id","")&&unit.value("name","")==draft.value("name","")&&unit.value("assignments",Json::object())==draft.value("assignments",Json::object()))matched=true;
    if(!matched)return; // Delivery is not configuration readback.
    stock_filament_.ace_controls().unit_saved(draft);
   }else if(state=="refused"||state=="failed"||state=="unknown")stock_filament_.ace_controls().unit_message(r.value("message","Waiting for unit readback."));
   stock_edit_operation_["state"]=state;
   // An unconfirmed rename does not hold the editor; SAVE can send it again.
   if(state=="complete"||state=="refused"||state=="failed"||state=="unknown")stock_edit_receipt_.clear();
   return;
  }
  if(state=="complete"){
   // Compare with the identity as written: Standard and Translucent drop
   // additional_colors, so the published profile has no such key.
   Json matched;auto written=draft.value("identity",Json::object());filament_write_identity(written);
   for(const auto&source:data.value("sources",Json::array()))if(source.value("id","")==draft.value("id","")&&identity_contains(filament_edit_identity(source),written)&&source.value("head","")==draft.value("head","")&&source.value("unit","")==draft.value("unit","")&&source.value("slot",-1)==draft.value("slot",-1))matched=source;
   // A Load's form step continues once the save is accepted, even when the
   // published identity is normalised differently from the draft; a plain
   // edit waits for its readback.
   if(!matched.is_object()&&(stock_edit_operation_.value("load_after_save",false)||stock_edit_operation_.value("preload_after_save",false)))
    for(const auto&source:data.value("sources",Json::array()))if(source.value("id","")==draft.value("id",""))matched=source;
   if(!matched.is_object()){
    // Delivered, but the published profile never matched the draft (for
    // example a value normalised differently). Stop waiting after a bound.
    if(stock_edit_stale())
     abandon_stock_edit("The filament settings were saved but read back differently. Check them.");
    return;
   }
   stock_filament_.ace_controls().identity_pending(false);
   stock_filament_.ace_controls().colour_saved(data,matched);
   if(stock_edit_operation_.value("preload_after_save",false)){stock_edit_operation_["preload_after_save"]=false;preload_saved_=stock_edit_receipt_;}
   if(stock_edit_operation_.value("load_after_save",false)){
    stock_edit_operation_["load_after_save"]=false;stock_edit_receipt_.clear();
    stock_filament_.ace_controls().discard_drafts();
    // The form is a step of the Load: NEXT leads to the centred confirm,
    // which reads live status for any physical reason to wait.
    filament_procedure_.open(stock_filament_.content(),data,matched.value("head",""),"load",false,matched.value("id",""));
    stock_filament_.interaction_blocked(filament_procedure_.active());
   }
  }else{
   stock_filament_.ace_controls().colour_result(draft.value("id",""),r.value("message","Waiting for filament settings readback."));
   stock_filament_.ace_controls().identity_pending(state=="pending"||state=="unknown");
  }
  stock_edit_operation_["state"]=state;
  if(state=="unknown"&&owner=="standalone"&&stock_edit_operation_.value("action","")=="save_identity"){
   // Metadata readback can end without confirmation even when no physical
   // operation was dispatched. Keep the outcome unknown, cancel any deferred
   // Load, and require a new review instead of blocking all maintenance.
   abandon_stock_edit("The filament settings were not confirmed. Check them and save again if needed.");
   return;
  }
  if(state=="unknown")return; // An uncertain save must not be silently repeated.
 }
 if(!tool_mode_active_)stock_filament_.message(r.value("message","Waiting for filament settings confirmation."));
 if(state=="complete"||state=="refused"||state=="failed"||state=="unknown")stock_edit_receipt_.clear();
}
}}
