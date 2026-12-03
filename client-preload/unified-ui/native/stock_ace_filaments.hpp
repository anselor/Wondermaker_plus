// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "wmp_openace_labels.hpp"
#include "button_caption.hpp"
#include "profile1113.hpp"
#include "stock_palette.hpp"
#include "filament_appearance.hpp"
#include "stock_dialog_backdrop.hpp"
#include "stock_notice.hpp"
#include "ace_unit_preview.hpp"
#include "ace_adoption.hpp"
#include "ui/keyed_tree.hpp"
#include "../model.hpp"
#include "../filament_temperature.hpp"
#include <cmath>
#include "../tool_map_edit.hpp"
#include <list>
#include <exception>
namespace wmp_ui { namespace native {
// ACE content only. Parent is the existing stock Filament content object;
// stock sidebar, status area, Settings tabs and head tabs remain outside this
// scroll pane. No command dispatch: actions carry exact source/unit IDs.
class StockAceFilaments {
 struct Binding{StockAceFilaments*owner;void*object;std::uint64_t generation;std::string action;bool pressed=false;std::string pressed_action,pressed_context;};
 // A render updates the existing keyed tree; only widgets absent from the new
 // view are retired (ui/keyed_tree.hpp).
 KeyedTree tree_;std::string view_;
 struct RenderFrame {
  StockAceFilaments&owner;int scroll;
  RenderFrame(StockAceFilaments&o,int target_scroll):owner(o),scroll(target_scroll){owner.tree_.begin_frame();}
  ~RenderFrame(){
   // A partial render must not become the cached final layout. Keep existing
   // widgets until a successful retry can decide which ones are obsolete.
   if(std::uncaught_exception()){owner.layout_.clear();owner.pending_scroll_=scroll;return;}
   owner.retire_widgets();
  }
 };
 std::list<Binding>bindings_;void*pane_=nullptr;std::uint64_t generation_=0;
 AceAdoption adoption_;bool adoption_visible_=false;std::string lifecycle_owner_;
 std::uint64_t temperature_generation_=0;int source_temperature_=-1;
 Json source_editor_,source_context_,profile_draft_;std::string profile_name_;std::vector<Json>profile_options_;std::string source_appearance_;Json source_palette_;std::string source_brand_;bool identity_busy_=false;std::vector<std::string>brand_options_,material_options_;std::string source_colour_,source_notice_,source_material_;void*choice_armed_=nullptr;bool colour_save_ready_=false;
 AceUnitPreview unit_preview_;Json snapshot_;std::string selected_head_;
 int overview_scroll_=0,detail_scroll_=0,pending_scroll_=-1;
 StockNotice remove_confirmation_;
 bool quick_assign_=false,material_preview_=false,unit_save_pending_=false;
 bool loading_=false,brand_picker_=false;unsigned brand_page_=0;
 bool blocked_=false;int source_origin_head_=-1;std::string slot_menu_,dryer_unit_,reveal_group_;void*slot_menu_object_=nullptr;
 std::string dryer_material_;bool dryer_choose_profile_=false;
 bool picker_=false;std::string picker_route_;int picker_overview_scroll_=0;
 bool fresh_=false;std::string layout_,unit_notice_;int width_=0,height_=0;Json mapping_review_,removal_review_;
public:
 ~StockAceFilaments(){remove_confirmation_.close();}
 std::function<bool(const std::string&,bool,int,int)>dryer_submit;
 std::function<bool(const std::string&,const std::string&,int)>dryer_policy_submit;
 std::function<Json(const std::string&)>dryer_result;
 std::function<void(bool,int,std::function<bool(int)>)>dryer_input;
 std::function<void(int,const std::string&,std::function<bool(int)>)>filament_temperature_input;
 int dryer_temperature_=0,dryer_minutes_=0;
 static std::string dryer_time(const Json&value){
  if(!value.is_number())return "--";
  const auto sample=value.get<double>();
  if(!(sample>=0&&sample<=std::numeric_limits<int>::max()))return "--";
  const int minutes=static_cast<int>(sample);
  const auto hours=std::to_string(minutes/60)+" h";
  return minutes%60?hours+" "+std::to_string(minutes%60)+" min":hours;
 }
 Json dryer_status(const std::string&unit)const{return fresh_?snapshot_.value("dryers",Json::object()).value(unit,Json::object()):Json::object();}
 static std::string dryer_countdown(const Json&data){
  const auto seconds=data.value("remaining_seconds",Json());
  const auto minutes=data.value("remaining_minutes",Json());
  const auto sample=seconds.is_number()?seconds.get<double>():minutes.is_number()?minutes.get<double>()*60.:-1.;
  if(!(sample>=0&&sample<=std::numeric_limits<int>::max()))return "--";
  const int total=static_cast<int>(sample);
  const auto pair=[](int n){return (n<10?"0":"")+std::to_string(n);};
  if(total>=3600)return std::to_string(total/3600)+":"+pair(total/60%60);
  if(seconds.is_number()||minutes.is_number_float())return pair(total/60)+":"+pair(total%60);
  return std::to_string(total/60)+" min";
 }
 bool dryer_available()const{auto s=dryer_status(dryer_unit_);return snapshot_.value("dryer_protocol",0)==1&&s.value("supported",false)&&s.value("connected",false);}
 bool dryer_start_applicable()const{
  const auto state=dryer_status(dryer_unit_).value("state","unknown");
  return dryer_available()&&bool(dryer_submit)&&(state=="stop"||(state=="unknown"&&!dryer_status(dryer_unit_).value("native_openace",false)));
 }
 bool dryer_stop_applicable()const{
  if(!dryer_available()||!dryer_submit)return false;
  const auto state=dryer_status(dryer_unit_).value("state","unknown");
  // Stop can be pressed again while an earlier Stop is still on its way.
  const auto receipt=dryer_result?dryer_result(dryer_unit_):Json::object();
  const auto outcome=receipt.value("result",Json::object()).value("state","");
  return state!="stop"||(receipt.value("action","")=="start"&&(outcome=="pending"||outcome=="unknown"));
 }
 Json dryer_profile(const Json&data,const std::string&selected)const{
  const auto policy=data.value("policy",Json());
  if(!policy.is_object())return Json();
  const auto choices=policy.value("choices",Json());
  const auto preferred=selected.empty()?policy.value("recommended",Json()):Json(selected);
  if(!preferred.is_string()||!choices.is_array())return Json();
  for(const auto&profile:choices)
   if(profile.is_object()&&profile.value("material",Json())==preferred
     &&profile.value("effective",Json()).is_number_integer()
     &&profile.value("minutes",Json()).is_number_integer())return profile;
  return Json();
 }
 int dryer_duration(const Json&profile)const{
  return dryer_minutes_?dryer_minutes_:profile.value("minutes",0);
 }
 bool dryer_start_ready()const{
  if(!dryer_start_applicable())return false;
  const auto s=dryer_status(dryer_unit_),limits=s.value("limits",Json::object());const auto state=s.value("state","unknown");
  const auto result=dryer_result?dryer_result(dryer_unit_):Json::object();const auto pending=result.value("result",Json::object()).value("state","");
  // Only a request still on its way holds START; an unconfirmed one does not.
  if(pending=="pending")return false;
  if(s.contains("policy")){
   const auto profile=dryer_profile(s,dryer_material_);
   return dryer_policy_submit&&!profile.is_null()&&dryer_duration(profile)>=1
    &&dryer_duration(profile)<=limits.value("maximum_minutes",0);
  }
  return (state=="stop"||state=="unknown")
   &&dryer_temperature_>=limits.value("minimum_c",1)&&dryer_temperature_<=limits.value("maximum_c",0)
   &&dryer_minutes_>=1&&dryer_minutes_<=limits.value("maximum_minutes",0);
 }
 // Navigation discards local editor state, never an operation/receipt. This
 // also covers stock pages hidden and later reused without reconstruction.
 bool editor_lookup_needed()const{
  return source_editor_.is_object()||unit_preview_.active()||adoption_visible_||
   (!picker_&&snapshot_.is_object()&&snapshot_.value("openace_editor_supported",false)&&snapshot_.value("openace_adoption_available",true));
 }
 bool dryer_active()const{return !dryer_unit_.empty();}
 bool modal_active()const{return source_editor_.is_object()||unit_preview_.active()||adoption_visible_||!dryer_unit_.empty();}
 bool loading()const{return loading_;}
 void open_load(const std::string&id){activate("edit:"+id);loading_=source_editor_.is_object();colour_save_ready_=true;layout_.clear();}
 void discard_drafts(){
  loading_=false;brand_picker_=false;
  if(!dryer_unit_.empty()){dryer_unit_.clear();pending_scroll_=overview_scroll_;layout_.clear();}
  if(!slot_menu_.empty()){slot_menu_.clear();layout_.clear();}
  if(!source_editor_.is_object()&&!unit_preview_.active()&&!adoption_visible_)return;
  source_editor_=Json();source_context_=Json();profile_draft_=Json();source_temperature_=-1;++temperature_generation_;profile_name_.clear();source_colour_.clear();source_brand_.clear();source_material_.clear();source_appearance_.clear();source_palette_=Json();source_notice_.clear();
  colour_save_ready_=false;source_origin_head_=-1;material_preview_=false;
  unit_preview_.clear();unit_notice_.clear();unit_save_pending_=false;quick_assign_=false;remove_confirmation_.close();adoption_visible_=false;
  pending_scroll_=overview_scroll_;layout_.clear();
 }
 // Open a head's identity only when its source is unambiguous. Never pick
 // the first ACE slot merely because multiple slots share a physical head.
 bool open_head_identity(const std::string&head){
  if(!fresh_||blocked_||picker_||!valid(pane_))return false;
  Json selected_head;unsigned heads=0;
  for(const auto&h:snapshot_.value("heads",Json::array()))if(h.value("id","")==head){selected_head=h;++heads;}
  if(heads!=1)return false;
  const auto loaded=selected_head.value("loaded",Json::object());
  const auto state=loaded.value("state","");
  const auto source_id=loaded.value("source","");
  if(state!="empty"&&(state!="loaded"||source_id.empty()))return false;
  Json selected;unsigned matches=0;
  for(const auto&source:snapshot_.value("sources",Json::array())){
   if(source.value("head","")!=head)continue;
   if(state=="loaded"&&source.value("id","")!=source_id)continue;
   selected=source;++matches;
  }
  if(matches!=1||selected.value("id","").empty())return false;
  activate("edit:"+selected.value("id",""));
  return source_editor_==selected;
 }
 void source_origin(unsigned head){source_origin_head_=head<4?int(head):-1;layout_.clear();}
 void interaction_blocked(bool value){blocked_=value;}
 void picker_mode(bool enabled){if(picker_==enabled)return;picker_=enabled;source_editor_=Json();unit_preview_.clear();unit_notice_.clear();unit_save_pending_=false;quick_assign_=false;layout_.clear();}
 Json unit_draft()const{return unit_preview_.draft();}
 const Json&reviewed_removal()const{return removal_review_;}
 const Json&reviewed_mapping()const{return mapping_review_;}
 bool unit_draft_valid(const Json&data)const{return unit_preview_.valid(data)&&AceUnitPreview::idle(data);}
 void unit_message(const std::string&message){if(unit_preview_.active())unit_notice_=message;}
 void unit_assignment_result(const Json&draft,const std::string&message,const std::string&state){
  if(unit_preview_.draft()!=draft)return;
  if(state=="complete"){unit_saved(draft);return;}
  const bool pending=state=="pending";
  if(unit_save_pending_==pending&&unit_notice_==message)return;
  unit_save_pending_=pending;unit_notice_=message;layout_.clear();
 }
 void unit_saved(const Json&draft){
  if(unit_preview_.draft()!=draft)return; // Never close a different editor or discard newer edits.
  unit_preview_.clear();unit_notice_.clear();unit_save_pending_=false;quick_assign_=false;remove_confirmation_.close();pending_scroll_=overview_scroll_;layout_.clear();
 }
 bool rename_draft(const std::string&name){if(!unit_preview_.rename(snapshot_,name))return false;unit_notice_.clear();layout_.clear();return true;}
 const Json&selected_source()const{return source_editor_;}
 const Json&selected_source_context()const{return source_context_;}
 Json draft_identity()const{auto identity=filament_edit_identity(source_editor_);if(profile_draft_.is_object()){for(const auto*key:{"nozzle_temp","nozzle_temp_min","nozzle_temp_max","bed_temp"})identity.erase(key);for(auto it=profile_draft_.begin();it!=profile_draft_.end();++it)identity[it.key()]=it.value();}if(!source_brand_.empty())identity["brand"]=source_brand_;if(!source_colour_.empty())identity["color"]=source_colour_;if(!source_material_.empty()){if(identity.value("material","")!=source_material_)for(const auto*key:{"nozzle_temp","nozzle_temp_min","nozzle_temp_max","bed_temp"})identity.erase(key);identity["material"]=source_material_;}if(!source_appearance_.empty())identity["appearance"]=source_appearance_;if(palette_supported()){if(!palette_appearance(identity))identity["additional_colors"]=Json::array();else{if(source_palette_.is_array())identity["additional_colors"]=source_palette_;trim_extra_colours(identity);}}if(source_temperature_>0)identity["nozzle_temp"]=source_temperature_;return identity;}
 void identity_pending(bool value){identity_busy_=value;layout_.clear();}
 std::string unit_draft_reason(const Json&data)const{auto why=unit_preview_.invalid_reason(data);if(!why.empty())return why;return "Unit editing requires idle or complete job; current="+rejection_value(data.value("job",Json::object()).value("state",""))+".";}
 std::string identity_reason()const{
  if(!load_position_ready())return "Filament load position is not ready.";
  if(loading_&&(draft_identity().value("material","")=="Unknown"||draft_identity().value("material","").empty()))return "Loading requires a known filament material.";
  if(identity_busy_)return "Filament identity save is pending.";
  if(!source_editor_.is_object())return "Filament editor has no source draft.";
  if(!fresh_)return "Filament editor requires fresh status.";
  {const auto edit=mode_of(snapshot_).filament_edit(source_editor_.value("head",""));if(!edit)return edit.reason;}
  if(!colour_save_ready_)return "Filament colour save is not ready.";
  return "Filament identity has no pending edits.";
 }
 bool identity_ready()const{const auto identity=draft_identity();return (!palette_supported()||!palette_appearance(identity)||!identity.value("additional_colors",Json::array()).empty())&&snapshot_.value("capabilities",Json::object()).value("save_identity",false)&&load_position_ready()&&(!loading_||(draft_identity().value("material","")!="Unknown"&&!draft_identity().value("material","").empty()))&&!identity_busy_&&source_editor_valid()&&colour_save_ready_&&(loading_||source_temperature_>0||profile_draft_.is_object()||!source_brand_.empty()||!source_colour_.empty()||!source_material_.empty()||!source_appearance_.empty()||extra_colours_changed());}
 // The extra colours differ from the saved ones (count or values).
 bool extra_colours_changed()const{
  if(!source_palette_.is_array())return false;
  return source_palette_!=filament_edit_identity(source_editor_).value("additional_colors",Json::array());
 }
 // Appearance and additional colours are edited on WM+ (standalone) only;
 // openACE does not take them before its R2.
 bool palette_supported()const{return mode_of(snapshot_).standalone();}
 // An appearance with fewer colours keeps the first ones, without asking.
 static void trim_extra_colours(Json&identity){
  auto&extra=identity["additional_colors"];if(!extra.is_array()){extra=Json::array();return;}
  const auto limit=filament_extra_colour_limit(identity.value("appearance","standard"));
  if(extra.size()>limit)extra.erase(extra.begin()+limit,extra.end());
 }
 static bool palette_appearance(const Json&identity){const auto a=identity.value("appearance","standard");return a=="gradient"||a=="co-extrusion";}
 std::string additional_colour(unsigned index)const{
  const auto draft=draft_identity();const auto palette=draft.value("additional_colors",Json::array());
  if(index<palette.size())return palette.at(index).get<std::string>();
  return identity_display_text(draft,"color","#888888");
 }
 void additional_colour_draft(const std::string&id,unsigned index,const std::string&colour){
  if(!palette_supported()||!source_editor_valid()||source_editor_.value("id","")!=id)return;
  const auto identity=draft_identity();if(!palette_appearance(identity))return;
  auto palette=identity.value("additional_colors",Json::array());
  if(index>palette.size()||index>=filament_extra_colour_limit(identity.value("appearance","standard")))return;
  if(index==palette.size())palette.push_back(colour);else palette[index]=colour;
  source_palette_=std::move(palette);colour_save_ready_=true;source_notice_="Unsaved changes";layout_.clear();
 }
 const std::string&draft_colour()const{return source_colour_;}
 void colour_draft(const std::string&id,const std::string&colour){if(source_editor_.is_object()&&source_editor_.value("id","")==id){colour_save_ready_=true;source_colour_=colour;source_notice_="Unsaved changes";layout_.clear();}}
 // A refused save keeps the draft so the next SAVE tries again.
 void colour_result(const std::string&id,const std::string&message){if(source_editor_.is_object()&&source_editor_.value("id","")==id){source_notice_=message;layout_.clear();}}
 void colour_saved(const Json&data,const Json&source){if(source_editor_.is_object()&&source_editor_.value("id","")==source.value("id","")){identity_busy_=false;if(!loading_){brand_picker_=false;material_preview_=false;activate("source-back");return;}source_temperature_=-1;++temperature_generation_;source_editor_=source;source_context_=data;profile_draft_=Json();profile_name_.clear();source_colour_.clear();source_brand_.clear();source_material_.clear();source_appearance_.clear();source_palette_=Json();source_notice_="Filament settings saved.";layout_.clear();}}
 std::function<void(unsigned)>focus_head;
 std::function<void(const std::string&)>action;
 std::function<Receipt(const Json&,const Json&)>adopt;
 std::function<std::pair<Receipt,Json>(const AceAdoption&)>adopt_configured;
 const AceAdoption& adoption_draft()const{return adoption_;}
 bool adoption_name(const std::string&name){if(!adoption_visible_||!adoption_.set_name(snapshot_,name))return false;layout_.clear();return true;}
 void observe_adoption(const Json&data){
  const auto owner=data.value("owner",std::string());
  if(data.value("fresh",false)&&(owner=="openace"||owner=="standalone"))lifecycle_owner_=owner;
  adoption_.observe(data);
 }
 bool adoption_unresolved()const{const auto&op=adoption_.operation();return lifecycle_owner_=="openace"&&op.is_object()&&(op.value("state","")=="pending"||op.value("state","")=="unknown");}
 const Json&adoption_operation()const{return adoption_.operation();}
 void* mount(void*content){
  if(valid(pane_)&&fn<void*(*)(void*)>(lv_obj_get_parent)(pane_)==content)return pane_;
  if(valid(pane_))fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(pane_,1);
  tree_.clear();view_.clear();pane_=nullptr;slot_menu_object_=nullptr;slot_menu_.clear();reveal_group_.clear();dryer_unit_.clear();layout_.clear();brand_picker_=false;material_preview_=false;source_origin_head_=-1;adoption_visible_=false;unit_preview_.clear();source_editor_=Json();source_context_=Json();profile_draft_=Json();source_temperature_=-1;++temperature_generation_;profile_name_.clear();source_colour_.clear();source_brand_.clear();source_material_.clear();source_appearance_.clear();source_palette_=Json();source_notice_.clear();remove_confirmation_.close();quick_assign_=false;overview_scroll_=detail_scroll_=0;pending_scroll_=-1;++generation_;
  if(!valid(content))return nullptr;
  pane_=fn<void*(*)(void*)>(lv_obj_create)(content);
  if(!pane_)return nullptr;
  bind(pane_,"");
  fn<void(*)(void*,int)>(lv_obj_set_scroll_dir)(pane_,12);
  fn<void(*)(void*,int)>(lv_obj_set_scrollbar_mode)(pane_,3);
  return pane_;
 }
 void update(const Json&data,const std::string&head,int width,int height,int footer=0){
  if(picker_&&valid(pane_)){
   const auto route=data.value("picker_route_source","");
   if(route!=picker_route_){
    if(picker_route_.empty())picker_overview_scroll_=fn<int(*)(void*)>(lv_obj_get_scroll_y)(pane_);
    pending_scroll_=route.empty()?picker_overview_scroll_:0;picker_route_=route;
   }
  }
  // A confirmed standalone owner retires ACE-only views, while keeping any
  // submitted lifecycle receipt for later reconciliation if openACE returns.
  if(mode_of(data).live_standalone()&&
     (unit_preview_.active()||adoption_visible_||!dryer_unit_.empty()||(source_editor_.is_object()&&source_editor_.value("kind",std::string())=="ace")))discard_drafts();
  if(!dryer_unit_.empty()&&(snapshot_.value("dryer_session",Json())!=data.value("dryer_session",Json())
    ||snapshot_.value("dryers",Json::object()).value(dryer_unit_,Json::object()).value("session",Json())
      !=data.value("dryers",Json::object()).value(dryer_unit_,Json::object()).value("session",Json()))){dryer_temperature_=dryer_minutes_=0;dryer_material_.clear();dryer_choose_profile_=false;}
  if(!dryer_material_.empty()&&
    dryer_profile(data.value("dryers",Json::object()).value(dryer_unit_,Json::object()),dryer_material_).is_null())
   dryer_material_.clear();
  bind_initial_editor_readback(data);
  snapshot_=data;selected_head_=head;observe_adoption(data);
  fresh_=data.value("fresh",false)&&mode_of(data).controlled();
  if(picker_)fresh_=fresh_&&data.value("picker_editable",false);
  if(!valid(pane_)||width<640||height<300)return;
  std::string adopted_unit;
  if(adoption_visible_&&fresh_&&adoption_.atomic()&&adoption_.operation().is_object()&&
     adoption_.operation().value("state","")=="complete"&&
     snapshot_.value("session","")==adoption_.operation().value("session","")){
   adopted_unit=adoption_.operation().value("unit","");
   adoption_visible_=false;
  }
  if(adoption_visible_&&adopted_unit_available()){
   const auto&candidate=adoption_.candidate();
   const bool replacement=candidate.value("action","")=="accept_replacement";
   if(replacement||unit_preview_.begin(snapshot_,candidate.value("logical_name",""))){
    unit_notice_.clear();adoption_visible_=false;quick_assign_=false;
    remove_confirmation_.close();pending_scroll_=replacement?overview_scroll_:0;
   }
  }
  const bool modal=!picker_&&modal_active();
  stock_dialog_backdrop(pane_);
  if(modal){
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(pane_,lv::theme::panel,0);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(pane_,255,0);
  }
  const bool scrollable=!modal||unit_preview_.active()||(source_editor_.is_object()&&palette_supported());
  fn<void(*)(void*,unsigned)>(scrollable?lv_obj_add_flag:lv_obj_clear_flag)(pane_,16);
  const bool head_tabs=data.value("head_tabs_visible",true);
  constexpr int head_tabs_height=52;
  const int pane_height=modal?height-16:height-(picker_||!head_tabs?4:head_tabs_height+4)-footer;
  rect(pane_,modal?8:0,modal?8:picker_||!head_tabs?0:head_tabs_height,modal?width-16:width,pane_height);
  if(modal)width-=16;
  fit_open_lists();
  auto units=data.value("units",Json::array()),sources=data.value("sources",Json::array()),candidates=data.value("candidates",Json::array());
  if(!mode_of(data).openace()){units=Json::array();candidates=Json::array();}
  Json presence=Json::object();for(const auto&h:data.value("heads",Json::array()))presence[h.value("id","")]=h.value("loaded",Json::object());
  const auto notice=picker_?std::string():unit_preview_.active()?unit_notice_:data.value("openace_attention","");
  const auto hub=picker_?std::string():hub_search_text(data);
  const auto key=Json{{"notice",notice},{"hub",hub},{"details_ready",filament_details_ready(data)},{"filament_repairs",data.value("filament_repairs",Json::array())},{"management_capabilities",data.value("capabilities",Json::object())},{"dryers",data.value("dryers",Json::object())},{"dryer_result",dryer_result?dryer_result(dryer_unit_):Json::object()},{"dryer_material",dryer_material_},{"dryer_choose_profile",dryer_choose_profile_},{"dryer_temperature",dryer_temperature_},{"dryer_minutes",dryer_minutes_},{"removal_available",data.value("capabilities",Json::object()).value("remove_unit",false)},{"mapping_table",data.value("tool_map_table",Json())},{"mapping_capacity",data.value("tool_map_capacity",Json())},{"mapping_revision",data.value("ace_config_revision",Json())},{"mapping_available",data.value("capabilities",Json::object()).value("save_assignments",false)},{"mapping_result",data.value("tool_map_operation",Json::object())},{"owner",data.value("owner","")},{"load_temperature",load_temperature_notice()},{"presence",presence},{"dryer_unit",dryer_unit_},{"slot_menu",slot_menu_},{"picker_row",data.value("picker_row","")},{"picker_revision",data.value("revision","")},{"picker_session",data.value("session","")},{"picker",picker_},{"picker_choices",data.value("picker_choices",Json::object())},{"picker_route_source",data.value("picker_route_source","")},{"units",units},{"sources",sources},{"routes",data.value("routes",Json::array())},{"candidates",candidates},{"head",head},{"fresh",fresh_},{"adoption_visible",adoption_visible_},{"adoption",adoption_.candidate()},{"adoption_settings",adoption_.settings()},{"adoption_operation",adoption_.operation()},{"adoptable",adoption_.can_confirm(data)},{"adoption_editor_revision",adoption_visible_?data.value("openace_editor_revision",Json()):Json()},{"colour_save_ready",colour_save_ready_},{"catalogue",data.value("filament_catalogue",Json::array())},{"temperature_input",bool(filament_temperature_input)},{"source_temperature",source_temperature_},{"profile_draft",profile_draft_},{"source_colour",source_colour_},{"brand_picker",brand_picker_},{"brand_page",brand_page_},{"source_brand",source_brand_},{"source_material",source_material_},{"source_appearance",source_appearance_},{"source_palette",source_palette_},{"brands",data.value("brands",Json::array())},{"filament_position",data.value("filament_position",Json::object())},{"source_notice",source_notice_},{"source_editor",source_editor_},{"source_valid",source_editor_valid()},{"unit",unit_preview_.draft()},{"draft",unit_preview_.assignments()},{"slot",unit_preview_.slot()},{"quick_assign",quick_assign_},{"draft_valid",unit_preview_.valid(data)},{"idle",AceUnitPreview::idle(data)}}.dump();
  if(layout_==key&&width_==width&&height_==height)return;
  int scroll=pending_scroll_>=0?pending_scroll_:fn<int(*)(void*)>(lv_obj_get_scroll_y)(pane_);pending_scroll_=-1;
  const auto view=source_editor_.is_object()?(brand_picker_?"brands:":"source:")+source_editor_.value("id",""):
   unit_preview_.active()?"unit":!dryer_unit_.empty()?"dryer:"+dryer_unit_:adoption_visible_?"adoption":picker_?"picker":"overview";
  if(view_!=view){tree_.clear();fn<void(*)(void*)>(lv_obj_clean)(pane_);view_=view;}
  RenderFrame render(*this,scroll);layout_=key;width_=width;height_=height;
  if(picker_&&!data.value("picker_route_source","").empty()){
   const auto choices=data.value("picker_choices",Json::object()).value(data.value("picker_route_source",""),Json::array());
   header_title("Choose tool route",12,0,width-180,30);
   picker_header(width);
   button(pane_,"picker-back","Back to slots",12,40,width-24,38);int y=84;
   for(const auto&route:choices){button(pane_,"choose:"+route.value("id",""),route.value("label",route.value("id","")),12,y,width-24,44);y+=50;}
   fn<void(*)(void*)>(lv_obj_update_layout)(pane_);fn<void(*)(void*,int,int)>(lv_obj_scroll_to_y)(pane_,scroll,0);return;
  }
  if(!picker_&&adoption_visible_&&adoption_.active()){render_adoption(width);fn<void(*)(void*)>(lv_obj_update_layout)(pane_);fn<void(*)(void*,int,int)>(lv_obj_scroll_to_y)(pane_,scroll,0);return;}
  if(!dryer_unit_.empty()){render_dryer(width);return;}
  if(source_editor_.is_object()){render_source(width);fn<void(*)(void*)>(lv_obj_update_layout)(pane_);fn<void(*)(void*,int,int)>(lv_obj_scroll_to_y)(pane_,scroll,0);return;}
  if(unit_preview_.active()){render_unit(width,notice);fn<void(*)(void*)>(lv_obj_update_layout)(pane_);fn<void(*)(void*,int,int)>(lv_obj_scroll_to_y)(pane_,scroll,0);return;}
  int y=0;
  if(!hub.empty()){label(pane_,hub,12,y,width-24,80);y+=86;}
  if(!notice.empty()){label(pane_,notice,12,y,width-24,48);y+=52;}
  if(picker_){header_title("Choose filament source",12,0,width-180,32);picker_header(width);y=44;}
  // Status feedback uses existing headings so updates never shift targets.
  if(!picker_&&mode_of(data).openace()&&adoption_.operation().is_object()&&
     adoption_.operation().value("state","")!="complete"){
   button(pane_,"adopt-status",std::string(adoption_.candidate().value("action","")=="accept_replacement"?"ACE replacement: ":"ACE registration: ")+adoption_.operation().value("state","unknown")+" - View",12,y,width-24,46);y+=52;
  }
  const auto mapping=data.value("tool_map_operation",Json::object());
  if(!picker_&&mode_of(data).openace()&&(mapping.value("state","")=="pending"||mapping.value("state","")=="unknown")){
   label(pane_,mapping.value("state","")=="pending"?"Saving slot assignments":"Last mapping save is unconfirmed. Review current assignments before saving again.",12,y,width-24,52);y+=58;
   if(mapping.value("state","")=="unknown"&&mapping.value("readback_allowed",false)){
    button(pane_,"mapping-refresh","Refresh save result",12,y,width-24,42);y+=48;
   }
  }
  // Display attention on this page when openACE has identified an issue.
  // A configured route alone does not show that the current print uses it.
  if(!picker_&&fresh_&&mode_of(data).openace()){
   for(const auto&repair:data.value("filament_repairs",Json::array())){
    if(!repair.is_object()||!repair.value("label",Json()).is_string()||!repair.value("reason",Json()).is_string())continue;
    label(pane_,repair.at("label").get<std::string>()+"\n"+repair.at("reason").get<std::string>(),12,y,width-24,92);y+=98;
   }
  }
  if(!picker_)for(const auto&candidate:candidates){
   auto name=candidate.value("name","New ACE unit"),device=candidate.value("device_label","");
   if(!device.empty()&&device!=name)name+=" - "+device;
   button(pane_,"adopt:"+candidate.value("id",""),"Adopt "+name,12,y,width-24,46,!adoption_.pending());y+=52;
  }
  if(!picker_&&mode_of(snapshot_).openace()&&units.empty()&&candidates.empty()){
   label(pane_,fresh_?"Connect an ACE unit to begin setup.":"ACE status unavailable. Waiting for connection.",12,y,width-24,28);y+=36;
  }
  constexpr int group_height=204;
  bool animate_reveal=false;
  const auto reveal=[&](const std::string&key,int top){
   if(slot_menu_.empty()||reveal_group_!=key)return;
   const int prior=scroll;
   if(top<scroll||pane_height<group_height)scroll=top;
   else if(top+group_height>scroll+pane_height)scroll=top+group_height-pane_height;
   animate_reveal=scroll!=prior;
  };

  for(const auto&unit:units){
   const auto id=unit.value("id","");
   const bool connected=unit.value("connected",false);
   const bool hidden=fresh_&&!connected;
   if(!hidden&&!adopted_unit.empty()&&adopted_unit==id)scroll=std::max(0,y-(head_tabs?head_tabs_height:8));
   const auto key="unit:"+id;
   if(!hidden)reveal(key,y);
   auto*box=panel(pane_,12,y,width-24,group_height,key);
   // Keep the widgets alive if a connection change arrives mid-gesture.
   fn<void(*)(void*,unsigned)>(hidden?lv_obj_add_flag:lv_obj_clear_flag)(box,1);
   label(box,ace_unit_title(unit,id)+(!fresh_?" - status unavailable":""),8,6,width-(picker_?180:330),28);
   if(!picker_){
    const auto dry=dryer_status(id);const auto phase=dry.value("state","unknown");
    const bool on=phase=="starting"||phase=="keeping",off=phase=="stop";
    const auto humidity=dry.value("humidity_percent",Json());
    auto dryer_caption=on?dryer_countdown(dry):off?"Dryer Off":"Dryer ?";
    if(humidity.is_number()&&(on||off))
     dryer_caption=std::to_string(humidity.get<int>())+"%  "+(on?dryer_caption:"Off");
    auto*control=button(box,"dryer:"+id,dryer_caption,width-284,4,124,32);
    auto*caption=fn<void*(*)(void*,int)>(lv_obj_get_child)(control,0);rect(caption,32,4,86,24);
    // Neutral sun + question mark: unknown is not the confirmed-off gray state.
    sun(control,8,7,on?0xffffa52bU:off?lv::theme::muted:lv::theme::text);
    button(box,"unit:"+id,"Edit unit",width-150,4,112,32);
   }
   const int slot_width=(width-56)/4;
   for(int slot=0;slot<4;++slot){Json source;
    for(const auto&s:sources)if(ace_source(s)&&s.value("unit","")==id&&s.value("slot",-1)==slot){source=s;break;}
    const int x=8+slot*(slot_width+4);auto*card=panel(box,x,42,slot_width,154,"slot:"+std::to_string(slot)+(source.is_null()?":unavailable":":"+source.value("id","")));
    if(source.is_null()){label(card,"Slot "+std::to_string(slot+1)+"\nUnavailable",6,8,slot_width-12,80);continue;}
    source_card(card,source,head,slot_width,154,ace_slot_title(source,slot));
   }
   if(!hidden)y+=212;
   const auto&adoption=adoption_.operation();
   if(!picker_&&fresh_&&adoption.is_object()&&adoption.value("action","")=="adopt_atomic"&&
      adoption.value("state","")=="complete"&&adoption.value("session","")==snapshot_.value("session","")&&
      adoption.value("unit","")==id&&!unit.value("connected",false)){
    const auto detail=adoption.value("message","");
    label(pane_,detail.empty()?"The ACE was registered but is unavailable.":detail,12,y,width-24,60);
    y+=66;
   }
  }
  // External sources share the ACE slot grid, ordered by physical head.
  Json external=Json::array();
  for(unsigned index=0;index<4;++index){
   const auto physical_head="h"+std::to_string(index);bool assigned=false;
   for(const auto&other:sources)if(ace_source(other)&&other.value("head","")==physical_head)assigned=true;
   if(assigned)continue;
   for(const auto&source:sources)if(external_source(source)&&source.value("head","")==physical_head){external.push_back(source);break;}
  }
  if(!external.empty()){
   reveal("external",y);
   auto*box=panel(pane_,12,y,width-24,group_height,"external");label(box,fresh_?"External":"External - status unavailable",8,6,width-40,28);const int sw=(width-56)/4;
   for(std::size_t i=0;i<external.size();++i){auto*card=panel(box,8+int(i)*(sw+4),42,sw,154,"source:"+external[i].value("id",""));source_card(card,external[i],head,sw,154,external[i].value("name",external[i].value("head","")));}
   y+=212;
  }
  if(units.empty()&&y==0)label(pane_,picker_?"No filament sources available":"No ACE units registered",12,0,width-24,28);
  fn<void(*)(void*)>(lv_obj_update_layout)(pane_);
  // Avoid canceling the native ease-out scroll on an unrelated refresh.
  if(scroll!=fn<int(*)(void*)>(lv_obj_get_scroll_y)(pane_))
   fn<void(*)(void*,int,int)>(lv_obj_scroll_to_y)(pane_,scroll,animate_reveal?1:0);
  reveal_group_.clear();
 }
private:
 template<class F>static F fn(std::uintptr_t a){return lv::fn<F>(a);}
 static bool valid(void*p){return p&&fn<bool(*)(void*)>(lv_obj_is_valid)(p);}
 void fit_open_lists(){
  // Vendor dropdowns are reparented to the screen and positioned against its
  // edges. Keep our selectors inside the content, below the dialog actions.
  fn<void(*)(void*)>(lv_obj_update_layout)(pane_);
  std::int16_t bounds[4];fn<void(*)(void*,void*)>(lv_obj_get_coords)(pane_,bounds);
  const int left=bounds[0]+4,top=bounds[1]+38,right=bounds[2]-4,bottom=bounds[3]-4;
  if(right<=left||bottom<=top)return;
  for(const auto&binding:bindings_){
   if(binding.action!="adopt-all-slots"&&binding.action.compare(0,11,"adopt-slot:")!=0&&binding.action!="appearance-dropdown"&&binding.action!="material-dropdown"&&binding.action!="profile-dropdown"&&binding.action.compare(0,14,"slot-dropdown:")!=0)continue;
   auto*object=binding.object;if(!valid(object)||!fn<bool(*)(void*)>(lv_dropdown_is_open)(object))continue;
   auto*list=fn<void*(*)(void*)>(lv_dropdown_get_list)(object);if(!valid(list)||list==object)continue;
   fn<void(*)(void*)>(lv_obj_update_layout)(list);
   std::int16_t box[4];fn<void(*)(void*,void*)>(lv_obj_get_coords)(list,box);
   const int w=std::min(int(box[2]-box[0]+1),right-left+1),h=std::min(int(box[3]-box[1]+1),bottom-top+1);
   const int x=std::max(left,std::min(int(box[0]),right-w+1)),y=std::max(top,std::min(int(box[1]),bottom-h+1));
   if(x!=box[0]||y!=box[1]||w!=box[2]-box[0]+1||h!=box[3]-box[1]+1){
    auto*parent=fn<void*(*)(void*)>(lv_obj_get_parent)(list);std::int16_t origin[4];fn<void(*)(void*,void*)>(lv_obj_get_content_coords)(parent,origin);
    fn<void(*)(void*,int,int)>(lv_obj_set_size)(list,w,h);
    fn<void(*)(void*,int,int)>(lv_obj_set_pos)(list,x-origin[0],y-origin[1]);
   }
  }
 }
 void retire_widgets(){tree_.retire([this](void*object){if(object==slot_menu_object_)slot_menu_object_=nullptr;});}
 void*widget(void*parent,std::uintptr_t factory,const std::string&key){return tree_.widget(parent,factory,key);}
 static std::string position_key(int x,int y){return KeyedTree::position_key(x,y);}
 static void enabled(void*object,bool enable){fn<void(*)(void*,unsigned)>(enable?lv_obj_clear_state:lv_obj_add_state)(object,128);}
 void dropdown(void*object,const std::string&options,unsigned selected){
  auto&entry=tree_.record(object);
  if(entry.options!=options){
   if(fn<bool(*)(void*)>(lv_dropdown_is_open)(object)){fn<void(*)(void*)>(lv_dropdown_close)(object);if(choice_armed_==object)choice_armed_=nullptr;}
   fn<void(*)(void*,const char*)>(lv_dropdown_set_options)(object,options.c_str());entry.options=options;
  }
  if(fn<unsigned(*)(void*)>(lv_dropdown_get_selected)(object)!=selected)fn<void(*)(void*,unsigned)>(lv_dropdown_set_selected)(object,selected);
 }
 static void rect(void*p,int x,int y,int w,int h){fn<void(*)(void*,int,int)>(lv_obj_set_size)(p,w,h);fn<void(*)(void*,int,int,int)>(lv_obj_align)(p,1,x,y);}
 void style(void*p,std::uintptr_t address,unsigned selector=0){
  // The pane is not a keyed widget; every other widget attaches each style once.
  if(p!=pane_)tree_.style(p,address,selector);
  else fn<void(*)(void*,const void*,unsigned)>(lv_obj_add_style)(p,reinterpret_cast<void*>(address),selector);
 }
 void bind(void*p,const std::string&id){
  for(auto&binding:bindings_)if(binding.object==p){binding.action=id;binding.generation=generation_;return;}
  Binding binding;binding.owner=this;binding.object=p;binding.generation=generation_;binding.action=id;bindings_.push_back(std::move(binding));auto*b=&bindings_.back();
  if(!fn<void*(*)(void*,void(*)(void*),int,void*)>(lv_obj_add_event_cb)(p,&event,0,b)){
   bindings_.pop_back();throw std::runtime_error("ACE content callback allocation failed");
  }
 }
 void*panel(void*parent,int x,int y,int w,int h,const std::string&key=""){auto*p=widget(parent,lv_obj_create,"panel:"+(key.empty()?position_key(x,y):key));if(!p)throw std::runtime_error("ACE content allocation failed");style(p,0x463c908);fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(p,16);rect(p,x,y,w,h);return p;}
 void*label(void*parent,const std::string&t,int x,int y,int w,int h){auto*p=widget(parent,lv_label_create,position_key(x,y));if(!p)throw std::runtime_error("ACE label allocation failed");fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(p,reinterpret_cast<void*>(MyriadPro_Regular_16),0);fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(p,lv::theme::text,0);tree_.text(p,t);rect(p,x,y,w,h);return p;}
 void header_title(const std::string&text,int x,int y,int width,int height=28){
  auto*object=label(pane_,text,x,y,width,height);
  // Names remain bound to their full IDs; only the one-line title is elided.
  // Wrapping here would put text underneath the header actions/body.
  fn<void(*)(void*,int)>(lv_label_set_long_mode)(object,1);
 }
 void*button(void*parent,const std::string&id,const std::string&t,int x,int y,int w,int h,bool enabled=true){auto*p=widget(parent,lv_btn_create,id+":"+position_key(x,y));if(!p)throw std::runtime_error("ACE button allocation failed");style(p,0x463c8e8);style(p,0x463c8f8,0x20);rect(p,x,y,w,h);label(p,t,6,4,w-12,h-8);center_button_caption(p,fn<void*(*)(void*,int)>(lv_obj_get_child)(p,0),t);bind(p,id);StockAceFilaments::enabled(p,!((!fresh_&&id!="unit-back"&&id!="slot-cancel"&&id!="adopt-cancel"&&id!="adopt-status"&&id!="source-back"&&id!="picker-close"&&id!="picker-back")||!enabled));return p;}
 void appearance_tiles(void*parent,const Json&identity,int width,int height,bool circular=false,int inset=0){
  const auto tiles=filament_appearance_tiles(identity,width-2*inset,height-2*inset);
  if(tiles.empty())return;
  if(circular){
   auto*mask=panel(parent,inset,inset,width-2*inset,height-2*inset,"appearance-mask");
   stock_dialog_backdrop(mask);fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(mask,2);
   clip_appearance(mask,32767);parent=mask;width-=2*inset;height-=2*inset;
  }else clip_appearance(parent);
  for(const auto&t:tiles){
   auto*tile=panel(parent,t.x,t.y,t.w,t.h);
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(tile,t.colour,0);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(tile,255,0);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_radius)(tile,0,0);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_border_width)(tile,0,0);
   fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(tile,2);
  }
 }
 void source_card(void*card,const Json&s,const std::string&head,int width,int height,const std::string&title){
  auto identity=s.value("identity",Json::object());
  const bool ace_empty=ace_source(s)&&s.value("present",Json())==Json(false);
  bool empty=ace_empty,loaded=false,corrective_unload=false,loadable_head=false,swap_head=false;
  for(const auto&h:snapshot_.value("heads",Json::array()))if(h.value("id","")==s.value("head","")){
   const auto state=h.value("loaded",Json::object());
   loaded=state.value("state","")=="loaded"&&state.value("source","")==s.value("id","");
   corrective_unload=state.value("state","")=="in_transit"&&state.value("unload_review_source","")==s.value("id","");
   loadable_head=state.value("state","")=="empty"||
    (state.value("state","")=="in_transit"&&state.value("load_allowed",false));
   // A head loaded from another ACE slot swaps to this one (openACE unloads, then loads).
   swap_head=ace_source(s)&&ModePolicy::swap(state,s.value("id",""));
  }
  if(external_source(s)){
   // Configured defaults are useful in the loading editor, but they are not
   // evidence of the filament physically present in a standalone head.
   identity=Json::object();
   for(const auto&h:snapshot_.value("heads",Json::array()))if(h.value("id","")==s.value("head","")){
    const auto state=h.value("loaded",Json::object());empty=state.value("state","")=="empty";
    if(loaded)identity=state.value("identity",Json::object());
   }
  }
  if(empty)identity=Json::object();
  label(card,title,6,4,width-12,24);
  std::uint32_t rgb=0;
  const auto*asset=stock_white_filament_asset();
  if(asset&&stock_rgb(identity_display_text(identity,"color",""),rgb)){
   auto*colour=widget(card,lv_img_create,"swatch");
   if(!colour)throw std::runtime_error("Filament swatch allocation failed");
   fn<void(*)(void*,const void*)>(lv_img_set_src)(colour,asset);
   // Keep the native stock swatch size; the vendor image renderer clips
   // the transformed image in this parent when zoomed to half size.
   rect(colour,(width-83)/2,28,83,83);
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_img_recolor)(colour,rgb,0);
   fn<void(*)(void*,unsigned char,unsigned)>(lv_obj_set_style_img_recolor_opa)(colour,255,0);
   fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(colour,2);
   // Verified stock asset: 83x83, nonzero alpha at [6,6]..[76,76].
   appearance_tiles(colour,identity,83,83,true,6);
  }else{
   auto*circle=panel(card,(width-64)/2,32,64,64);
   // The outline is decoration, just like the image swatch above. Let taps
   // reach the source card so unknown and empty identities remain selectable.
   fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(circle,2);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_radius)(circle,32,0);
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_border_color)(circle,0xff999999U,0);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_border_width)(circle,2,0);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(circle,0,0);
   if(!empty)label(card,"?",(width-12)/2,52,12,24);
  }
  const bool external=external_source(s);
  label(card,ace_empty?"Empty":empty?"":identity.empty()?"Unknown filament":identity_display_text(identity,"brand","Unknown brand")+(external?"":" "+identity.value("material","Unknown")),6,112,width-12,20);
  const auto assigned=s.value("head","");std::string target="Unassigned";
  if(assigned.size()==2&&assigned[0]=='h'&&assigned[1]>='0'&&assigned[1]<='3')target=head_label(assigned);
  if(empty&&external&&!picker_)button(card,"load-source:"+s.value("id",""),"Load",6,height-40,width-12,34,s.value("available",false));
  // Filament the head sensor sees but nobody recorded (HEAD-LOADED, unknown
  // material): Unload on the card. An ACE-fed head unloads through openACE.
  else if(loaded&&external&&!picker_&&identity.empty())button(card,"unload-source:"+s.value("id",""),"Unload",6,height-40,width-12,34,fresh_);
  // External cards already name their physical head in the title. Use the
  // second line for material so longer brand/material pairs are not clipped.
  // A slot openACE left just behind the hub says so; the source of a head is
  // described by that head instead.
  else label(card,external?(identity.empty()?"":identity.value("material","Unknown")):s.value("at_hub",false)&&!loaded?"Waiting at hub":target,6,height-22,width-12,20);
  std::string click="menu:"+s.value("id","");bool eligible=true;
  if(picker_){const auto choices=snapshot_.value("picker_choices",Json::object()).value(s.value("id",""),Json::array());eligible=!choices.empty();click=choices.size()==1?"choose:"+choices[0].value("id",""):"route-source:"+s.value("id","");}
  bind(card,click);
  enabled(card,fresh_&&eligible);
  fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_opa)(card,(picker_?eligible:head.empty()||assigned==head)?255:100,0);
  if(!picker_&&slot_menu_==s.value("id","")){
   auto*menu=panel(card,2,2,width-4,height-4);
   // Observe deletion when changing views: LVGL may reuse this address for
   // another widget before the next menu opens. Validity alone is insufficient.
   bind(menu,"");slot_menu_object_=menu;fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(menu,1);stock_dialog_backdrop(menu);
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(menu,lv::theme::panel,0);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(menu,255,0);
   button(menu,"edit:"+slot_menu_,"Edit",4,4,width-12,40);
   const bool ready=!assigned.empty();
   const bool unload=loaded||corrective_unload;
   const bool load=s.value("available",false)&&(external?empty:(loadable_head||swap_head));
   const int motion_width=load&&unload?(width-16)/2:width-12;
   if(load)button(menu,"load-source:"+slot_menu_,"Load",4,50,motion_width,40,ready);
   if(unload)button(menu,"unload-source:"+slot_menu_,"Unload",load?motion_width+8:4,50,motion_width,40,ready);
   button(menu,"menu-close","Cancel",4,96,width-12,40);
  }
 }
 bool load_position_ready()const{
  return !loading_||!mode_of(snapshot_).standalone()||snapshot_.value("filament_position",Json::object()).value("ready",true);
 }
 std::string load_temperature_notice()const{
  if(!loading_||!mode_of(snapshot_).standalone()||!source_editor_.is_object())return "";
  const auto original=source_editor_.value("identity",Json::object()),draft=draft_identity();
  for(const auto*key:{"material","nozzle_temp","nozzle_temp_min","nozzle_temp_max"})
   if(original.value(key,Json())!=draft.value(key,Json()))return "Load temperature will be recalculated for the selected material.";
  const auto head=source_editor_.value("head","");
  for(const auto&plan:snapshot_.value("procedures",Json::array()))
   if(plan.value("head","")==head&&plan.value("action","")=="load"&&plan.value("source","")==source_editor_.value("id",""))
    return plan.value("temperature_description","");
  return snapshot_.value("procedure_errors",Json::object()).value(head+":load","");
 }
 bool source_editor_valid()const{
  // The draft stays usable when the source changes elsewhere; Save writes it.
  return source_editor_.is_object()&&fresh_&&mode_of(snapshot_).filament_edit(source_editor_.value("head","")).allowed;
 }
 unsigned brands_per_page()const{return 3*unsigned(std::max(3,(height_-106)/48));}
 void render_brand(int width,const std::string&selected,bool editable){
  auto*p=button(pane_,"source-brand",selected,156,44,width-168,46,editable);
  auto*caption=fn<void*(*)(void*,int)>(lv_obj_get_child)(p,0);
  fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(caption,reinterpret_cast<void*>(MyriadPro_Regular_20),0);
  fn<void(*)(void*,int,int)>(lv_obj_set_size)(caption,width-180,26);
  fn<void(*)(void*,int,int,int)>(lv_obj_align)(caption,1,0,10);
  fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_text_align)(caption,0,0);
 }
 void render_brand_picker(int width){
  header_title("Select brand",12,2,width-150);
  header_action("source-back","BACK",width-112,100,true);
  auto*rule=panel(pane_,12,34,width-24,1);stock_dialog_backdrop(rule);
  fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(rule,lv::theme::rule,0);
  fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(rule,255,0);
  const unsigned count=brands_per_page(),pages=std::max(1U,unsigned((brand_options_.size()+count-1)/count));
  brand_page_=std::min(brand_page_,pages-1);
  const int cell=(width-40)/3;
  for(unsigned n=0;n<count&&brand_page_*count+n<brand_options_.size();++n){
   const auto&name=brand_options_[brand_page_*count+n];
   auto caption=name;if(caption.size()>18){const auto space=caption.rfind(' ',18);if(space!=std::string::npos)caption[space]='\n';}
   auto*p=button(pane_,"source-brand-choice:"+name,caption,12+(n%3)*(cell+8),44+(n/3)*48,cell,42,!identity_busy_&&source_editor_valid());
   const bool selected=name==identity_display_text(draft_identity(),"brand","Generic");
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(p,selected?0xffbf4900U:0xff53555aU,0);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(p,255,0);
  }
  const int bottom=height_-62;
  button(pane_,"source-brand-prev","Previous",12,bottom,150,38,brand_page_>0);
  label(pane_,std::to_string(brand_page_+1)+" / "+std::to_string(pages),width/2-36,bottom+6,72,26);
  button(pane_,"source-brand-next","Next",width-162,bottom,150,38,brand_page_+1<pages);
 }
 void render_material_preview(int width){
  label(pane_,"Material selection - preview",12,0,width-24,28);
  label(pane_,"Current: "+draft_identity().value("material","Unknown"),12,34,width-24,28);
  label(pane_,"Example choices only. Material/profile changes are not connected yet.",12,68,width-24,48);
  const char*examples[]={"PLA","PETG","ABS","ASA","TPU","PA","PC"};
  const int cell=(width-32)/3;
  for(int i=0;i<7;++i)button(pane_,"material-preview-choice",examples[i],12+(i%3)*(cell+4),124+(i/3)*48,cell,40,false);
  button(pane_,"source-back","Back to filament settings",12,280,300,38);
 }
 void picker_header(int width){
  header_action("picker-close","CANCEL",width-140,128,true);
  auto*rule=panel(pane_,12,34,width-24,1);stock_dialog_backdrop(rule);
  fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(rule,lv::theme::rule,0);
  fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(rule,255,0);
 }
 void header_action(const std::string&id,const std::string&text,int x,int width,bool enabled){
  auto*object=widget(pane_,lv_obj_create,"action:"+id);if(!object)throw std::runtime_error("Header action allocation failed");
  stock_dialog_backdrop(object);rect(object,x,0,width,34);bind(object,id);
  label(object,text,4,2,width-8,26);
  auto*caption=fn<void*(*)(void*,int)>(lv_obj_get_child)(object,0);
  fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(caption,reinterpret_cast<void*>(MyriadPro_Bold_20),0);
  fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_text_align)(caption,2,0);
  StockAceFilaments::enabled(object,enabled);if(!enabled){fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(caption,lv::theme::muted,0);}
 }
 void header_rule(int width,int y){
  auto*rule=panel(pane_,12,y,width-24,1);stock_dialog_backdrop(rule);
  fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(rule,0xff55575aU,0);
  fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(rule,255,0);
 }
 void sun(void*parent,int x,int y,std::uint32_t colour){
  const int parts[][4]={{6,6,8,8},{9,0,2,4},{9,16,2,4},{0,9,4,2},{16,9,4,2},{2,2,3,3},{15,2,3,3},{2,15,3,3},{15,15,3,3}};
  for(unsigned i=0;i<9;++i){auto*p=panel(parent,x+parts[i][0],y+parts[i][1],parts[i][2],parts[i][3]);stock_dialog_backdrop(p);
   fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(p,2);
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(p,colour,0);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(p,255,0);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_radius)(p,i?0:4,0);
  }
 }
 void render_dryer(int width){
  std::string name=dryer_unit_;for(const auto&unit:snapshot_.value("units",Json::array()))if(unit.value("id","")==dryer_unit_)name=ace_unit_title(unit,dryer_unit_);
  const auto data=dryer_status(dryer_unit_);const auto state=data.value("state","unknown");
  const std::string title="Dryer";
  const bool can_start=dryer_start_applicable(),can_stop=dryer_stop_applicable();
  const bool has_action=can_start||can_stop;
  header_title(name+" - "+title,12,2,width-(has_action?244:140));
  header_action("dryer-close","CLOSE",width-(has_action?220:112),100,true);
  if(can_stop)header_action("dryer-stop","STOP",width-112,100,true);
  else if(can_start)header_action("dryer-start","START",width-112,100,dryer_start_ready());
  auto*rule=panel(pane_,12,34,width-24,1);stock_dialog_backdrop(rule);
  fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(rule,lv::theme::rule,0);fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(rule,255,0);
  auto number=[&data](const char*key){const auto value=data.value(key,Json());return value.is_number()?std::to_string(int(value.get<double>())):std::string("--");};
  const bool compact=data.value("native_openace",false);
  const bool show_humidity=data.value("humidity_percent",Json()).is_number();
  if(show_humidity)label(pane_,"Humidity: "+number("humidity_percent")+" %",12,44,width/2-24,28);
  const auto target=state=="stop"?std::string("off"):number("target_c")+" C";
  label(pane_,"Temperature: "+number("temperature_c")+" C / "+target,show_humidity?width/2:12,44,width/2-12,28);
  const std::string status=state=="keeping"?"Drying":state=="starting"?"Starting":state=="stopping"?"Stopping":state=="stop"?"":state=="ptc_error"?"Dryer heater fault":state=="ntc_error"?"Dryer temperature sensor fault":state=="error"?"Dryer fault":"Status unavailable";
  if(!status.empty())label(pane_,status,12,78,width-24,24);
  if(state=="keeping"||state=="starting"||state=="stopping"){
   const bool feeding=data.value("policy",Json::object()).value("feeding",false);
   label(pane_,dryer_countdown(data)+" left"+(feeding?" / Reduced while printing":""),12,104,width-24,24);
  }
  int notice_y=254;
  if(can_start&&data.contains("policy")){
   const auto policy=data.value("policy",Json());
   const auto profile=dryer_profile(data,dryer_material_);
   if(!profile.is_null()){
    const auto material=profile.at("material").get<std::string>();
    const auto choices=policy.value("choices",Json::array());
    label(pane_,"Profile:",12,91,100,28);
    button(pane_,"dryer-choose-profile",
     material+" "+std::to_string(profile.at("effective").get<int>())+" C",118,81,138,44,!choices.empty());
    label(pane_,"Duration:",12,145,100,28);
    button(pane_,"dryer-duration",dryer_time(dryer_duration(profile)),118,135,138,44,bool(dryer_input));
    if(dryer_choose_profile_){
     int index=0;
     for(const auto&option:choices){
      if(!option.is_object())continue;
      const auto token=option.value("material",Json());
      if(!token.is_string())continue;
      const auto candidate=dryer_profile(data,token.get<std::string>());
      if(candidate.is_null())continue;
      const int column=(width-32)/4;
      button(pane_,"dryer-profile:"+token.get<std::string>(),
        token.get<std::string>()+" "+std::to_string(candidate.at("effective").get<int>())+" C",
        12+(index%4)*column,188+(index/4)*42,column-6,38);
      if(++index==8)break;
     }
     notice_y=188+((index+3)/4)*42;
    }
   }else label(pane_,"No drying profile is available. Check the loaded materials.",12,128,width-24,48);
  }else if(!data.contains("policy")&&(!compact||can_start)){
   label(pane_,"New target",12,150,132,28);button(pane_,"dryer-target",dryer_temperature_?std::to_string(dryer_temperature_)+" C":"Set target",156,140,168,44,dryer_available()&&bool(dryer_input));
   label(pane_,"Duration",width/2+12,150,100,28);button(pane_,"dryer-duration",dryer_minutes_?dryer_time(dryer_minutes_):"Set hours",width-172,140,160,44,dryer_available()&&bool(dryer_input));
  }
  auto receipt=dryer_result?dryer_result(dryer_unit_):Json::object();
  if(receipt.empty())receipt=snapshot_.value("dryer_operations",Json::object()).value(dryer_unit_,Json::object());
  if(receipt.value("session",Json())!=snapshot_.value("dryer_session",Json())
    ||receipt.value("unit_session",Json())!=data.value("session",Json()))receipt=Json::object();
  const auto result=receipt.value("result",Json::object());const auto outcome=result.value("state","");
  std::string notice=!dryer_available()?"Dryer control unavailable for this unit.":outcome=="acknowledged"||outcome=="pending"?"":result.value("reason","");
  if(!notice.empty())label(pane_,notice,12,notice_y,width-24,48);
 }
 void bind_initial_editor_readback(const Json&data){
  if(!source_editor_.is_object()||!source_context_.is_object()||
     !mode_of(source_context_).openace()||!source_context_.value("openace_editor_supported",false)||
     source_context_.contains("openace_editor")||!data.contains("openace_editor")||!data.value("fresh",false)||
     !data.value("capabilities",Json::object()).value("save_identity",false))return;
  // The first contextual read enriches the same draft only. An actual owner,
  // configuration, identity or print change still requires reopening.
  for(const auto*key:{"owner","session","ace_config_revision","openace_editor_revision","job"})
   if(data.value(key,Json())!=source_context_.value(key,Json()))return;
  Json selected;
  for(const auto&source:data.value("sources",Json::array()))if(source.value("id","")==source_editor_.value("id","")){
   if(selected.is_object())return;
   for(const auto*key:{"kind","head","unit","slot","accepted_identity"})
    if(source.value(key,Json())!=source_editor_.value(key,Json()))return;
   selected=source;
  }
  if(selected.is_object()){source_editor_=std::move(selected);source_context_=data;}
 }
 void render_source(int width){
  if(brand_picker_){render_brand_picker(width);return;}
  if(material_preview_){render_material_preview(width);return;}
  const auto identity=draft_identity();
  std::string title=source_editor_.value("name",source_editor_.value("id",""));
  if(ace_source(source_editor_)){
   for(const auto&unit:snapshot_.value("units",Json::array()))if(unit.value("id","")==source_editor_.value("unit",""))title=ace_unit_title(unit,unit.value("id",""))+" - "+title;
  }else title="External - "+title;
  if(loading_)title="Load filament - "+source_editor_.value("name","");
  header_title(title,12,2,width-244);
  auto*rule=panel(pane_,12,34,width-24,1);stock_dialog_backdrop(rule);
  fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(rule,lv::theme::rule,0);
  fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(rule,255,0);
  const bool waiting_for_editor=snapshot_.value("openace_editor_supported",false)&&!snapshot_.contains("openace_editor");
  const bool editable=!identity_busy_&&!waiting_for_editor&&source_editor_valid();
  label(pane_,"Brand",12,56,136,28);
  label(pane_,"Material",12,112,136,28);
  label(pane_,"Colour",12,168,136,28);
  render_brand(width,identity_display_text(identity,"brand","Generic"),editable);
  auto*materials=widget(pane_,lv_dropdown_create,"material");
  if(!materials)throw std::runtime_error("Material selector allocation failed");
  style(materials,0x463c8e8);rect(materials,156,100,width-168,46);
  fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(materials,reinterpret_cast<void*>(MyriadPro_Regular_20),0);
  fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(materials,reinterpret_cast<void*>(lv_font_montserrat_14),0x20000);
  fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_pad_top)(materials,10,0);
  fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(materials,lv::theme::text,0);
  material_options_.clear();
  for(const auto&name:snapshot_.value("materials",Json::array({"PLA","PETG","ABS","ASA","TPU","PA","PC"})))if(name.is_string())material_options_.push_back(name.get<std::string>());
  const auto current=identity.value("material","");
  if(std::find(material_options_.begin(),material_options_.end(),current)==material_options_.end())material_options_.push_back(current);
  unsigned selected=0;std::string options;
  for(unsigned i=0;i<material_options_.size();++i){if(i)options+="\n";options+=material_options_[i];if(material_options_[i]==current)selected=i;}
  dropdown(materials,options,selected);
  bind(materials,"material-dropdown");enabled(materials,editable);
  const auto colour_text=source_colour_.empty()?identity_display_text(identity,"color",""):source_colour_;
  label(pane_,colour_text,256,168,width-268,28);
  auto*swatch=panel(pane_,156,156,88,48);std::uint32_t colour=lv::theme::muted;
  stock_rgb(source_colour_.empty()?identity_display_text(identity,"color",""):source_colour_,colour);
  fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(swatch,colour,0);
  fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(swatch,255,0);
  fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(swatch,2);
  bind(swatch,"source-colour");
  appearance_tiles(swatch,identity,88,48);
  enabled(swatch,editable);
  const bool appearance_supported=mode_of(snapshot_).standalone();
  if(appearance_supported){
   label(pane_,"Appearance",12,224,136,28);
   auto*appearance=widget(pane_,lv_dropdown_create,"appearance");
   style(appearance,0x463c8e8);rect(appearance,156,212,width-168,46);
   fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(appearance,reinterpret_cast<void*>(MyriadPro_Regular_20),0);
   fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(appearance,reinterpret_cast<void*>(lv_font_montserrat_14),0x20000);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_pad_top)(appearance,10,0);
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(appearance,lv::theme::text,0);
   const auto a=identity_display_text(identity,"appearance","standard");
   dropdown(appearance,"Standard\nTranslucent\nGradient\nCo-extrusion",a=="translucent"?1:a=="gradient"?2:a=="co-extrusion"?3:0);
   bind(appearance,"appearance-dropdown");enabled(appearance,editable);
  }
  // Gradient and Co-extrusion: one 56 x 48 swatch per extra colour (tap to
  // pick it again), "+" while another is allowed, "Remove" for the last one
  // while more than one remains.
  const bool palette_visible=palette_supported()&&palette_appearance(identity);
  if(palette_visible){
   const auto palette=identity.value("additional_colors",Json::array());
   const auto limit=filament_extra_colour_limit(identity.value("appearance","standard"));
   label(pane_,"Extra colours",12,280,136,28);
   int x=156;
   for(unsigned index=0;index<palette.size();++index,x+=64){
    auto*swatch=panel(pane_,x,268,56,48,"extra-swatch:"+std::to_string(index));std::uint32_t colour=lv::theme::muted;
    stock_rgb(additional_colour(index),colour);
    fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(swatch,colour,0);
    fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(swatch,255,0);
    fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(swatch,2);
    bind(swatch,"extra-colour:"+std::to_string(index));enabled(swatch,editable);
   }
   if(palette.size()<limit){button(pane_,"extra-colour:"+std::to_string(palette.size()),"+",x,268,56,48,editable);x+=64;}
   if(palette.size()>1)button(pane_,"remove-extra-colour","Remove",x,268,96,48,editable);
  }
  const int appearance_offset=(appearance_supported?56:0)+(palette_visible?56:0);
  profile_options_.clear();
  if(mode_of(snapshot_).standalone())for(const auto&profile:snapshot_.value("filament_catalogue",Json::array()))if(profile.is_object()&&profile.contains("identity"))profile_options_.push_back(profile);
  if(!profile_options_.empty()){
   label(pane_,"Profile",12,224+appearance_offset,136,28);
   auto*profiles=widget(pane_,lv_dropdown_create,"profile");if(!profiles)throw std::runtime_error("Profile selector allocation failed");
   style(profiles,0x463c8e8);rect(profiles,156,212+appearance_offset,width-168,46);
   fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(profiles,reinterpret_cast<void*>(MyriadPro_Regular_20),0);
   fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(profiles,reinterpret_cast<void*>(lv_font_montserrat_14),0x20000);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_pad_top)(profiles,10,0);
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(profiles,lv::theme::text,0);
   std::string names="Custom";unsigned selected_profile=0;
   for(unsigned i=0;i<profile_options_.size();++i){names+="\n"+profile_options_[i].value("name","");if(profile_options_[i].value("name","")==profile_name_)selected_profile=i+1;}
   dropdown(profiles,names,selected_profile);
   bind(profiles,"profile-dropdown");style_list(profiles);enabled(profiles,editable);
  }

  auto notice=!fresh_?std::string("Printer status unavailable."):!source_editor_valid()?filament_identity_reason(snapshot_,source_editor_.value("head","")):load_position_ready()?source_notice_:snapshot_.value("filament_position",Json::object()).value("reason","Printer position is unavailable.");
  if(fresh_&&!snapshot_.value("capabilities",Json::object()).value("save_identity",false))
   notice=waiting_for_editor?"Reading filament settings...":"Filament settings cannot be saved on this printer.";
  if(fresh_&&source_editor_valid()&&load_position_ready()){
   const auto temperature=load_temperature_notice();
   if(!temperature.empty()){if(!notice.empty())notice+="\n";notice+=temperature;}
  }
  if(!loading_&&draft_identity()!=source_editor_.value("identity",Json::object())){
   if(!notice.empty())notice+="\n";
   notice+="Back discards unsaved changes.";
  }
  const bool temperature_editor=mode_of(snapshot_).openace();
  if(temperature_editor){
   label(pane_,"Load temp",12,224+appearance_offset,136,28);
   const auto identity=draft_identity();
   const double temperature=identity.value("nozzle_temp",double(filament_default_temperature(identity.value("material",""))));
   const auto caption=temperature>0?std::to_string(int(temperature))+(identity.contains("nozzle_temp")?" C":" C (default)"):"Set temperature";
   button(pane_,"source-temperature",caption,156,212+appearance_offset,width-168,46,editable&&bool(filament_temperature_input));
  }
  const int notice_y=profile_options_.empty()&&!temperature_editor?220+appearance_offset:264+appearance_offset;
  auto*notice_label=label(pane_,notice,12,notice_y,width-24,std::max(20,fn<int(*)(void*)>(lv_obj_get_content_height)(pane_)-notice_y-8));
  fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(notice_label,reinterpret_cast<void*>(lv_font_montserrat_14),0);
  fn<void(*)(void*,int)>(lv_label_set_long_mode)(notice_label,0);
  header_action("source-back","BACK",width-232,112,true);
  header_action("source-save",loading_?"NEXT":"SAVE",width-112,100,identity_ready());
 }
 bool adopted_unit_available()const{
  const auto&op=adoption_.operation();
  if(!fresh_||!op.is_object()||op.value("state","")!="complete"||
     snapshot_.value("owner","")!=op.value("owner","")||snapshot_.value("session","")!=op.value("session",""))return false;
  const auto id=adoption_.candidate().value("logical_name","");if(id.empty())return false;
  unsigned count=0;for(const auto&unit:snapshot_.value("units",Json::array()))if(unit.value("id","")==id)++count;
  return count==1;
 }
 std::vector<std::string> adoption_heads()const{
  const auto heads=snapshot_.value("openace_editor",Json::object()).value("heads",Json::object());
  std::vector<std::string> ids;
  for(const auto*id:{"h0","h1","h2","h3"})if(heads.contains(id))ids.emplace_back(id);
  return ids;
 }
 void unit_name_button(const std::string&id,const std::string&name,int width,bool ready){
  auto*control=button(pane_,id,name,12,0,width-264,46,ready);
  auto*caption=fn<void*(*)(void*,int)>(lv_obj_get_child)(control,0);
  fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(caption,reinterpret_cast<void*>(MyriadPro_Bold_20),0);
  fn<void(*)(void*,int)>(lv_label_set_long_mode)(caption,1);
 }
 void style_head_dropdown(void*choice,int x,int y,int width,bool changed){
  style(choice,0x463c8e8);rect(choice,x,y,width,42);
  fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_border_width)(choice,changed?3:0,0);
  fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_border_color)(choice,0xffff8b45U,0);
  fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(choice,changed?0xff693c2cU:0xff505256U,0);
  fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(choice,reinterpret_cast<void*>(lv_font_montserrat_14),0);
  fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_pad_top)(choice,12,0);
  fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(choice,lv::theme::text,0);
 }
 void render_adoption(int width){
  const auto&candidate=adoption_.candidate();const auto&op=adoption_.operation();
  if(adoption_.atomic()){
   const bool ready=adoption_.can_confirm(snapshot_);
   const auto name=adoption_.settings().value("name","");
   const auto title=candidate.value("name","ACE unit");
   unit_name_button("adopt-name",name.empty()?title:title+" - "+name,width,ready);
   header_rule(width,50);
   const auto heads=adoption_heads();
   const auto&slots=adoption_.settings().at("slots");
   auto*bulk=widget(pane_,lv_dropdown_create,"adopt-all-slots");
   style_head_dropdown(bulk,12,60,260,false);
   std::string bulk_options="All slots to one head";
   for(const auto&head:heads)bulk_options+="\n"+head_label(head);
   dropdown(bulk,bulk_options,0);
   bind(bulk,"adopt-all-slots");enabled(bulk,ready&&!heads.empty());
   button(pane_,"adopt-distribute","Auto-distribute",280,60,200,38,ready&&heads.size()>=slots.size());
   std::string options;
   for(const auto&head:heads)options+=head_label(head)+"\n";
   options+="Unassigned";
   const int slot_width=(width-40)/int(slots.size());
   for(unsigned index=0;index<slots.size();++index){
    const auto slot=std::to_string(index);
    const int x=12+int(index)*(slot_width+4);
    const auto letter=candidate.value("unit_letter","");
    label(pane_,letter.empty()?ace_slot_title(Json::object(),int(index)):letter+std::to_string(index+1),x,109,slot_width,24);
    auto*choice=widget(pane_,lv_dropdown_create,"adopt-slot:"+slot);
    if(!choice)continue;
    style_head_dropdown(choice,x,134,slot_width,!slots[index].at("head").is_null());
    const auto head=slots[index].value("head",Json());
    const auto assigned=head.is_string()?head.get<std::string>():"";
    const auto it=std::find(heads.begin(),heads.end(),assigned);
    dropdown(choice,options,unsigned(it-heads.begin()));
    bind(choice,"adopt-slot:"+slot);enabled(choice,ready);
   }
   if(!ready)label(pane_,op.is_object()?op.value("message",""):adoption_.unavailable(snapshot_),12,190,width-24,55);
   header_action("adopt-cancel",op.is_object()?"BACK":"CANCEL",width-248,112,true);
   header_action("adopt-confirm","ADOPT",width-128,116,ready&&bool(adopt_configured));
   return;
  }
  const bool replacement=candidate.value("action","")=="accept_replacement";
  header_title(std::string(replacement?"Replace ":"Adopt ")+candidate.value("name","new ACE unit")+"?",12,8,width-260);
  label(pane_,candidate.value("device_label","Device identity unavailable"),12,60,width-24,52);
  label(pane_,op.is_null()?(adoption_.can_confirm(snapshot_)?(replacement?"Accept the observed device for this unit. Review filament and recovery status before use.":"Register this unit, then review its slot assignments."):adoption_.unavailable(snapshot_)):op.value("message","Waiting for unit status."),12,120,width-24,52);
  const int active=op.is_null()?-1:op.value("state","")=="complete"?1:0;
  for(int i=0;i<2;++i){
   label(pane_,i==0?(replacement?"1. Accept replacement identity":"1. Register and verify ACE unit"):(replacement?"2. Review filament and recovery status":"2. Review slot assignments"),12,180+i*30,width-24,28);
   auto*p=widget(pane_,lv_label_create,position_key(12,180+i*30));
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(p,stage_color(i,active),0);
  }
  header_action("adopt-cancel",op.is_null()?"CANCEL":"BACK",width-248,112,true);
  if(op.is_object()&&op.value("state","")=="complete")
   header_action("adopt-review","SLOTS",width-128,116,adopted_unit_available());
  else header_action("adopt-confirm",replacement?"ACCEPT":"ADOPT",width-128,116,adoption_.can_confirm(snapshot_));
 }
 void render_unit(int width,const std::string&notice){
  mapping_review_=Json();
  const auto unit=unit_preview_.draft();const bool valid_draft=unit_preview_.valid(snapshot_);
  const bool assignments_unchanged=unit_preview_.assignments()==unit_preview_.unit().value("assignments",Json::object());
  const bool name_unchanged=unit.value("name","")==unit_preview_.unit().value("name","");
  const bool edit_routes=valid_draft&&name_unchanged;
  unit_name_button("unit-name",ace_unit_title(unit,unit.value("id","")),width,
   valid_draft&&assignments_unchanged&&snapshot_.value("capabilities",Json::object()).value("save_unit",false));
  header_rule(width,50);
  if(quick_assign_){
   label(pane_,valid_draft?"Assign all four slots to one head":unit_preview_.invalid_reason(snapshot_),12,60,width-24,28);
   int x=12;for(const auto&h:snapshot_.value("heads",Json::array())){
    const auto id=h.value("id","");button(pane_,"all-head:"+id,h.value("name",id),x,88,120,42,valid_draft);x+=128;
   }
   header_action("slot-cancel","CANCEL",width-120,108,true);return;
  }
  const int bottom=std::max(190,fn<int(*)(void*)>(lv_obj_get_height)(pane_)-44);
  if(snapshot_.value("capabilities",Json::object()).value("remove_unit",false)){
  auto*remove=button(pane_,"unit-remove","Remove",width-132,bottom,120,38,valid_draft&&AceUnitPreview::idle(snapshot_));
  fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(remove,0xffa52b2bU,0);
  fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(remove,255,0);
  }
  if(!unit_preview_.slot().empty()){
   auto slot_name=unit_preview_.slot();
   for(const auto&source:snapshot_.value("sources",Json::array()))if(source.value("id","")==slot_name){
    slot_name=source.value("name",slot_name);break;
   }
   label(pane_,"Assign "+slot_name+" to:",12,108,width-24,28);
   int x=12;for(const auto&h:snapshot_.value("heads",Json::array())){
    const auto id=h.value("id","");button(pane_,"assign:"+id,h.value("name",id),x,144,120,38,valid_draft);x+=128;
   }
   button(pane_,"assign:","Unassigned",12,190,160,38,valid_draft);
   button(pane_,"slot-cancel","Cancel",180,190,140,38);
  }else{
   button(pane_,"all-to","All slots to one head",12,60,260,38,edit_routes);
   button(pane_,"distribute","Auto-distribute",280,60,200,38,edit_routes);
   const int sw=(width-40)/4;
   for(int index=0;index<4;++index){Json source;
    for(const auto&s:snapshot_.value("sources",Json::array()))if(s.value("unit","")==unit.value("id","")&&ace_source(s)&&s.value("slot",-1)==index){source=s;break;}
    if(source.is_null())continue;
    const auto id=source.value("id","");auto assigned=unit_preview_.assignments().value(id,"");
    label(pane_,ace_slot_title(source,index),12+index*(sw+4),106,sw,24);
    auto*choice=widget(pane_,lv_dropdown_create,"slot:"+id);
    if(!choice)throw std::runtime_error("Head selector allocation failed");
    const bool changed=assigned!=unit_preview_.unit().at("assignments").value(id,"");
    style_head_dropdown(choice,12+index*(sw+4),134,sw,changed);
    const unsigned selected=assigned.size()==2&&assigned[0]=='h'&&assigned[1]>='0'&&assigned[1]<='3'?unsigned(assigned[1]-'0'):4;
    dropdown(choice,"Head 1\nHead 2\nHead 3\nHead 4\nUnassigned",selected);
    // Opening the list never commits an assignment, including Unassigned.
    bind(choice,"slot-dropdown:"+id);enabled(choice,edit_routes);
   }
  }
  header_action("unit-back","CANCEL",width-240,112,true);
  auto feedback=notice;
  const bool mapping_available=snapshot_.value("capabilities",Json::object()).value("save_assignments",false);
  if(unit_save_pending_)feedback=notice;
  else if(!valid_draft&&feedback.empty())feedback=unit_preview_.invalid_reason(snapshot_);
  else if(!assignments_unchanged&&mapping_available){
   try{
    mapping_review_=unit_tool_map_review(snapshot_,unit);
   }catch(const std::runtime_error&error){feedback=error.what();}
   catch(const std::exception&){feedback="Review current slot assignments before saving.";}
  }else if(!assignments_unchanged&&feedback.empty())feedback="Slot assignment saving is unavailable.";
  if(!feedback.empty())label(pane_,feedback,12,184,width-156,44);
  if(!unit_save_pending_&&unit_preview_.can_refresh(snapshot_))
   header_action("unit-refresh","REFRESH",width-120,108,AceUnitPreview::idle(snapshot_));
  else header_action("unit-save","SAVE",width-120,108,!unit_save_pending_&&fresh_&&valid_draft&&AceUnitPreview::idle(snapshot_)&&((assignments_unchanged&&snapshot_.value("capabilities",Json::object()).value("save_unit",false))||(!assignments_unchanged&&mapping_review_.is_object())));
  if(assignments_unchanged&&!AceAdoption::replacement_candidate(snapshot_,unit.value("id","")).is_null())
   button(pane_,"unit-replace","Review replacement",12,feedback.empty()?bottom:std::max(bottom,232),260,38,valid_draft&&unit_preview_.draft()==unit_preview_.unit()&&AceUnitPreview::idle(snapshot_)&&!adoption_.pending());
 }
 void activate(const std::string&id){
  if(blocked_)return;
  if(picker_){
   if(id=="picker-close"||id=="picker-back"){if(action)action(id=="picker-close"?"close":"source-picker-back");return;}
   if(!fresh_)return;
   const auto choices=snapshot_.value("picker_choices",Json::object());bool allowed=false;
   if(id.compare(0,7,"choose:")==0)for(const auto&list:choices)for(const auto&route:list)if(route.value("id","")==id.substr(7))allowed=true;
   if(id.compare(0,13,"route-source:")==0)allowed=choices.value(id.substr(13),Json::array()).size()>1;
   if(allowed&&action)action(id);
   return;
  }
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
  if(id=="unit-replace"){
   if(!unit_preview_.valid(snapshot_)||unit_preview_.draft()!=unit_preview_.unit()||!AceUnitPreview::idle(snapshot_)||adoption_.pending())return;
   if(adoption_.begin_replacement(snapshot_,unit_preview_.unit().value("id",""))){
    unit_preview_.clear();remove_confirmation_.close();quick_assign_=false;adoption_visible_=true;pending_scroll_=0;layout_.clear();
   }
   return;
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
    removal_review_=Json();
    const auto draft=unit_preview_.draft();
    remove_confirmation_.confirmed=[this,draft]{
     if(blocked_||!fresh_||unit_preview_.draft()!=draft||!AceUnitPreview::idle(snapshot_)||
        !snapshot_.value("capabilities",Json::object()).value("remove_unit",false))return;
     if(action)action("remove-confirm");
    };
    remove_confirmation_.show_centered_confirmation(fn<void*(*)(void*)>(lv_obj_get_parent)(pane_),"Remove "+ace_unit_title(draft,"ACE unit")+"?");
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
 static void style_list(void*object){
  auto*list=fn<void*(*)(void*)>(lv_dropdown_get_list)(object);if(!list)return;
  fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(list,reinterpret_cast<void*>(MyriadPro_Regular_16),0);
  for(unsigned part:{0U,0x40000U,0x40001U,0x40020U,0x40021U}){
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(list,lv::theme::text,part);
   fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(list,part?0xffbf4900U:lv::theme::panel,part);
   fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(list,255,part);
  }
 }
 std::string interaction_context(const std::string&action)const{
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
 static void event(void*e)noexcept{try{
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
    if(!mode_of(o->snapshot_).standalone()||selected>3)return;
    o->source_appearance_=std::vector<std::string>{"standard","translucent","gradient","co-extrusion"}[selected];o->colour_save_ready_=true;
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
  if(code!=7||b->action.empty()||b->generation!=o->generation_||(!o->fresh_&&b->action!="dryer-close"&&b->action!="unit-back"&&b->action!="slot-cancel"&&b->action!="adopt-cancel"&&b->action!="adopt-status"&&b->action!="source-back"&&b->action!="picker-close"&&b->action!="picker-back")||!valid(o->pane_))return;
  if(!lv::shown_chain(b->object,false))return;
  auto action=b->action;o->activate(action);
 }catch(...){} }
};
}}
