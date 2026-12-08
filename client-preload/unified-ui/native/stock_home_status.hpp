// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui/progress_panel.hpp"
#include "ui/stock_header_action.hpp"
#include "ui/procedure_view.hpp"
#include "ui/page_shell.hpp"
#include <functional>
namespace wmp_ui { namespace native {
// Standalone Home presentation; transport and operation authority stay in Runtime.
// Header actions are an ActionBar (primary rightmost, secondary to its left).
// The prominent STOP is a local button centred low in the panel. The card is a
// PageShell without title, rule or body.
class StockHomeStatus {
 PageShell shell_;void*stop_=nullptr;StockProgressPanel progress_;ActionBar bar_;
 bool done_=false,enabled_=false;int width_=0,height_=0;std::string rendered_title_,rendered_message_;
 std::function<void()> primary_callback_,secondary_callback_;
 void deleted(void*){stop_=nullptr;}
 bool usable()const{
  return visible()&&lv::shown_under(shell_.root(),stock_function<void*(*)(void*)>(lv_disp_get_layer_sys)(nullptr),20);
 }
 void run(bool primary){
  if(!usable())return;
  auto callback=primary?primary_callback_:secondary_callback_;if(callback)callback();
 }
 void action(const std::string&id){run(id=="primary");}
 void stop_pressed(void*e){
  if(stock_function<int(*)(void*)>(lv_event_get_code)(e)!=7)return;
  auto*target=stock_function<void*(*)(void*)>(lv_event_get_target)(e);
  if(target!=stop_||!stock_object_valid(target)||stock_function<bool(*)(void*,unsigned)>(lv_obj_has_flag)(target,1)
     ||stock_function<bool(*)(void*,unsigned)>(lv_obj_has_state)(target,128))return;
  run(true);
 }
public:
 std::function<void()>cancel,done;
 bool visible()const{return shell_.active();}
 void close(){
  rendered_title_.clear();rendered_message_.clear();done_=enabled_=false;progress_.close();bar_.clear();
  stop_=nullptr;shell_.close();
 }
 // Over the parent's content area.
 bool show(void*parent){
  surface::Area area;area.parent=parent;
  if(stock_object_valid(parent)){
   area.w=stock_function<int(*)(void*)>(lv_obj_get_content_width)(parent);area.h=stock_function<int(*)(void*)>(lv_obj_get_content_height)(parent);
  }
  return show(area);
 }
 // On a surface: homing progress on the tab pane; the bed-lowering fault and
 // Raise bed prompts on the full screen.
 bool show(const surface::Area&area){
  close();if(!stock_object_valid(area.parent))return false;
  const int w=area.w,h=area.h;
  if(w<360||h<200)return false;
  PageLayout layout;layout.title=layout.rule=layout.body=false;
  if(!shell_.open(area.parent,area.x,area.y,w,h,layout))return false;
  auto*root=shell_.root();width_=w;height_=h;
  if(!lv::on_event<StockHomeStatus,&StockHomeStatus::deleted>(root,33,this)
     ||!progress_.attach(root,0,0,w,h)){close();return false;}
  stop_=stock_header_action(root,"STOP",(w-stop_w)/2,(h-stop_h)*2/3,stop_w,stop_h,stop_h);
  if(!stop_||!lv::on_event<StockHomeStatus,&StockHomeStatus::stop_pressed>(stop_,7,this)){close();return false;}
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(stop_,0xffb42318U,0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(stop_,255,0);
  stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(stop_,1);
  bar_.attach(root,w-8,0,action_w,action_h);bar_.pressed=[this](const std::string&id){action(id);};
  bar_.set({ActionBar::Action("primary","CANCEL")});
  return true;
 }
 // Header actions fit the longest caption on one line: "Raise bed 25 mm"
 // measures 162 px and "RAISE MORE" 123 px in the stock bold 20 font.
 static constexpr int action_w=180,action_h=40,stop_w=220,stop_h=64;
 // An empty caption shows no action. prominent_stop shows the primary as the
 // centred red STOP; a secondary action stays in the header.
 void prompt(const std::string&title,const std::string&message,
             const std::string&primary,std::function<void()> run={},
             const std::string&secondary={},std::function<void()> back={},bool prominent_stop=false){
  if(!visible())return;
  primary_callback_=std::move(run);secondary_callback_=std::move(back);
  const bool stop=prominent_stop&&!primary.empty();
  stock_function<void(*)(void*,unsigned)>(stop?lv_obj_clear_flag:lv_obj_add_flag)(stop_,1);
  if(stop)stock_header_action_caption(stop_,primary,bool(primary_callback_),stop_h);
  std::vector<ActionBar::Action> actions;
  if(!primary.empty()&&!stop)actions.push_back({"primary",primary,bool(primary_callback_)});
  if(!secondary.empty())actions.push_back({"secondary",secondary,bool(secondary_callback_)});
  bar_.set(actions);
  progress_.update({{"title",title},{"title_width",width_-(secondary.empty()?action_w+24:2*action_w+32)},
                    {"instruction",message},{"steps",Json::array()}});
 }
 void update(const std::string&title,const std::string&message,bool terminal,bool cancel_available){
  if(!visible())return;
  if(rendered_title_==title&&rendered_message_==message&&done_==terminal&&enabled_==(terminal||cancel_available))return;
  rendered_title_=title;rendered_message_=message;done_=terminal;enabled_=terminal||cancel_available;
  prompt(title,message,terminal?"DONE":"CANCEL",enabled_?(terminal?done:cancel):std::function<void()>{});
 }
 // The header action with this id ("primary" or "secondary"), or null.
 void*header_action(const std::string&id)const{return bar_.button(id);}
};
// Frozen XYZ screen click ids. Invalid/stale/hidden controls never dispatch.
inline int stock_home_action(void*event){
 if(!event||stock_function<int(*)(void*)>(lv_event_get_code)(event)!=7)return -1;
 const auto action=reinterpret_cast<std::uintptr_t>(stock_function<void*(*)(void*)>(lv_event_get_user_data)(event));
 if(action>15)return -1;
 return lv::usable_under(stock_function<void*(*)(void*)>(lv_event_get_target)(event),lv::active_screen(),20)?int(action):-1;
}
}}
