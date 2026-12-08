// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_api.hpp"
#include "stock_preview_controls.hpp"
#include "stock_preview_rows.hpp"
#include "ui/slot_trays.hpp"
#include "ui/notice.hpp"
#include "ui/text_block.hpp"
#include "stock_image_preview.hpp"
#include <cstring>
namespace wmp_ui { namespace native {
// Coordinates existing stock preview widgets and the shared controller. Source
// selection and explanations are scoped modals, not replacement app shells.
class StockPreviewPage {
 Json rendered_;
 std::vector<void*> hidden_preview_children_;
 App&app_;StockPreviewWidgets widgets_;StockPreviewControls controls_;
 StockPreviewRows rows_;SlotTrays chooser_;void*modal_=nullptr;void*notice_=nullptr;
 StockImagePreview image_preview_;StockNotice explanation_,material_review_;bool attached_=false,header_ready_=false;
 std::string operation_at_open_;
public:
 std::function<void()>closed;
 explicit StockPreviewPage(App&app):app_(app){
  material_review_.dismissed=[this]{app_.event("material-review-cancel");controls_.admission_settled();tick();};
  material_review_.confirmed=[this]{app_.event("material-review-confirm");controls_.admission_settled();tick();};
  image_preview_.dismissed=[this](){restore_preview_content();tick();};explanation_.dismissed=[this](){tick();};
  rows_.select=[this](const std::string&id){if(attached_&&!explanation_.active()&&!material_review_.active()&&!image_preview_.active()&&!app_.source_picker_state().value("picker_open",false)){app_.event("map:"+id);tick();}};
  chooser_.action=[this](const std::string&id){if(attached_)choose(id);};
  chooser_.redraw=[this]{if(attached_)tick();};
 }
 bool attach(StockPreviewWidgets widgets,const std::string&white){
  close();
  if(!StockPreviewInventory::resolve(widgets))return false;
  if(!controls_.attach(widgets,[this](unsigned action){dispatch(action);}))return false;
  operation_at_open_=app_.operation().value("id","");
  widgets_=widgets;attached_=true;header_ready_=false;rendered_=nullptr;
  if(!lv::on_event<StockPreviewPage,&StockPreviewPage::deleted>(widgets_.content,33,this)){close();return false;}
  if(!rows_.mount(widgets_,white)){close();return false;}
  // tick() gives the notice its one-line box and dotted long mode.
  notice_=TextBlock::create(widgets_.content,12,42,stock_function<int(*)(void*)>(lv_obj_get_content_width)(widgets_.content)-24);
  if(!notice_){close();return false;}
  if(stock_object_valid(widgets_.thumbnail)){
   stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(widgets_.thumbnail,2); // CLICKABLE
   if(!lv::on_event<StockPreviewPage,&StockPreviewPage::thumbnail_pressed>(widgets_.thumbnail,7,this)){close();return false;}
  }
  tick();return true;
 }
 bool active()const{return attached_;}
 const StockPreviewRows&rows()const{return rows_;}
 // Fits the 111 px right of the stock option icon (tests/test_unified_ui.py).
 static const char*leveling_caption(){return "Adaptive mesh";}
 void close(){
  image_preview_.close();explanation_.close();material_review_.close();app_.event("material-review-cancel");controls_.retire();auto*content=attached_?widgets_.content:nullptr;
  attached_=false;modal_=nullptr;notice_=nullptr;hidden_preview_children_.clear();
  if(stock_object_valid(content))stock_function<void(*)(void*)>(lv_obj_del)(content);
 }
 void tick(bool background=false){
  if(!attached_||!stock_object_valid(widgets_.content))return;
  const auto state=app_.preview_state();const auto chooser=app_.source_picker_state();
  auto*panel=stock_function<void*(*)(void*)>(lv_obj_get_parent)(widgets_.sources[0]);
  const auto content_width=stock_function<int(*)(void*)>(lv_obj_get_content_width);
  const int panel_width=content_width(panel),width=content_width(widgets_.content);
  const int height=stock_function<int(*)(void*)>(lv_obj_get_content_height)(widgets_.content);
  const auto children=stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt);
  // User callbacks always render. Background observations only touch LVGL
  // when visible data, geometry or a stock-owned control actually changed.
  Json rendering=Json::array({state,chooser,app_.page(),width,height,panel_width,
   children(widgets_.cancel),children(widgets_.start),explanation_.active(),
   material_review_.active(),image_preview_.active(),stock_object_valid(modal_)});
  if(!image_preview_.active()&&!stock_object_valid(modal_))restore_preview_content();
  if(background&&rendering==rendered_)return;
  rendered_=std::move(rendering);
  if(state.value("material_review",false)){if(!material_review_.active())material_review_.show(widgets_.content,"Start print?\n\n"+state.value("mapping_summary","")+(state.value("material_warning","").empty()?"":"\n\n"+state.value("material_warning","")),"PRINT");}
  else material_review_.close();
  const bool picking=chooser.value("picker_open",false);
  const auto op=state.value("operation",Json::object());const auto status=op.value("state","");
  if(op.empty()||status=="refused"||status=="failed"||status=="complete")controls_.admission_settled();
  controls_.readiness(!picking&&!explanation_.active()&&!material_review_.active()&&!image_preview_.active()&&state.value("editable",false),state.value("can_start",false));
  auto mapping=state;mapping["heads"]=app_.data().value("heads",Json::array());
  rows_.update(mapping,panel_width);
  stock_function<void(*)(void*,int,int)>(lv_obj_set_pos)(notice_,12,42);
  stock_function<void(*)(void*,int,int)>(lv_obj_set_size)(notice_,width-24,24);
  stock_function<void(*)(void*,int)>(lv_label_set_long_mode)(notice_,1); // Use the full header gap, above both preview columns.
  auto text=state.value("notice","").empty()?state.value("reason",""):state.value("notice","");
  if(app_.page()=="preview-loading")text="Loading file information...";
  const bool admitting=admitting_start(op);
  if(admitting)text=status=="pending"?"Starting print...":"Waiting for print status...";
  if(!header_ready_&&stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt)(widgets_.cancel)==1){
   auto*caption=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(widgets_.cancel,0);
   stock_function<void(*)(void*,int,int)>(lv_obj_set_size)(widgets_.cancel,100,32);
   stock_function<void(*)(void*,int,int,int)>(lv_obj_align)(widgets_.cancel,1,stock_function<int(*)(void*)>(lv_obj_get_content_width)(widgets_.content)-210,2);
   stock_function<void(*)(void*,const char*)>(lv_label_set_text)(caption,"CANCEL");center_button_caption(widgets_.cancel,caption,"CANCEL");
   controls_.fit_header();header_ready_=true;
  }else if(stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt)(widgets_.cancel)!=1&&admitting&&!mode_of(chooser).standalone())stock_function<void(*)(void*,unsigned)>(lv_obj_add_state)(widgets_.cancel,128);
  stock_function<void(*)(void*,const char*)>(lv_label_set_text)(notice_,text.c_str());
  // The stock caption shares the Maintenance "Bed Leveling" translation; only
  // this dialog's copy changes. The option still dispatches "leveling".
  if(auto*label=StockPreviewInventory::option_label(widgets_,0)){
   const char*current=stock_function<const char*(*)(void*)>(lv_label_get_text)(label);
   if(!current||std::strcmp(current,leveling_caption())!=0)stock_function<void(*)(void*,const char*)>(lv_label_set_text)(label,leveling_caption());
  }
  const auto options=state.value("options",Json::object());
  for(unsigned i:{0U,2U})if(stock_object_valid(widgets_.option_icons[i])){
   const bool selected=options.value(i==0?"leveling":"timelapse",false);
   stock_function<void(*)(void*,const void*)>(lv_img_set_src)(widgets_.option_icons[i],selected?"/home/t13dp/TM_T1/access/screen_maintenance_selected.bin":"/home/t13dp/TM_T1/access/screen_maintenance_no_select.bin");
  }
  // WM+ has no knife pairing: the control stays off and hidden, and never
  // dispatches the vendor workflow.
  if(stock_object_valid(widgets_.option_icons[1]))stock_function<void(*)(void*,const void*)>(lv_img_set_src)(widgets_.option_icons[1],"/home/t13dp/TM_T1/access/screen_maintenance_no_select.bin");
  if(stock_object_valid(widgets_.options[1]))stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(widgets_.options[1],1);
  if(stock_object_valid(widgets_.options[2])&&!state.value("timelapse_available",false))stock_function<void(*)(void*,unsigned)>(lv_obj_add_state)(widgets_.options[2],128);
  if(!picking){if(stock_object_valid(modal_))stock_function<void(*)(void*)>(lv_obj_del)(modal_);modal_=nullptr;return;}
  if(!stock_object_valid(modal_)){
   modal_=chooser_.mount(widgets_.content);
   if(!modal_)throw std::runtime_error("Preview chooser allocation failed");
   if(!lv::on_event<StockPreviewPage,&StockPreviewPage::modal_deleted>(modal_,33,this)){
    auto*failed=modal_;modal_=nullptr;stock_function<void(*)(void*)>(lv_obj_del)(failed);throw std::runtime_error("Preview chooser binding failed");
   }
   hide_preview_content(modal_);
  }
  Json row;for(const auto&r:state.value("rows",Json::array()))if(r.value("id","")==chooser.value("picker_row",""))row=r;
  chooser_.update(chooser,row.is_object()?row:Json::object(),width,height,chooser_ready(chooser));
 }
