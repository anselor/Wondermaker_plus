// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Part of StockAceFilaments (stock_ace_filaments.hpp): control actions and LVGL event dispatch.
#include "stock_ace_filaments.hpp"
namespace wmp_ui { namespace native {
inline void StockAceFilaments::activate(const std::string&id){
  if(blocked_)return;
  if(id=="dryer-close"){dryer_unit_.clear();pending_scroll_=overview_scroll_;layout_.clear();return;}
  if(id.compare(0,6,"dryer:")==0){
   if(!mode_of(snapshot_).openace())return;
   for(const auto&unit:snapshot_.value("units",Json::array()))if(unit.value("id","")==id.substr(6)){dryer_unit_=id.substr(6);dryer_material_.clear();dryer_choose_profile_=false;dryer_temperature_=dryer_minutes_=0;overview_scroll_=fn<int(*)(void*)>(lv_obj_get_scroll_y)(pane_);pending_scroll_=0;layout_.clear();return;}
   return;
  }
  if(id=="dryer-start"){
   if(dryer_start_ready()){
    const auto data=dryer_status(dryer_unit_);
    if(data.contains("policy")){
     const auto profile=dryer_profile(data,dryer_material_);
     dryer_policy_submit(dryer_unit_,profile.at("material").get<std::string>(),dryer_duration(profile));
    }else dryer_submit(dryer_unit_,true,dryer_temperature_,dryer_minutes_);
   }
   layout_.clear();return;
  }
  if(id=="dryer-choose-profile"){dryer_choose_profile_=!dryer_choose_profile_;layout_.clear();return;}
  if(id.compare(0,14,"dryer-profile:")==0){
   const auto data=dryer_status(dryer_unit_);const auto material=id.substr(14);
   if(dryer_start_applicable()&&!dryer_profile(data,material).is_null()){
    dryer_material_=material;dryer_choose_profile_=false;layout_.clear();
   }
   return;
  }
  if(id=="dryer-stop"){if(dryer_stop_applicable())dryer_submit(dryer_unit_,false,0,0);layout_.clear();return;}
  if(id=="dryer-target"||id=="dryer-duration"){
   if(!dryer_available()||!dryer_input)return;
   const bool temperature=id=="dryer-target";const auto unit=dryer_unit_;
   const auto data=dryer_status(unit);const auto profile=dryer_profile(data,dryer_material_);
   if(data.contains("policy")&&(temperature||profile.is_null()))return;
   dryer_input(temperature,temperature?dryer_temperature_:(profile.is_null()?dryer_minutes_:dryer_duration(profile))/60,[this,unit,temperature](int value){
    if(unit!=dryer_unit_||!dryer_available())return false;
    const auto limits=dryer_status(unit).value("limits",Json::object());
    if(temperature?(value<limits.value("minimum_c",1)||value>limits.value("maximum_c",0)):(value<1||value>limits.value("maximum_minutes",0)/60))return false;
    (temperature?dryer_temperature_:dryer_minutes_)=temperature?value:value*60;layout_.clear();return true;
   });return;
  }
  if(id=="menu-close"){if(valid(slot_menu_object_))fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(slot_menu_object_,1);slot_menu_.clear();layout_.clear();return;}
  if(id.compare(0,5,"menu:")==0){
   for(const auto&source:snapshot_.value("sources",Json::array()))if(source.value("id","")==id.substr(5)){
    if(valid(slot_menu_object_))fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(slot_menu_object_,1);
    slot_menu_=id.substr(5);
    reveal_group_=ace_source(source)?"unit:"+source.value("unit",""):
     external_source(source)?"external":"";
    layout_.clear();const auto head=source.value("head","");
    if(head.size()==2&&head[0]=='h'&&head[1]>='0'&&head[1]<='3'&&focus_head)focus_head(unsigned(head[1]-'0'));
    return;
   }return;
  }
  if(id.compare(0,12,"load-source:")==0||id.compare(0,14,"unload-source:")==0){
   const bool unloading=id.compare(0,14,"unload-source:")==0;
   const auto source_id=id.substr(unloading?14:12);
   bool direct_load=false;
   if(slot_menu_.empty()&&fresh_){
    // The external card's own Load (empty head) or Unload (HEAD-LOADED:
    // loaded from that source with an unknown identity).
    unsigned sources=0,matches=0;
    for(const auto&s:snapshot_.value("sources",Json::array()))if(s.value("id","")==source_id){
     ++sources;
     if(external_source(s)&&(unloading||s.value("available",false)))
      for(const auto&h:snapshot_.value("heads",Json::array()))if(h.value("id","")==s.value("head","")){
       const auto loaded=h.value("loaded",Json::object());
       if(unloading?loaded.value("state","")=="loaded"&&loaded.value("source","")==source_id&&loaded.value("identity",Json::object()).empty()
                   :loaded.value("state","")=="empty")++matches;
      }
    }
    direct_load=sources==1&&matches==1;
   }
   if(source_id!=slot_menu_&&!direct_load)return;
   slot_menu_.clear();layout_.clear();if(action)action(id);return;
  }
  if(id=="source-back"){if(brand_picker_){brand_picker_=false;pending_scroll_=0;layout_.clear();return;}loading_=false;if(material_preview_){material_preview_=false;pending_scroll_=0;layout_.clear();return;}const int origin=source_origin_head_;source_origin_head_=-1;source_editor_=Json();source_context_=Json();profile_draft_=Json();source_temperature_=-1;++temperature_generation_;profile_name_.clear();source_colour_.clear();source_brand_.clear();source_material_.clear();source_appearance_.clear();source_palette_=Json();source_notice_.clear();pending_scroll_=overview_scroll_;layout_.clear();if(origin>=0&&fresh_&&action)action("toolhead:"+std::to_string(origin));return;}
  if(id.compare(0,5,"edit:")==0){
   const auto source_id=id.substr(5);Json selected;
   for(const auto&s:snapshot_.value("sources",Json::array()))if(s.value("id","")==source_id){if(selected.is_object())return;selected=s;}
   if(!selected.is_object())return;
   loading_=false;brand_picker_=false;slot_menu_.clear();material_preview_=false;source_editor_=selected;source_context_=snapshot_;profile_draft_=Json();source_temperature_=-1;++temperature_generation_;profile_name_.clear();source_colour_.clear();source_brand_.clear();source_material_.clear();source_appearance_.clear();source_palette_=Json();source_notice_.clear();overview_scroll_=fn<int(*)(void*)>(lv_obj_get_scroll_y)(pane_);pending_scroll_=0;layout_.clear();return;
  }
  if(id=="material-preview-choice")return; // Disabled even for queued/programmatic clicks.
  if(id.compare(0,7,"source-")==0&&!source_editor_valid())return;
  if(id=="source-temperature"){
   if(identity_busy_||!mode_of(snapshot_).openace()||!snapshot_.value("capabilities",Json::object()).value("save_identity",false)||!filament_temperature_input)return;
   const auto source=source_editor_,context=source_context_,draft=draft_identity();
   const auto generation=generation_,temperature_generation=temperature_generation_;
   const int minimum=std::max(1,int(std::ceil(draft.value("nozzle_temp_min",0.0))));
   const double configured_maximum=draft.value("nozzle_temp_max",0.0);
   const int maximum=configured_maximum>0?std::min(350,int(std::floor(configured_maximum))):350;
   const int initial=int(draft.value("nozzle_temp",double(filament_default_temperature(draft.value("material","")))));
   filament_temperature_input(initial,"Filament load temp ("+std::to_string(minimum)+"-"+std::to_string(maximum)+" C)",[this,source,context,draft,generation,temperature_generation](int value){
    if(temperature_generation_!=temperature_generation||generation_!=generation||blocked_||identity_busy_||!source_editor_valid()||source_editor_!=source||source_context_!=context||draft_identity()!=draft||!snapshot_.value("capabilities",Json::object()).value("save_identity",false))return false;
    const double minimum=draft.value("nozzle_temp_min",0.0),maximum=draft.value("nozzle_temp_max",0.0);
    if(value<1||value>350||(minimum>0&&value<minimum)||(maximum>0&&value>maximum))return false;
    ++temperature_generation_;source_temperature_=value;colour_save_ready_=true;source_notice_="Unsaved changes";layout_.clear();return true;
   });return;
  }
  if(id=="source-brand"){
   if(identity_busy_)return;
   std::vector<std::string> catalogue;
   for(const auto&name:snapshot_.value("brands",Json::array()))if(name.is_string())catalogue.push_back(name.get<std::string>());
   for(const auto&source:snapshot_.value("sources",Json::array()))catalogue.push_back(identity_display_text(source.value("identity",Json::object()),"brand",""));
   brand_options_=brand_choices(catalogue,identity_display_text(draft_identity(),"brand","Generic"));
   const auto selected=std::find(brand_options_.begin(),brand_options_.end(),identity_display_text(draft_identity(),"brand","Generic"));
   brand_picker_=true;brand_page_=selected==brand_options_.end()?0:unsigned(selected-brand_options_.begin())/brands_per_page();
   pending_scroll_=0;layout_.clear();return;
  }
  if(id=="source-brand-next"||id=="source-brand-prev"){
   if(!brand_picker_)return;
   if(id=="source-brand-next"&&(brand_page_+1)*brands_per_page()<brand_options_.size())++brand_page_;
   if(id=="source-brand-prev"&&brand_page_>0)--brand_page_;
   pending_scroll_=0;layout_.clear();return;
  }
  if(id.compare(0,20,"source-brand-choice:")==0){
   if(!brand_picker_||identity_busy_)return;
   const auto name=id.substr(20);const auto begin=brand_options_.begin()+brand_page_*brands_per_page();
   const auto end=begin+std::min(std::size_t(brands_per_page()),std::size_t(brand_options_.end()-begin));
   if(std::find(begin,end,name)==end)return;
   source_brand_=name;colour_save_ready_=true;source_notice_="Unsaved changes";
   brand_picker_=false;pending_scroll_=0;layout_.clear();return;
  }
  if(id=="source-material")return; // Unsupported, including synthetic clicks.
  if(id=="adopt-cancel"){
   adoption_visible_=false;quick_assign_=false;if(!adoption_.pending())adoption_.clear();
   pending_scroll_=overview_scroll_;layout_.clear();return;
  }
  if(id=="adopt-status"){
   if(!mode_of(snapshot_).openace())return;
   if(adoption_.active()){adoption_visible_=true;overview_scroll_=fn<int(*)(void*)>(lv_obj_get_scroll_y)(pane_);pending_scroll_=0;layout_.clear();}return;
  }
  if(id.compare(0,6,"adopt:")==0){
   if(adoption_.pending())return;
   if(adoption_.begin(snapshot_,id.substr(6))){adoption_visible_=true;overview_scroll_=fn<int(*)(void*)>(lv_obj_get_scroll_y)(pane_);pending_scroll_=0;layout_.clear();}return;
  }
  if(id=="adopt-review"){
   if(!adopted_unit_available())return;
   if(unit_preview_.begin(snapshot_,adoption_.candidate().value("logical_name",""))){
    unit_notice_.clear();
    adoption_visible_=false;quick_assign_=false;remove_confirmation_.close();pending_scroll_=0;layout_.clear();
   }
   return;
  }
  if(id=="adopt-distribute"){
   if(!adoption_visible_||!adoption_.atomic()||!adoption_.can_confirm(snapshot_))return;
   const auto heads=adoption_heads();
   const auto count=adoption_.settings().at("slots").size();
   if(heads.size()<count)return;
   for(unsigned i=0;i<count;++i)adoption_.assign_head(snapshot_,i,heads[i]);
   layout_.clear();return;
  }
  if(id=="adopt-confirm"){
   if(!adoption_.can_confirm(snapshot_))return;
   if(adoption_.atomic()){
    if(!adopt_configured)return;
    const auto result=adopt_configured(adoption_);
    adoption_.confirmed_atomic(result.first,result.second);layout_.clear();return;
   }
   if(!adopt)return;
   adoption_.confirmed(adopt(adoption_.candidate(),adoption_.context()));layout_.clear();return;
  }
  if(id=="unit-back"){unit_preview_.clear();unit_notice_.clear();remove_confirmation_.close();quick_assign_=false;pending_scroll_=overview_scroll_;layout_.clear();return;}
  if(id=="slot-cancel"){quick_assign_=false;unit_preview_.cancel_slot();pending_scroll_=detail_scroll_;layout_.clear();return;}
  if(id.compare(0,12,"unit-remove:")==0){
   if(!fresh_||!AceUnitPreview::idle(snapshot_)||!snapshot_.value("capabilities",Json::object()).value("remove_unit",false))return;
   const int scroll=fn<int(*)(void*)>(lv_obj_get_scroll_y)(pane_);
   if(!unit_preview_.begin(snapshot_,id.substr(12)))return;
   overview_scroll_=scroll;unit_notice_.clear();quick_assign_=false;pending_scroll_=0;layout_.clear();
   confirm_unit_removal(true);return;
  }
  if(id.compare(0,5,"unit:")==0){unit_notice_.clear();if(unit_preview_.begin(snapshot_,id.substr(5))){quick_assign_=false;overview_scroll_=fn<int(*)(void*)>(lv_obj_get_scroll_y)(pane_);pending_scroll_=0;layout_.clear();}return;}
  if(unit_preview_.active()){
   if(id=="unit-refresh"){
    if(unit_save_pending_||!unit_preview_.can_refresh(snapshot_)||!AceUnitPreview::idle(snapshot_))return;
    const auto unit=unit_preview_.unit().value("id","");
    if(unit_preview_.begin(snapshot_,unit)){
     unit_notice_.clear();quick_assign_=false;pending_scroll_=0;layout_.clear();
    }
    return;
   }
   if(!unit_preview_.valid(snapshot_))return;
   if(id=="unit-save"&&(!AceUnitPreview::idle(snapshot_)||(unit_preview_.assignments()!=unit_preview_.unit().value("assignments",Json::object())&&(!snapshot_.value("capabilities",Json::object()).value("save_assignments",false)||!mapping_review_.is_object()))))return;
   if(id.compare(0,5,"slot:")==0){detail_scroll_=fn<int(*)(void*)>(lv_obj_get_scroll_y)(pane_);pending_scroll_=0;unit_preview_.select_slot(id.substr(5));layout_.clear();return;}
   if(id.compare(0,7,"assign:")==0){if(unit_preview_.assign(snapshot_,id.substr(7)))unit_notice_.clear();pending_scroll_=detail_scroll_;layout_.clear();return;}
   if(id=="all-to"){detail_scroll_=fn<int(*)(void*)>(lv_obj_get_scroll_y)(pane_);pending_scroll_=0;quick_assign_=true;layout_.clear();return;}
   if(id.compare(0,9,"all-head:")==0){if(quick_assign_&&unit_preview_.all_to(snapshot_,id.substr(9))){unit_notice_.clear();quick_assign_=false;pending_scroll_=detail_scroll_;layout_.clear();}return;}
   if(id=="distribute"){if(unit_preview_.distribute(snapshot_))unit_notice_.clear();layout_.clear();return;}
   if(id=="unit-remove"){
    if(!fresh_||!AceUnitPreview::idle(snapshot_)||!snapshot_.value("capabilities",Json::object()).value("remove_unit",false))return;
    confirm_unit_removal(false);
    return;
   }
  }
  if(id=="remove-extra-colour"){
   auto palette=draft_identity().value("additional_colors",Json::array());
   if(source_editor_valid()&&palette_supported()&&palette.size()>1){
    palette.erase(palette.end()-1);source_palette_=std::move(palette);colour_save_ready_=true;source_notice_="Unsaved changes";layout_.clear();
   }
   return;
  }
  if(action)action(id);
 }
inline void StockAceFilaments::style_list(void*object){
  auto*list=fn<void*(*)(void*)>(lv_dropdown_get_list)(object);if(!list)return;
  fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(list,reinterpret_cast<void*>(MyriadPro_Regular_16),0);
  for(unsigned part:{0U,0x40000U,0x40001U,0x40020U,0x40021U}){
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(list,lv::theme::text,part);
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(list,part?0xffbf4900U:lv::theme::panel,part);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(list,255,part);
  }
 }
inline std::string StockAceFilaments::interaction_context(const std::string&action)const{
  Json context={{"owner",snapshot_.value("owner","")},{"session",snapshot_.value("session","")},
   {"revision",snapshot_.value("revision","")},{"identity_revision",snapshot_.value("identity_revision","")}};
  if(action=="dryer-start"){
   const auto dryer=dryer_status(dryer_unit_);
   const auto profile=dryer_profile(dryer,dryer_material_);
   context["unit"]=dryer_unit_;
   context["dryer_session"]=snapshot_.value("dryer_session",Json());
   context["device_session"]=dryer.value("session",Json());
   context["profile"]=profile;
   context["duration"]=profile.is_null()?dryer_minutes_:dryer_duration(profile);
   context["target"]=dryer_temperature_;
  }
  return context.dump();
 }
inline void StockAceFilaments::event(void*e)noexcept{try{
  auto*b=static_cast<Binding*>(fn<void*(*)(void*)>(lv_event_get_user_data)(e));if(!b)return;auto*o=b->owner;
  const int code=fn<int(*)(void*)>(lv_event_get_code)(e);
  if(code==33){if(o->slot_menu_object_==b->object)o->slot_menu_object_=nullptr;if(o->choice_armed_==b->object)o->choice_armed_=nullptr;if(o->pane_==b->object){o->pane_=nullptr;o->layout_.clear();}for(auto it=o->bindings_.begin();it!=o->bindings_.end();++it)if(&*it==b){o->bindings_.erase(it);break;}return;}
  if(code==7&&fn<void*(*)(void*)>(lv_event_get_target)(e)!=b->object)return;
  if(code==0){b->pressed=true;b->pressed_action=b->action;b->pressed_context=o->interaction_context(b->action);}
  if(code==7&&b->pressed){
   b->pressed=false;
   const bool same_slot_review=b->action=="unit-save"&&o->mapping_review_.contains("slots")&&o->unit_preview_.valid(o->snapshot_);
   if(b->pressed_action!=b->action||(!same_slot_review&&b->pressed_context!=o->interaction_context(b->action)))return;
  }
  if((b->action=="adopt-all-slots"||b->action.compare(0,11,"adopt-slot:")==0)&&(code==31||code==28)){
   if(b->generation!=o->generation_||!valid(o->pane_)||!o->adoption_visible_||o->blocked_||!o->adoption_.can_confirm(o->snapshot_))return;
   if(!lv::shown_chain(o->pane_,false))return;
   if(code==31){o->choice_armed_=b->object;style_list(b->object);return;}
   if(o->choice_armed_!=b->object)return;
   o->choice_armed_=nullptr;
   const auto selected=fn<unsigned(*)(void*)>(lv_dropdown_get_selected)(b->object);
   const auto heads=o->adoption_heads();
   if(b->action=="adopt-all-slots"){
    if(selected>0&&selected<=heads.size()){
     for(unsigned i=0;i<o->adoption_.settings().at("slots").size();++i)o->adoption_.assign_head(o->snapshot_,i,heads[selected-1]);
     o->layout_.clear();
    }
    return;
   }
   if(selected<=heads.size()&&o->adoption_.assign_head(o->snapshot_,unsigned(b->action.at(11)-'0'),selected<heads.size()?heads[selected]:""))
    o->layout_.clear();
   return;
  }
  if((b->action=="appearance-dropdown"||b->action=="material-dropdown"||b->action=="profile-dropdown"||b->action.compare(0,14,"slot-dropdown:")==0)&&(code==31||code==28)){
   if(b->generation!=o->generation_||!valid(o->pane_)||o->blocked_||!o->fresh_)return;
   if(!lv::shown_chain(o->pane_,false))return;
   const bool appearance=b->action=="appearance-dropdown";const bool profile=b->action=="profile-dropdown";const bool material=b->action=="material-dropdown"||profile||appearance;
   if(material?(!o->source_editor_valid()||o->identity_busy_):!o->unit_preview_.valid(o->snapshot_))return;
   if(code==31){o->choice_armed_=b->object;style_list(b->object);return;}
   if(o->choice_armed_!=b->object)return;
   o->choice_armed_=nullptr;
   const auto selected=fn<unsigned(*)(void*)>(lv_dropdown_get_selected)(b->object);
   if(appearance){
    if(!mode_of(o->snapshot_).standalone()||selected>2)return;
    o->source_appearance_=std::vector<std::string>{"standard","gradient","co-extrusion"}[selected];o->colour_save_ready_=true;
    // Fewer colours allowed: keep the first ones, without asking.
    if(o->source_palette_.is_array()){const auto limit=filament_extra_colour_limit(o->source_appearance_);if(o->source_palette_.size()>limit)o->source_palette_.erase(o->source_palette_.begin()+limit,o->source_palette_.end());}
   }else if(profile){
    if(selected>0&&selected<=o->profile_options_.size()){o->profile_draft_=o->profile_options_[selected-1].at("identity");o->profile_name_=o->profile_options_[selected-1].value("name","");o->source_brand_.clear();o->source_material_.clear();o->source_colour_.clear();o->colour_save_ready_=true;}
    else {o->profile_draft_=Json();o->source_temperature_=-1;++o->temperature_generation_;o->profile_name_.clear();}
   }else if(material){
    if(o->profile_draft_.is_object()){o->source_brand_=identity_display_text(o->profile_draft_,"brand","");if(o->profile_draft_.contains("color"))o->source_colour_=identity_display_text(o->profile_draft_,"color","");}
    if(selected<o->material_options_.size()&&o->draft_identity().value("material","")!=o->material_options_[selected]){o->source_temperature_=-1;++o->temperature_generation_;}
    o->profile_draft_=Json();o->profile_name_.clear();
    if(selected<o->material_options_.size()){o->colour_save_ready_=true;o->source_material_=o->source_editor_.value("identity",Json::object()).value("material","")==o->material_options_[selected]?"":o->material_options_[selected];}
   }else if(selected<=4){o->unit_preview_.select_slot(b->action.substr(14));if(o->unit_preview_.assign(o->snapshot_,selected==4?"":"h"+std::to_string(selected)))o->unit_notice_.clear();}
   if(material)o->source_notice_=o->draft_identity()!=o->source_editor_.value("identity",Json::object())?"Unsaved changes":"";
   o->layout_.clear();return;
  }
  if(code!=7||b->action.empty()||b->generation!=o->generation_||(!o->fresh_&&b->action!="dryer-close"&&b->action!="unit-back"&&b->action!="slot-cancel"&&b->action!="adopt-cancel"&&b->action!="adopt-status"&&b->action!="source-back")||!valid(o->pane_))return;
  if(!lv::shown_chain(b->object,false))return;
  auto action=b->action;o->activate(action);
 }catch(const std::exception&e){try{report_rejection("filament editor",std::string("exception: ")+e.what());}catch(...){}}
 catch(...){try{report_rejection("filament editor","unknown exception");}catch(...){}} }
// Remove <unit>? for the open unit draft. From the overview (an unidentified
// unit), cancelling returns to the overview instead of the unit view.
inline void StockAceFilaments::confirm_unit_removal(bool overview){
 removal_review_=Json();
 const auto draft=unit_preview_.draft();
 remove_confirmation_.confirmed=[this,draft]{
  if(blocked_||!fresh_||unit_preview_.draft()!=draft||!AceUnitPreview::idle(snapshot_)||
     !snapshot_.value("capabilities",Json::object()).value("remove_unit",false))return;
  if(action)action("remove-confirm");
 };
 remove_confirmation_.dismissed=nullptr;
 if(overview)remove_confirmation_.dismissed=[this,draft]{
  if(unit_preview_.draft()!=draft)return;
  unit_preview_.clear();unit_notice_.clear();pending_scroll_=overview_scroll_;layout_.clear();
 };
 ConfirmDialog::Options confirmation;confirmation.body="Remove "+ace_unit_title(draft,"ACE unit")+"?";
 remove_confirmation_.show(fn<void*(*)(void*)>(lv_obj_get_parent)(pane_),confirmation);
}
}}
