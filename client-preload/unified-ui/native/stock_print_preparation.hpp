// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui/progress_panel.hpp"
#include "filament_progress_view.hpp"
#include "ui/stock_header_action.hpp"
#include "ui/page_shell.hpp"
#include "ui/procedure_view.hpp"
#include "ui/temp_field.hpp"
#include <cstring>
#include <functional>
namespace wmp_ui { namespace native {
inline Json print_preparation_view(const Json&data){
 const auto preparation=data.value("print_preparation",Json::object());
 const auto phase=preparation.value("phase","");bool reached=false;
 Json view={{"title","Preparing print"},{"steps",Json::array()},
  {"instruction",preparation.value("instruction","")},{"note",preparation.value("note","")}};
 bool chamber=false;
 for(const auto&step:preparation.value("steps",Json::array()))chamber=chamber||step.value("phase","")=="chamber";
 std::string previous;
 for(const auto&step:preparation.value("steps",Json::array())){
  const auto action=step.value("phase","");
  const bool current=action==phase;
  std::string group=action,label=step.value("label","");
  if(action=="initial_tool"){
   const auto selection=preparation.value("initial_tool",Json::object());
   auto head=selection.value("completed_head",std::string());
   if(current){
    const auto publication=data.value("openace_progress",Json::object());
    const auto operation=publication.value("operation",Json());
    std::string detail;
    if(operation.is_object()&&selection.value("session",Json()).is_string()&&
       publication.value("session",Json())==selection.value("session",Json())&&
       operation.value("id",Json()).is_string()&&operation.value("id",Json())!=selection.value("previous",Json())&&
       operation.value("kind","")=="select"&&operation.value("tool",Json())==selection.value("tool",Json())){
     for(const auto&step:operation.value("phases",Json::array())){
      const auto key=step.value("key","");
      const auto state=step.value("state","");
      if((key=="unload"||key=="feed"||key=="capture")&&state!="pending")
       head=operation.value("head",std::string());
      if(state=="active"&&key=="heat"){
       const auto temperature=filament_heating_temperature(data,operation);
       if(!temperature.empty())detail="Nozzle"+temperature;
      }
     }
     const auto operation_view=openace_operation_progress_view(operation,data.value("openace_step_message",false));
     const auto motion=operation_view.value("heading","");
     if(!motion.empty())detail=motion;
     view["detail_steps"]=operation_view.at("steps");
     const auto attempt=operation.value("attempt",0),total=operation.value("of",0);
     if(attempt>1&&total>=attempt){
      head=operation.value("head",std::string());
     }
     if(attempt>1&&total>=attempt&&!operation_view.value("step_message",false)){
      if(!detail.empty())detail+=" · ";
      detail+="Attempt "+std::to_string(attempt)+" of "+std::to_string(total);
     }
    }
    view["instruction"]=detail;
   }
   if(head.size()==2&&head[0]=='h'&&head[1]>='0'&&head[1]<='3')
    label="Load filament - "+head_label(head);
  }
  if(action=="preheat"||action=="homing"){group="prepare";label="Prepare printer";}
  else if(action=="bed"||action=="chamber"||action=="stabilizing"){
   group="temperatures";label=chamber?"Bed and chamber":"Bed temperature";
  }
  const std::string state=current?"running":reached?"pending":"complete";
  auto& rows=view["steps"];
  if(action=="initial_tool"||action=="nozzle")group="nozzle";
  const auto row_label=group=="nozzle"?"Prepare nozzle":label;
  if(rows.empty()||previous!=group)rows.push_back({{"label",row_label},{"state",state}});
  else {auto& last=rows.back();const auto prior=last.value("state","");
   last["state"]=prior=="running"||state=="running"?"running":prior=="complete"&&state=="complete"?"complete":"pending";
  }
  if(current){view["heading"]=action=="initial_tool"?label:step.value("label","");reached=true;}
  previous=group;
 }
 std::string values;
 auto append=[&](const std::string&label,double actual,double target){TempField::append(values,label,int(actual),int(target));};
 if(phase=="file"){
  const auto progress=preparation.value("file_progress",Json::object());
  const auto total=progress.value("total",0LL),done=progress.value("bytes",0LL);
  if(total>0&&done>=0&&done<=total)values="File checked: "+std::to_string(done*100/total)+"%";
 }else if(phase=="bed"||phase=="chamber"||phase=="stabilizing"){
  const auto temperatures=preparation.value("temperatures",Json::object());
  const auto bed=temperatures.value("bed",Json::object());
  const auto actual=bed.value("actual",Json());
  const double target=bed.value("target",0.);
  if(phase=="bed"&&actual.is_number()&&target>0){
   const auto measured=actual.get<double>();
   if(measured>target+2.)view["heading"]="Cooling bed";
   else if(measured<target-1.)view["heading"]="Heating bed";
   else view["heading"]="Bed temperature";
  }
  for(const auto*key:{"bed","chamber"}){
   const auto t=temperatures.value(key,Json::object());
   if(t.value("actual",Json()).is_number()&&t.value("target",0.)>0)append(std::strcmp(key,"bed")==0?"Bed":"Chamber",t["actual"].get<double>(),t["target"].get<double>());
  }
  if(phase=="stabilizing")values+="\nHold: "+std::to_string(int(preparation.value("hold_remaining",0.)+.9))+" s";
 }else if(phase=="mesh"){
  const auto mesh=preparation.value("mesh_progress",Json::object());
  const int point=mesh.value("point",0),total=mesh.value("total",0);
  if(point>0&&point<=total)values="Probing point "+std::to_string(point)+" of "+std::to_string(total);
 }else if(phase=="preheat"||phase=="nozzle"){
  for(const auto&head:data.value("heads",Json::array()))if(head.value("target",0.)>0){
   const auto id=head.value("id","");if(id.size()==2)append(head_label(id),head.value("actual",0.),head.value("target",0.));
  }
 }
 view["value"]=values;return view;
}
// The preparation view uses the Home card when its stock parent is available.
class StockPrintPreparation {
 std::vector<void*> hidden_;
 void*card_=nullptr;
 StockProgressPanel progress_;PageShell shell_;void*reopen_button_=nullptr;bool home_=false,stop_ready_=false,owns_=false;std::string closed_,stopped_,id_;
public:
 std::function<void()> stop;
 std::function<bool()> stop_without_fresh_status;
 ~StockPrintPreparation(){close();}
 void navigation(const char*name){
  home_=name&&std::strcmp(name,"main_page")==0;
  if(home_)closed_.clear(); // Home also reopens a dismissed preparation on the current page.
  else{close();owns_=false;}
 }
 // The live print's preparation is on screen, or was closed with VIEW
 // PROGRESS offered. Its step list shows openACE's start-up load and its
 // STOP ends the print, so no other openACE view opens for that load.
 bool owns()const{return owns_;}
 void close(){
  remove_reopen_button();
  progress_.close();shell_.close();
  stop_ready_=false;restore_card_flags();card_=nullptr;
 }
 bool hides(void*object)const{
  return shell_.active()&&std::find(hidden_.begin(),hidden_.end(),object)!=hidden_.end();
 }
 void before_stock_visibility_update(){
  if(shell_.active())restore_card_flags();
 }
 void after_stock_visibility_update(){
  if(shell_.active()&&stock_object_valid(card_))hide_card();
 }
 void update(const Json&data,void*stock_card=nullptr,void*resume_popup=nullptr){
  const auto preparation=data.value("print_preparation",Json::object());const auto id=preparation.value("id","");
  const auto mode=mode_of(data);
  owns_=home_&&mode.controlled()&&preparation.value("active",false)&&!id.empty()&&id!=stopped_;
  if(!owns_){close();return;}
  if(id==closed_){
   if(data.value("fresh",false)||data.value("display_fresh",false))show_reopen_button(stock_card);
   else remove_reopen_button();
   return;
  }
  remove_reopen_button();
  if(!data.value("fresh",false)){
   if(shell_.active()&&id==id_&&data.value("display_fresh",false)){
    const bool available=stop_without_fresh_status&&stop_without_fresh_status();
    stop_ready_=available;show_actions();
   }else close();
   return;
  }
  const bool popup=stock_object_valid(resume_popup);
  if(shell_.active()&&((popup&&card_!=resume_popup)||(!popup&&card_&&card_!=stock_card)))close();
  if(!shell_.active()){
   auto*screen=stock_function<void*(*)(void*)>(lv_disp_get_scr_act)(nullptr);
   if(!stock_object_valid(screen))return;
   if(popup)stock_card=resume_popup;
   const bool reuse=popup||(stock_object_valid(stock_card)
    &&stock_function<void*(*)(void*)>(lv_obj_get_parent)(stock_card)==screen);
   // The stock card or popup it replaces, otherwise the tab pane.
   surface::Area area;
   if(reuse){
    area.parent=stock_card;area.w=stock_function<int(*)(void*)>(lv_obj_get_content_width)(stock_card);
    area.h=stock_function<int(*)(void*)>(lv_obj_get_content_height)(stock_card);
   }else area=surface::tab_pane(screen);
   const int view_width=area.w,view_height=area.h;
   if(view_width<480||view_height<200)return;
   // A bare shell: the progress panel draws the title, steps and values;
   // STOP and CLOSE share the title row, CLOSE rightmost. Over the stock
   // card the shell stays transparent.
   PageShell::Layout layout;layout.title=layout.rule=layout.body=false;
   layout.opaque=!reuse;layout.bar_right=14;
   if(!shell_.open(area.parent,area.x,area.y,view_width,view_height,layout)){close();return;}
   if(!progress_.attach(shell_.root(),0,0,view_width,view_height-2,MyriadPro_Regular_22)){close();return;}
   shell_.pressed=[this](const std::string&id){pressed(id);};
   if(reuse)card_=stock_card;
  }
  stop_ready_=true;show_actions();
  if(!shell_.action("close")){close();return;}
  if(stock_object_valid(card_))hide_card();
  id_=id;auto view=print_preparation_view(data);
  view["title_width"]=stock_function<int(*)(void*)>(lv_obj_get_content_width)(shell_.root())-294;
  progress_.update(view);
 }
private:
 void remove_reopen_button(){
  if(stock_object_valid(reopen_button_))stock_function<void(*)(void*)>(lv_obj_del)(reopen_button_);
  reopen_button_=nullptr;
 }
 void show_reopen_button(void*stock_card){
  auto*screen=stock_function<void*(*)(void*)>(lv_disp_get_scr_act)(nullptr);
  if(!stock_object_valid(screen))return;
  const auto parent_of=stock_function<void*(*)(void*)>(lv_obj_get_parent);
  const bool reuse=stock_object_valid(stock_card)&&parent_of(stock_card)==screen;
  auto*parent=reuse?stock_card:screen;
  if(stock_object_valid(reopen_button_)&&parent_of(reopen_button_)==parent)return;
  remove_reopen_button();
  // Leave the stock status at the left and its print actions at the right,
  // at the top of the stock card or of the tab pane.
  surface::Area area;area.parent=parent;
  if(!reuse)area=surface::tab_pane(screen);
  // 180 px: "VIEW PROGRESS" in Bold 20 is 163 px; the caption box is 12 px
  // narrower than the button (tests/test_button_caption_fit.py).
  auto*button=stock_header_action(parent,"VIEW PROGRESS",area.x+150,area.y,180);
  if(!button)return;
  reopen_button_=button;
  const auto add_event=stock_function<void*(*)(void*,void(*)(void*),int,void*)>(lv_obj_add_event_cb);
  if(!add_event(button,&reopen_deleted,33,this)||!add_event(button,&reopen_pressed,7,this))remove_reopen_button();
 }
 static void reopen_deleted(void*event)noexcept{
  auto*self=static_cast<StockPrintPreparation*>(stock_function<void*(*)(void*)>(lv_event_get_user_data)(event));
  if(self)self->reopen_button_=nullptr;
 }
 static void reopen_pressed(void*event)noexcept{
  auto*self=static_cast<StockPrintPreparation*>(stock_function<void*(*)(void*)>(lv_event_get_user_data)(event));
  if(self&&self->home_)self->closed_.clear();
 }
 void hide_card(){
  const auto count=stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt)(card_);
  for(unsigned i=0;i<count;++i){
   auto*child=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(card_,int(i));
   if(child==shell_.root()||stock_function<bool(*)(void*,unsigned)>(lv_obj_has_flag)(child,1))continue;
   if(std::find(hidden_.begin(),hidden_.end(),child)==hidden_.end())hidden_.push_back(child);
   stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(child,1);
  }
 }
 void restore_card_flags(){
  for(auto*child:hidden_)
   if(stock_object_valid(child)&&stock_function<void*(*)(void*)>(lv_obj_get_parent)(child)==card_)
    stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag)(child,1);
  hidden_.clear();
 }
 void show_actions(){
  shell_.actions({ActionBar::Action("close","CLOSE"),ActionBar::Action("stop","STOP",stop_ready_)});
 }
 void pressed(const std::string&id){
  if(!shell_.active())return;
  if(id=="stop"){if(!stop_ready_||!stop)return;stop();stopped_=id_;close();}
  else if(id=="close"){closed_=id_;close();}
 }
};
}}