private:
 // Treat the source picker as a view within the preview content. Suspend
 // the other children while it owns the view, preserving their prior flags.
 void hide_preview_content(void*active_view){
  const auto count=stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt)(widgets_.content);
  hidden_preview_children_.reserve(count);
  for(unsigned i=0;i<count;++i){
   auto*child=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(widgets_.content,int(i));
   if(child==active_view||!stock_object_valid(child)||stock_function<bool(*)(void*,unsigned)>(lv_obj_has_flag)(child,1))continue;
   hidden_preview_children_.push_back(child);
   stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(child,1);
  }
 }
 void restore_preview_content(){
  for(auto*child:hidden_preview_children_){
   if(stock_object_valid(child)&&stock_function<void*(*)(void*)>(lv_obj_get_parent)(child)==widgets_.content)
    stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag)(child,1);
  }
  hidden_preview_children_.clear();
 }
 // Only a Start sent from this preview holds it. An operation that was
 // already unresolved when it opened leaves Cancel usable.
 bool admitting_start(const Json&op)const{
  const auto status=op.value("state","");
  return op.value("id","")!=operation_at_open_&&op.value("action","")=="start_print"&&(status=="pending"||status=="unknown");
 }
 void dispatch(unsigned action){
  if(!attached_||explanation_.active()||material_review_.active()||image_preview_.active()||app_.source_picker_state().value("picker_open",false))return;
  if(action==3){if(!mode_of(app_.source_picker_state()).standalone()&&admitting_start(app_.operation())&&stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt)(widgets_.cancel)!=1)return;close();if(closed)closed();return;}
  if(action==1)return;
  if(action==0)app_.event("leveling");
  else if(action==2)app_.event("timelapse");
  else if(action==4)app_.event("start");
  else if(action>=5&&action<=12){const auto state=app_.preview_state();const auto rows=state.value("rows",Json::array());unsigned i=action<9?action-5:action-9;if(i<rows.size())app_.event("map:"+rows[i].value("id",""));}
  tick();
 }
 void thumbnail_pressed(void*e){
  auto*o=this;
  if(!o||!o->attached_||stock_function<void*(*)(void*)>(lv_event_get_target)(e)!=o->widgets_.thumbnail||o->explanation_.active()||o->material_review_.active()||o->image_preview_.active()||o->app_.source_picker_state().value("picker_open",false))return;
  if(!lv::on_active_screen(o->widgets_.thumbnail,64))return;
  if(o->image_preview_.show(o->widgets_.content,o->widgets_.thumbnail))o->hide_preview_content(o->image_preview_.content());
  else o->explanation_.show(o->widgets_.content,"No preview image is available for this file.");
  o->tick();
 }
 void deleted(void*e){auto*o=this;if(o&&stock_function<void*(*)(void*)>(lv_event_get_target)(e)==o->widgets_.content){o->attached_=false;o->modal_=nullptr;o->notice_=nullptr;o->hidden_preview_children_.clear();}}
 void modal_deleted(void*e){auto*o=this;if(o&&stock_function<void*(*)(void*)>(lv_event_get_target)(e)==o->modal_){o->modal_=nullptr;o->chooser_.clear();if(o->attached_)o->restore_preview_content();}}
 // Chooser actions, with the checks the source picker made: a route or a
 // source with several routes must be among the current choices.
 static bool chooser_ready(const Json&chooser){return chooser.value("fresh",false)&&mode_of(chooser).controlled()&&chooser.value("picker_editable",false);}
 void choose(const std::string&id){
  if(id=="picker-close"||id=="picker-back"){app_.event(id=="picker-close"?"close":"source-picker-back");tick();return;}
  const auto chooser=app_.source_picker_state();
  if(!chooser_ready(chooser))return;
  const auto choices=chooser.value("picker_choices",Json::object());bool allowed=false;
  if(id.compare(0,7,"choose:")==0)for(const auto&list:choices)for(const auto&route:list)if(route.value("id","")==id.substr(7))allowed=true;
  if(id.compare(0,13,"route-source:")==0)allowed=choices.value(id.substr(13),Json::array()).size()>1;
  if(allowed){app_.event(id);tick();}
 }
};
}}
