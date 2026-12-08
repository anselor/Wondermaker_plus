// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_api.hpp"
#include "ui/form_page.hpp"
#include "ui/figure.hpp"
#include "ui/text_block.hpp"
#include "../model.hpp"
#include <iomanip>
#include <map>
#include <sstream>
#include <vector>
namespace wmp_ui { namespace native {
// Retained controls: status changes update captions/permissions, never dispatch.
// The owning runtime revalidates every action through ProbeEditorWorker.
class StockProbeEditor {
 struct Control{std::string action,step;};
 void*page_=nullptr,*body_=nullptr;
 FormPage form_;ActionBar header_,raise_,lower_,guide_;Figure paper_;
 std::map<std::string,Control> controls_;std::string rendered_;bool paper_help_=false,paper_available_=false;
 static constexpr std::uint32_t white=0xffffffffU;
public:
 // Header: the title on its own line above the header actions, which take
 // the ActionBar default size; the body starts below the rule.
 static constexpr int header_y=40,rule_y=96,body_y=104,guide_h=48,jog_reserve=128;
 bool visible()const{
  return lv::on_active_screen(page_,20);
 }
private:
 void forget(){body_=nullptr;paper_.forget();for(auto*bar:{&header_,&raise_,&lower_,&guide_})bar->forget();controls_.clear();rendered_.clear();paper_help_=paper_available_=false;}
 void clear(){forget();form_.close();}
 static const char*const*steps(){static const char*const values[]={"1","0.1","0.05","0.025","0.01","0.005"};return values;}
 // Panel over the tab pane: title, header actions (rightmost SAVE) below
 // it, rule, scrollable body with the status text and paper guide, the two
 // jog rows and the guide toggle.
 bool build(){
  const auto area=surface::tab_pane(page_);
  const int w=area.w,h=area.h;
  FormLayout layout;layout.background=0xff3c3f41U;
  layout.title_x=12;layout.title_y=8;layout.title_reserve=12;layout.title_h=30;
  layout.rule_x=12;layout.rule_y=rule_y;layout.rule_colour=0xff606060U;
  layout.body=true;layout.body_x=12;layout.body_y=body_y;layout.body_bottom=12;layout.body_scroll=12;
  if(!form_.open(area,layout))return false;
  form_.deleted=[this]{forget();};
  form_.title("Probe calibration");
  auto*root=form_.root();auto*body=form_.rows_parent();
  lv::fn<void(*)(void*,unsigned)>(lv_obj_add_flag)(body,16); // SCROLLABLE
  body_=TextBlock::create(body,0,0,w-40,MyriadPro_Regular_16,white);
  if(!body_){clear();return false;}
  const int cell=(w-24)/6;
  header_.attach(root,w-12,header_y);
  raise_.attach(root,12+6*cell-6,h-116,cell-6,52,6,0);
  lower_.attach(root,12+6*cell-6,h-52,cell-6,52,6,0);
  guide_.attach(root,w-24,body_y,224,guide_h);
  for(auto*bar:{&header_,&raise_,&lower_,&guide_})bar->pressed=[this](const std::string&id){pressed(id);};
  draw_paper_help(body,w-260);
  return true;
 }
 void draw_paper_help(void*parent,int x){
  if(!paper_.open(parent,x,guide_h+4,224,72))return;
  paper_.rect(39,5,45,16,0xffd1ad66U);
  paper_.rect(47,21,29,10,0xffd1ad66U);
  paper_.rect(55,31,13,10,0xffd1ad66U);
  paper_.rect(12,41,91,4,0xfff8f3dcU);
  paper_.rect(4,45,109,16,0xff84888bU);
  paper_.caption(121,7,103,20,"Nozzle tip",MyriadPro_Regular_16,white);
  paper_.caption(121,28,103,20,"Paper",MyriadPro_Regular_16,white);
  paper_.caption(121,49,103,20,"Build plate",MyriadPro_Regular_16,white);
  lv::hidden(paper_.root(),true);
 }
 void set_paper_help(bool available){
  paper_available_=available;
  if(!paper_.active())return;
  lv::hidden(paper_.root(),!(available&&paper_help_));
  guide_.set({{"guide",paper_help_?"HIDE GUIDE":"PAPER GUIDE",available,available}});
 }
public:
 std::function<void()> close;
 std::function<void(const std::string&,const std::string&)> submit;
 void dismiss(){page_=nullptr;clear();}
 void created(void*page){clear();page_=nullptr;if(stock_object_valid(page)&&lv::on_event<StockProbeEditor,&StockProbeEditor::deleted>(page,33,this))page_=page;}
 void update(const Json&view){
  if(!visible())return;
  if(!form_.active()&&!build())return;
  const auto signature=view.dump();if(signature==rendered_)return;
  const auto op=view.value("editor",Json::object()),actions=view.value("actions",Json::object());
  const auto phase_name=op.value("state","");
  const bool adjusting=phase_name=="editing"||phase_name=="jogging"||phase_name=="accepting";
  const int width=lv::fn<int(*)(void*)>(lv_obj_get_width)(form_.root()),height=lv::fn<int(*)(void*)>(lv_obj_get_height)(form_.root());
  lv::place_aligned(form_.rows_parent(),12,body_y,width-24,height-body_y-(adjusting?jog_reserve:12));
  std::string text;
  if(!view.value("fresh",false))text="Calibration status unavailable.";
  else if(!op.value("available",false))text=op.value("reason","Probe editor unavailable.");
  else{
   if(phase_name=="preparing")text="Preparing probe calibration...";
   else if(phase_name=="editing")text="Adjust Z until paper drags lightly, then ACCEPT.";
   else if(phase_name=="jogging")text="Adjusting Z...";
   else if(phase_name=="accepting")text="Accepting offset...";
   else if(phase_name=="accepted")text="Offset accepted. SAVE writes the settings and restarts Klipper.";
   else if(phase_name=="saving")text="Saving offset and restarting Klipper...";
   else if(phase_name=="saved")text="Offset saved.";
   else if(phase_name=="aborting"||phase_name=="stopping")text="Stopping probe calibration...";
   else if(phase_name=="aborted")text="Probe calibration stopped.";
   else if(phase_name=="discarding")text="Discarding offset adjustment...";
   else if(phase_name=="discarded")text="Offset adjustment discarded.";
   else if(phase_name=="keeping")text="Keeping current settings...";
   else if(phase_name=="kept")text="Current settings kept; nothing saved.";
   else if(phase_name=="save_acknowledged")text="Saved offset confirmed.";
   else if(phase_name=="failed"||phase_name=="rejected")text="Probe calibration could not continue.";
   else if(phase_name=="unknown")text="Probe calibration result unconfirmed.";
   else text="Ready to calibrate probe offset.";
   const auto z=op.value("z_position",Json());if(z.is_number()){
    std::ostringstream value;value<<std::fixed<<std::setprecision(3)<<z.get<double>();
    text+="\nZ: "+value.str()+" mm";
   }
   const auto gap=op.value("contact_gap",Json());if(gap.is_number()){
    std::ostringstream value;value<<std::fixed<<std::setprecision(3)<<gap.get<double>();
    text+="\nGap above contact: "+value.str()+" mm";
   }
   const auto error=op.value("error","");if(!error.empty())text+="\n"+error;
  }
  const auto save_review=op.value("save_review",Json::object());
  const bool save_hold=op.value("save_review_required",false);
  const bool retain=save_hold&&op.value("save_retain_protocol",0)==1&&save_review.value("retainable",false);
  if(save_hold){
   text=view.value("fresh",false)?"":"Waiting for updated probe status.\n";
   text+="Previous probe offset save";
   const auto saved=save_review.value("offset",""),loaded=save_review.value("loaded_offset","");
   if(!saved.empty())text+="\nRecorded offset: "+saved+" mm";
   if(!loaded.empty())text+="\nCurrent offset: "+loaded+" mm";
   if(!op.value("save_review_confirmable",false))text+="\nChecking the saved result automatically.";
   else if(retain)text+="\nKEEP uses the current offset without saving.";
   else if(save_review.value("configuration_matches",false))text+="\nSaved settings match. CONFIRM finishes this review; it does not save again.";
   else text+="\nSaved settings differ. Keep the current settings or start a new calibration.";
   if(save_review.value("pending_changes",false))text+="\nThere are unsaved configuration changes.";
   const auto count=save_review.value("difference_count",0LL);
   if(count>0)text+="\nSettings that differ: "+std::to_string(count);
  }
  const std::string save_action=save_hold?(retain?"RETAIN":"ACK"):"SAVE";
  const std::string save_caption=save_hold?(retain?"KEEP":"CONFIRM"):"SAVE";
  const auto conflict=op.value("config_conflict",Json());
  const bool reviewing=op.value("state","")=="accepted"&&conflict.is_object();
  if(reviewing)text+="\nAccepted: "+conflict.value("accepted_offset","")+" mm; current: "+conflict.value("current_offset","")+" mm\nKEEP leaves current pending settings unchanged; it does not save.";
  // The header slot that holds DISCARD after ACCEPT is Re-probe while adjusting Z.
  const bool reprobe=phase_name=="editing"&&op.value("reprobe_protocol",0)==1;
  const std::string discard_action=save_hold?"REVIEW":reviewing?"KEEP":reprobe?"REPROBE":"DISCARD";
  const std::string discard_caption=reprobe&&!save_hold&&!reviewing?"RE-PROBE":discard_action;
  // A refused action's Klipper error is also the flow message; show it once.
  const auto message=view.value("message","");if(!message.empty()&&message!=op.value("error",""))text+="\n"+message;
  const auto stop_message=view.value("stop_message","");if(!stop_message.empty())text+="\n"+stop_message;
  lv::caption(body_,text,MyriadPro_Regular_16,white);
  const bool paper_available=adjusting&&view.value("fresh",false)&&op.value("available",false)
      &&!save_hold&&width>=580&&paper_.active();
  if(!paper_available)paper_help_=false;
  TextBlock::width(body_,width-(paper_available?270:40));
  set_paper_help(paper_available);
  const bool preparation=op.value("state","")=="preparing"||op.value("state","")=="stopping";
  const std::string abort_action=preparation?"STOP":"ABORT";
  const auto phase=op.value("state","");
  const bool can_start=phase=="idle"||phase=="aborted"||phase=="saved"||phase=="discarded"||phase=="kept"||phase=="rejected"||phase=="save_acknowledged"||phase=="save_review"||phase=="unknown"||phase=="failed";
  const std::string accept_action=can_start?"START":"ACCEPT";
  const auto allowed=[&](const std::string&action){
   return action=="CLOSE"||(view.value("fresh",false)&&(!view.value("invalidated",true)||action=="REVIEW"||action=="START")&&actions.value(action,false));
  };
  controls_={{"close",{"CLOSE",""}},{"abort",{abort_action,""}},{"accept",{accept_action,""}},
   {"discard",{discard_action,reviewing?conflict.value("review",""):""}},
   {"save",{save_action,save_hold?save_review.value("token",""):""}},{"guide",{"PAPER_HELP",""}}};
  // The review hides DISCARD; its slot stays, so the actions to its left keep their places.
  header_.set({{"save",save_caption,allowed(save_action)},{"discard",save_hold?"":discard_caption,allowed(discard_action),!save_hold},
   {"accept",accept_action,allowed(accept_action)},{"abort",abort_action,allowed(abort_action)},{"close","CLOSE",true}});
  std::vector<ActionBar::Action> raise,lower;
  for(int i=5;i>=0;--i){
   const auto up=std::string("+")+steps()[i],down=std::string("-")+steps()[i];
   controls_[up]={"JOG",steps()[i]};controls_[down]={"JOG",down};
   raise.push_back({up,up,allowed("JOG"),adjusting});lower.push_back({down,down,allowed("JOG"),adjusting});
  }
  raise_.set(raise);lower_.set(lower);
  rendered_=signature;
 }
private:
 void deleted(void*e){if(lv::event_target(e)==page_)page_=nullptr;}
 void pressed(const std::string&id){
  if(!visible()||!form_.active())return;
  const auto it=controls_.find(id);if(it==controls_.end())return;
  const auto c=it->second;
  if(c.action=="CLOSE"){if(close)close();}
  else if(c.action=="PAPER_HELP"){paper_help_=!paper_help_;set_paper_help(paper_available_);}
  else if(submit)submit(c.action,c.step);
 }
};
}}
