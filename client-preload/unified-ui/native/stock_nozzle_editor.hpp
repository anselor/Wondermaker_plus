// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_api.hpp"
#include "stock_dialog_backdrop.hpp"
#include "ui/form_page.hpp"
#include "../model.hpp"
#include <functional>
#include <cmath>
#include <stdexcept>
#include <string>
namespace wmp_ui { namespace native {
class StockNozzleEditor {
 FormPage form_;
 StockCardContents stock_contents_;
 Json data_=Json::object(),original_=Json::object();std::string head_,owner_,session_,helper_session_,revision_,request_;bool terminal_=false;
public:
 std::function<Receipt(const Json&)> submit;
 StockNozzleEditor(){
  form_.action=[this](const std::string&id){pressed(id);};
  form_.changed=[this](const std::string&){enable_save();};
  form_.deleted=[this]{reset();};
 }
 StockNozzleEditor(const StockNozzleEditor&)=delete;StockNozzleEditor&operator=(const StockNozzleEditor&)=delete;
 bool replacing(void*card)const{return active()&&stock_contents_.replaces(card);}
 bool active()const{return form_.active();}
 bool visible()const{return stock_object_visible(form_.root());}
 void close(){form_.close();reset();}
 void update(const Json&data){
  data_=data;if(!active())return;
  if(!request_.empty()){
   const auto receipt=data.value("receipts",Json::object()).value(request_,Json::object());const auto state=receipt.value("state","");
   if(state=="complete"&&data.value("nozzle_settings",Json::object()).value(head_,Json::object()).value("apply_error",std::string()).empty()){
    close();return;
   }
   if(state=="complete"||state=="failed"||state=="refused"||state=="unknown"){
    form_.notice(receipt.value("message","Nozzle save outcome unavailable"));request_.clear();terminal_=true;
   }
  }
  if(request_.empty()&&!terminal_){
   // Follow settings changed elsewhere; Save compares against the current values.
   const auto current=data.value("nozzle_settings",Json::object()).value(head_,Json::object());
   if(!current.empty()){original_=current;rebaseline();}
   form_.notice(identification_pending()?"Wait for head identification to finish before saving.":!available()?"Waiting for printer status.":application_notice());
  }
  form_.style_open_lists();
  enable_save();
 }
 // Over the parent's content area (a stock card or the Filaments content).
 bool show(void*parent,unsigned head,bool replace_card=false){
  surface::Area area;area.parent=parent;
  if(stock_object_valid(parent)){
   area.w=stock_function<int(*)(void*)>(lv_obj_get_content_width)(parent);area.h=stock_function<int(*)(void*)>(lv_obj_get_content_height)(parent);
  }
  return show(area,head,replace_card);
 }
 // On a surface (normally the tab pane).
 bool show(const surface::Area&area,unsigned head,bool replace_card=false)try{
  close();head_="h"+std::to_string(head);
  auto*parent=area.parent;
  if(!stock_object_valid(parent)||!viewable()||!data_.value("nozzle_settings",Json::object()).contains(head_))return false;
  original_=data_["nozzle_settings"][head_];owner_=data_.value("owner","");
  session_=data_.value("session","");helper_session_=data_.value("nozzle_session","");revision_=data_.value("nozzle_revision","");
  const int w=area.w;
  FormLayout layout;layout.notice_y=214;layout.notice_h=80;
  if(!form_.open(area,layout))return false;
  form_.title(head_label(unsigned(head))+" - Nozzle");
  const auto notice=application_notice();
  if(!form_.add(FieldRow::dropdown("material","Select material\nHardened steel\nStainless steel",material_index(original_),160,66,w-180).labelled("Material",20,80,130,28))||
     !form_.add(FieldRow::dropdown("diameter","Select diameter\n0.2 mm\n0.4 mm\n0.6 mm\n0.8 mm",diameter_index(original_),160,134,w-180).labelled("Diameter",20,148,130,28)))
   throw std::runtime_error("Nozzle selector allocation failed");
  form_.notice(notice);
  enable_save();
  if(replace_card)stock_contents_.replace(parent,form_.root());
  return true;
 }catch(...){close();return false;}
private:
 static unsigned material_index(const Json&settings){const auto mat=settings.value("material","");return mat=="Hardened steel"?1:mat=="Stainless steel"?2:0;}
 static unsigned diameter_index(const Json&settings){const double d=settings.value("diameter",0.0);unsigned selected=0;for(unsigned i=1;i<=4;++i)if(std::abs(d-double(i)/5.0)<0.000001)selected=i;return selected;}
 // SAVE needs a change from the current settings.
 void rebaseline(){form_.baseline("material",std::to_string(material_index(original_)));form_.baseline("diameter",std::to_string(diameter_index(original_)));}
 bool viewable()const{return data_.value("fresh",false)&&mode_of(data_).controlled()&&data_.value("capabilities",Json::object()).value("save_nozzle",false);}
 bool context_changed()const{return data_.value("nozzle_settings",Json::object()).value(head_,Json::object()).empty();}
 bool identification_pending()const{const auto state=data_.value("identification",Json::object()).value("state","");return state=="pending"||state=="running";}
 bool printing()const{const auto state=data_.value("job",Json::object()).value("state","");return state=="printing"||state=="paused";}
 bool available()const{const auto job=data_.value("job",Json::object()).value("state","");return viewable()&&filament_details_ready(data_)&&!identification_pending()&&(!mode_of(data_).openace()||job=="idle"||job=="complete");}
 Json draft()const{unsigned m=form_.selected("material"),d=form_.selected("diameter");if(m<1||m>2||d<1||d>4)return Json();return {{"head",head_},{"material",m==1?"Hardened steel":"Stainless steel"},{"diameter",double(d)/5.0},{"expected",data_.value("nozzle_revision","")}};}
 std::string application_notice()const{
  if(printing())return "Finish or cancel the print before changing nozzle settings.";
  const auto current=data_.value("nozzle_settings",Json::object()).value(head_,original_);
  if(current.value("apply_pending",false))return "Diameter will apply when the printer is idle.";
  const auto error=current.value("apply_error",std::string());
  if(!error.empty())return "Saved diameter not applied: "+error+". Save to retry.";
  if(current.value("live_update_supported",false)){
   if(std::abs(current.value("active_diameter",0.0)-current.value("diameter",0.0))>.000001)return "Save to apply the saved diameter.";
   return "";
  }
  if(form_.has("material")&&form_.has("diameter")){const auto d=draft();if(d.is_object()&&std::abs(d.value("diameter",0.0)-current.value("active_diameter",current.value("diameter",0.0)))>.000001)return "Changing diameter requires a Klipper restart.";}
  return current.value("restart_required",false)?"Restart Klipper to apply the saved diameter.":"";
 }
 bool can_save()const{if(!active()||!form_.has("material")||!form_.has("diameter")||!available()||printing()||terminal_||!request_.empty()||context_changed())return false;const auto d=draft();return d.is_object()&&((!original_.value("apply_error",std::string()).empty())||(original_.value("live_update_supported",false)&&std::abs(original_.value("active_diameter",0.0)-original_.value("diameter",0.0))>.000001)||form_.dirty());}
 void enable_save(){
  if(!active())return;
  form_.actions({ActionBar::Action("save","SAVE",can_save()),ActionBar::Action("back",terminal_?"DONE":"BACK")});
  form_.enable_fields(request_.empty()&&!terminal_&&!printing());
 }
 void reset(){stock_contents_.restore();request_.clear();terminal_=false;}
 void pressed(const std::string&id){
  if(id!="save"){close();return;}
  if(!can_save()||!submit)return;
  auto receipt=submit(draft());
  form_.notice(receipt.message);if(!receipt.id.empty())request_=receipt.id;else terminal_=true;enable_save();
 }
};
}}
