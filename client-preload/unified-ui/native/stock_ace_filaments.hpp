// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "wmp_openace_labels.hpp"
#include "button_caption.hpp"
#include "profile1113.hpp"
#include "stock_palette.hpp"
#include "filament_appearance.hpp"
#include "stock_dialog_backdrop.hpp"
#include "confirm_dialog.hpp"
#include "ace_unit_preview.hpp"
#include "ace_adoption.hpp"
#include "preload_status.hpp"
#include "ui/keyed_controls.hpp"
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
 ConfirmDialog remove_confirmation_;
 bool quick_assign_=false,material_preview_=false,unit_save_pending_=false;
 bool loading_=false,brand_picker_=false;unsigned brand_page_=0;
 bool blocked_=false;int source_origin_head_=-1;std::string slot_menu_,dryer_unit_,reveal_group_;void*slot_menu_object_=nullptr;
 std::string dryer_material_;bool dryer_choose_profile_=false;
 bool fresh_=false;std::string layout_,unit_notice_;int width_=0,height_=0;Json mapping_review_,removal_review_;
 PreloadPage preload_; // a preload page: only its title, notice line and header actions differ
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
   // Fallback for openace_ui without `unidentified`: a disconnected unit may
   // be one openACE cannot identify (offered Remove); the editor row says.
   (snapshot_.is_object()&&snapshot_.value("openace_editor_supported",false)&&
    (snapshot_.value("openace_adoption_available",true)||unit_disconnected(snapshot_)));
 }
 bool dryer_active()const{return !dryer_unit_.empty();}
 bool modal_active()const{return source_editor_.is_object()||unit_preview_.active()||adoption_visible_||!dryer_unit_.empty();}
 bool loading()const{return loading_;}
 // Auto-preload page (preload_view.hpp); an off page is the plain editor.
 void preload(const PreloadPage&page){if(page!=preload_){preload_=page;layout_.clear();}}
 const PreloadPage&preload_page()const{return preload_;}
 // The draft differs from the saved identity.
 bool draft_changed()const{return source_temperature_>0||profile_draft_.is_object()||!source_brand_.empty()||!source_colour_.empty()||!source_material_.empty()||!source_appearance_.empty()||extra_colours_changed();}
 // NEXT or LOAD on a preload page: an edited page needs a save it can make;
 // LOAD also needs a known material and a ready load position.
 bool preload_ready(bool load)const{
  if(identity_busy_||!source_editor_valid())return false;
  if(draft_changed())return identity_ready();
  const auto material=draft_identity().value("material","");
  return !load||(load_position_ready()&&!material.empty()&&material!="Unknown");
 }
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
  if(!fresh_||blocked_||!valid(pane_))return false;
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
 Json draft_identity()const{auto identity=filament_edit_identity(source_editor_);if(profile_draft_.is_object()){for(const auto*key:{"nozzle_temp","nozzle_temp_min","nozzle_temp_max","bed_temp"})identity.erase(key);for(auto it=profile_draft_.begin();it!=profile_draft_.end();++it)identity[it.key()]=it.value();}if(!source_brand_.empty())identity["brand"]=source_brand_;if(!source_colour_.empty()){identity["color"]=source_colour_;identity.erase("transparent");}if(!source_material_.empty()){if(identity.value("material","")!=source_material_)for(const auto*key:{"nozzle_temp","nozzle_temp_min","nozzle_temp_max","bed_temp"})identity.erase(key);identity["material"]=source_material_;}if(!source_appearance_.empty())identity["appearance"]=source_appearance_;if(palette_supported()){if(!palette_appearance(identity))identity["additional_colors"]=Json::array();else{if(source_palette_.is_array())identity["additional_colors"]=source_palette_;trim_extra_colours(identity);}}if(source_temperature_>0)identity["nozzle_temp"]=source_temperature_;filament_migrate_translucent(identity);return identity;}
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
 // A refusal while a source editor is open shows in its notice line, where
 // the Filament page notice is covered.
 void editor_notice(const std::string&message){if(source_editor_.is_object()&&!message.empty()){source_notice_=message;layout_.clear();}}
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
  tree_.clear();view_.clear();pane_=nullptr;preload_=PreloadPage();slot_menu_object_=nullptr;slot_menu_.clear();reveal_group_.clear();dryer_unit_.clear();layout_.clear();brand_picker_=false;material_preview_=false;source_origin_head_=-1;adoption_visible_=false;unit_preview_.clear();source_editor_=Json();source_context_=Json();profile_draft_=Json();source_temperature_=-1;++temperature_generation_;profile_name_.clear();source_colour_.clear();source_brand_.clear();source_material_.clear();source_appearance_.clear();source_palette_=Json();source_notice_.clear();remove_confirmation_.close();quick_assign_=false;overview_scroll_=detail_scroll_=0;pending_scroll_=-1;++generation_;
  if(!valid(content))return nullptr;
  pane_=KeyedControls::scroll_pane(content);
  if(!pane_)return nullptr;
  bind(pane_,"");
  return pane_;
 }
 void update(const Json&data,const std::string&head,int width,int height,int footer=0);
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
 static void enabled(void*object,bool enable){fn<void(*)(void*,unsigned)>(enable?lv_obj_clear_state:lv_obj_add_state)(object,128);}
 void dropdown(void*object,const std::string&options,unsigned selected){
  if(KeyedControls::options(tree_,object,options,selected)&&choice_armed_==object)choice_armed_=nullptr;
 }
 static void rect(void*p,int x,int y,int w,int h){fn<void(*)(void*,int,int)>(lv_obj_set_size)(p,w,h);fn<void(*)(void*,int,int,int)>(lv_obj_align)(p,1,x,y);}
 void bind(void*p,const std::string&id){
  for(auto&binding:bindings_)if(binding.object==p){binding.action=id;binding.generation=generation_;return;}
  Binding binding;binding.owner=this;binding.object=p;binding.generation=generation_;binding.action=id;bindings_.push_back(std::move(binding));auto*b=&bindings_.back();
  if(!fn<void*(*)(void*,void(*)(void*),int,void*)>(lv_obj_add_event_cb)(p,&event,0,b)){
   bindings_.pop_back();throw std::runtime_error("ACE content callback allocation failed");
  }
 }
 void*panel(void*parent,int x,int y,int w,int h,const std::string&key=""){return KeyedControls::panel(tree_,parent,x,y,w,h,key);}
 void*label(void*parent,const std::string&t,int x,int y,int w,int h){return KeyedControls::label(tree_,parent,t,x,y,w,h);}
 void header_title(const std::string&text,int x,int y,int width,int height=28){
  auto*object=label(pane_,text,x,y,width,height);
  // Names remain bound to their full IDs; only the one-line title is elided.
  // Wrapping here would put text underneath the header actions/body.
  fn<void(*)(void*,int)>(lv_label_set_long_mode)(object,1);
 }
 void*button(void*parent,const std::string&id,const std::string&t,int x,int y,int w,int h,bool enabled=true){auto*p=KeyedControls::button(tree_,parent,id,t,x,y,w,h);bind(p,id);StockAceFilaments::enabled(p,!((!fresh_&&id!="unit-back"&&id!="slot-cancel"&&id!="adopt-cancel"&&id!="adopt-status"&&id!="source-back")||!enabled));return p;}
 void appearance_tiles(void*parent,const Json&identity,int width,int height,bool circular=false,int inset=0);
 void slot_tile(void*tray,const Json&s,const std::string&head,int x,int width,const std::string&title,int pane_width);
 void render_brand(int width,const std::string&selected,bool editable,int y=44);
 void render_brand_picker(int width);
 void render_material_preview(int width);
 void header_action(const std::string&id,const std::string&text,int x,int width,bool enabled,int height=KeyedControls::header_action_height);
 void preload_actions(int width);
 void confirm_unit_removal(bool overview);
 // openACE's wording for a unit it cannot identify, named by its letter.
 static std::string unidentified_line(const Json&unit,const std::string&id){
  const auto letter=identity_display_text(unit,"label","");
  return (letter.empty()?ace_unit_title(unit,id):"ACE "+letter)+" has no recorded identity. Remove it and add the attached ACE again.";
 }
 static bool unit_disconnected(const Json&data){
  for(const auto&unit:data.value("units",Json::array()))
   if(unit.value("connected",Json())==Json(false)&&!unit.contains("unidentified"))return true;
  return false;
 }
 void header_rule(int width,int y);
 void sun(void*parent,int x,int y,std::uint32_t colour);
 void render_dryer(int width);
 void bind_initial_editor_readback(const Json&data);
 void render_source(int width);
 bool adopted_unit_available()const;
 std::vector<std::string> adoption_heads()const;
 void unit_name_button(const std::string&id,const std::string&name,int width,bool ready);
 void render_adoption(int width);
 void render_unit(int width,const std::string&notice);
 void activate(const std::string&id);
 static void style_list(void*object);
 std::string interaction_context(const std::string&action)const;
 static void event(void*e)noexcept;
 bool load_position_ready()const{
  return !loading_||!mode_of(snapshot_).standalone()||snapshot_.value("filament_position",Json::object()).value("ready",true);
 }
 // Hand-fed M600: the slicer's replacement for this head, shown while loading.
 std::string declared_hint(const Json&data)const{
  if(!loading_||!source_editor_.is_object())return "";
  const auto line=declared_filament_line(data,source_editor_.value("head",""));
  return line.empty()?line:"Slicer filament: "+line;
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
};
}}
#include "stock_ace_filaments_views.hpp"
#include "stock_ace_filaments_actions.hpp"
