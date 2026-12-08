// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui/progress_panel.hpp"
#include "filament_progress_view.hpp"
#include "ui/temp_field.hpp"
#include "ui/surface.hpp"
#include <cstring>
namespace wmp_ui { namespace native {
inline Json openace_paused_selection_view(const Json&data){
 if(data.value("job",Json::object()).value("state","")!="paused")return Json();
 const auto publication=data.find("openace_progress");
 if(publication==data.end()||!publication->is_object())return Json();
 const auto operation=publication->find("operation");
 if(operation==publication->end()||!operation->is_object()||
    !operation->value("result",Json()).is_null())return Json();
 return openace_filament_progress_view(data,operation->value("id",""),operation->value("head",""),false);
}
inline Json resume_progress_view(const Json&data);
inline std::string resume_temperature_values(const Json&data){
 std::string temperatures;
 for(const auto&head:data.value("heads",Json::array())){
  const auto target=head.value("target",0.0);const auto id=head.value("id","");
  if(target>0&&id.size()==2&&id[0]=='h'&&id[1]>='0'&&id[1]<='3'){
   TempField::append(temperatures,head_label(id),int(head.value("actual",0.0)),int(target));
  }
 }
 return temperatures;
}
inline Json openace_resume_progress_view(const Json&data,bool awaiting=false){
 if(!data.value("fresh",false)||data.value("job",Json::object()).value("state","")!="paused")return Json();
 const auto phase=data.value("openace_resuming","");
 if(phase=="filament"){
  auto view=openace_paused_selection_view(data);
  if(view.is_null())view={{"instruction","Preparing filament..."},{"steps",Json::array()}};
  view["title"]="Resuming paused print";
  return view;
 }
 if(phase=="printer"){
  auto view=resume_progress_view(data);
  if(data.value("resume_progress",Json::object()).value("phase","").empty()){
   view["instruction"]="Heating and returning to the print...";
   view["value"]=resume_temperature_values(data);
  }
  return view;
 }
 if(awaiting)return {{"title","Resuming paused print"},{"instruction","Requesting resume..."}};
 return Json();
}
inline std::string openace_home_operation_caption(const Json&data){
 if(!mode_of(data).openace())return {};
 const auto state=data.value("job",Json::object()).value("state","");
 const auto resume=data.value("openace_resuming","");
 if(state!="printing"&&(state!="paused"||resume.empty()))return {};
 if(resume=="printer"){
  const auto phase=data.value("resume_progress",Json::object()).value("phase","");
  if(phase=="returning")return "Resuming: returning to print";
  for(const auto&head:data.value("heads",Json::array())){
   const auto target=head.value("target",0.),actual=head.value("actual",0.);
   const auto id=head.value("id","");
   if(target>0&&actual+2.5<target&&id.size()==2&&id[0]=='h'&&id[1]>='0'&&id[1]<='3')
    return "Resuming: heating "+head_label(id)+" "+TempField::value(int(actual),int(target));
  }
  return "Resuming: preparing printer";
 }
 const auto publication=data.value("openace_progress",Json::object());
 const auto operation=publication.value("operation",Json());
 const auto busy=data.value("operation",Json::object()).value("owner_detail",Json());
 if(!operation.is_object()||!operation.value("result",Json(false)).is_null()||
    publication.value("session",Json())!=data.value("session",Json())){
  if(resume=="filament")return "Resuming: preparing filament";
  if(busy.is_object())return busy.value("kind","")=="select"?"Changing filament...":"ACE operation in progress...";
  const auto preparation=data.find("print_preparation");
  if(preparation!=data.end()&&preparation->is_object()&&preparation->value("active",false)&&
     preparation->value("phase","")=="bed"){
   const auto bed=preparation->value("temperatures",Json::object()).value("bed",Json::object());
   const auto actual=bed.value("actual",Json());
   const auto target=bed.value("target",0.);
   if(target>0&&actual.is_number()){
    const auto measured=actual.get<double>();
    if(measured<target-1.||measured>target+2.)
     return std::string(measured>target?"Cooling bed: ":"Heating bed: ")+TempField::value(int(measured),int(target));
   }
  }
  return {};
 }
 const auto kind=operation.value("kind","");
 const std::string prefix=resume=="filament"?"Resuming: ":kind=="select"?"Changing filament: ":"ACE: ";
 // With openACE step messages the running message names the step (for
 // example "Pushing A2 to the nozzle of Head 2"); older openACE gets the phase.
 const auto message=operation.value("message",std::string());
 auto step=data.value("openace_step_message",false)&&operation.value("result",Json()).is_null()&&!message.empty()
  ?message:openace_motion_detail(operation);
 if(step.empty()){
  static const std::map<std::string,std::string> phases={{"position","positioning"},{"heat","heating"},
   {"unload","unloading"},{"feed","feeding"},{"capture","capturing"},{"purge","purging"}};
  for(const auto&row:operation.value("phases",Json::array())){
   const auto found=phases.find(row.value("key",""));
   if(row.value("state","")=="active"&&found!=phases.end()){
    step=found->second;
    if(found->first=="heat")step+=filament_heating_temperature(data,operation);
    break;
   }
  }
 }
 if(step.empty())step="preparing";
 else if(step.front()>='A'&&step.front()<='Z')step.front()+=('a'-'A');
 const auto attempt=operation.value("attempt",0),total=operation.value("of",0);
 if(attempt>1&&total>=attempt)step+=" (attempt "+std::to_string(attempt)+"/"+std::to_string(total)+")";
 return prefix+step;
}
inline Json openace_runout_reload_view(const Json&data){
 if(!mode_of(data).openace())return Json();
 const auto publication=data.find("openace_progress");
 if(publication==data.end()||!publication->is_object())return Json();
 const auto operation=publication->find("operation");
 if(operation==publication->end()||!operation->is_object()||
    operation->value("origin","")!="runout_auto_load")return Json();
 auto view=openace_paused_selection_view(data);
 if(!view.is_null())view["title"]="Reloading filament";
 return view;
}
inline Json resume_progress_view(const Json&data){
 Json view={{"title","Resuming paused print"},{"steps",Json::array()}};
 if(!data.value("fresh",false)){view["instruction"]="Waiting for printer status...";return view;}
 const auto phase=data.value("resume_progress",Json::object()).value("phase","");
 if(phase.empty()){view["instruction"]="Preparing to resume...";return view;}
 if(phase=="toolchange"){view["instruction"]="Retrying tool change...";return view;}
 const bool preheating=phase=="preheating";
 const int active=phase=="checking"?0:(phase=="heating"||preheating)?1:phase=="returning"?2:-1;
 if(active<0)return view;
 const char*steps[]={"Check printer","Heat bed and nozzle","Return to print"};
 if(preheating)view["steps"].push_back({{"label","Preheat nozzle"},{"state","running"}});
 else for(int i=0;i<3;++i)view["steps"].push_back({{"label",steps[i]},{"state",i==active?"running":i<active&&!preheating?"complete":"pending"}});
 if(active==1)view["value"]=resume_temperature_values(data);
 return view;
}
// The vendor owns the containing popup and its removal. The shared panel is
// its child; deletion clears all retained widgets. No command or busy flag.
class StockResumeProgress {
 static constexpr int stop_column=105; // Home's Stop action, right of the tab pane
 StockProgressPanel panel_,automatic_;
 bool home_=false;void*preparation_popup_=nullptr;
public:
 void navigation(const char*name){
  home_=name&&std::strcmp(name,"main_page")==0;
  if(!home_){automatic_.close();preparation_popup_=nullptr;}
 }
 void update_automatic(const Json&data,bool allowed){
  const auto view=allowed&&home_?openace_runout_reload_view(data):Json();
  if(view.is_null()){automatic_.close();return;}
  if(!automatic_.attached()){
   const auto pane=surface::tab_pane();if(!pane.valid())return;
   // Cover the competing Resume action and leave Stop at the right.
   if(!automatic_.attach(pane.parent,pane.x,pane.y,pane.w-stop_column,pane.h))return;
  }
  automatic_.update(view);
 }
 void*preparation_popup(const Json&data){
  const auto prep=data.value("print_preparation",Json::object());
  if(!home_||!data.value("fresh",false)||!mode_of(data).openace()||
     !prep.is_object()||!prep.value("active",false)||!prep.value("resume_replay",false)){
   preparation_popup_=nullptr;return nullptr;
  }
  panel_.close();
  if(!stock_object_valid(preparation_popup_))preparation_popup_=find_popup();
  return preparation_popup_;
 }
 void update(const Json&data,bool awaiting=false){
  if(stock_object_valid(preparation_popup_)){panel_.close();return;}
  const auto mode=mode_of(data);
  Json view;
  if(mode.openace()){
   view=openace_resume_progress_view(data,awaiting);
   if(view.is_null()){panel_.close();return;}
   view["title"]="Resuming paused print";
  }else if(!mode.standalone()){panel_.close();return;}
  if(!panel_.attached()){
   auto*parent=find_popup();
   if(!parent)return;
   const int width=lv::fn<int(*)(void*)>(lv_obj_get_content_width)(parent);
   const int height=lv::fn<int(*)(void*)>(lv_obj_get_content_height)(parent);
   if(!panel_.attach(parent,0,0,width,height))return;
  }
  panel_.update(mode.standalone()?resume_progress_view(data):view);
 }
private:
 static void*find_popup(){
 auto fn_valid=lv::fn<bool(*)(void*)>(lv_obj_is_valid);
 auto*top=lv::fn<void*(*)(void*)>(lv_disp_get_layer_top)(nullptr);
 if(!fn_valid(top))return nullptr;
 struct Item{void*node;unsigned depth;};Item pending[64];unsigned count=1,visited=0;pending[0]={top,0};
 while(count&&visited++<64){
  const auto item=pending[--count];auto*n=item.node;
  if(!fn_valid(n)||lv::fn<bool(*)(void*,unsigned)>(lv_obj_has_flag)(n,1))continue;
  if(lv::fn<bool(*)(void*,const void*)>(lv_obj_check_type)(n,reinterpret_cast<const void*>(lv_label_class))){
   const char*raw=lv::fn<const char*(*)(void*)>(lv_label_get_text)(n);
   const std::string old=raw?raw:"";
   if(old=="Resuming print..."){
    auto*parent=lv::fn<void*(*)(void*)>(lv_obj_get_parent)(n);
    // The stock label sits in a short animation/content row. Use the
    // containing popup so all three steps fit at the readable text size.
    for(unsigned depth=0;depth<3&&fn_valid(parent);++depth){
     if(lv::fn<int(*)(void*)>(lv_obj_get_content_height)(parent)>=240)break;
     auto*ancestor=lv::fn<void*(*)(void*)>(lv_obj_get_parent)(parent);
     if(!fn_valid(ancestor)||ancestor==top)break;
     parent=ancestor;
    }
    return fn_valid(parent)&&parent!=top?parent:nullptr;
   }
  }
  if(item.depth>=4)continue;
  const auto children=lv::fn<unsigned(*)(void*)>(lv_obj_get_child_cnt)(n);
  for(unsigned i=0;i<children&&count<64;++i)pending[count++]={lv::fn<void*(*)(void*,int)>(lv_obj_get_child)(n,int(i)),item.depth+1};
 }
 return nullptr;
 }
};
}}
