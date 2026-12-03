// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_api.hpp"
#include "button_caption.hpp"
#include <algorithm>
#include "stock_dialog_backdrop.hpp"
#include "../model.hpp"
namespace wmp_ui { namespace native {
inline bool openace_resume_disconnected(const Json&attention){
 return attention.is_object()&&attention.value("code",Json())==Json("unit_disconnected")
  &&attention.value("resume",Json())==Json(false);
}
// One invitation per captured pause. LOAD opens a review, never a command.
class StockPausePrompt {
 void*root_=nullptr,*panel_=nullptr,*screen_=nullptr,*load_=nullptr,*resume_=nullptr,*body_=nullptr;
 std::string shown_,dismissed_,body_text_;int ready_=-1,review_head_=-1;
 static void label(void*p,const std::string&text){stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(p,lv::theme::text,0);stock_function<void(*)(void*,const char*)>(lv_label_set_text)(p,text.c_str());stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(p,reinterpret_cast<void*>(MyriadPro_Regular_22),0);}
 static bool openace_retry(const Json&d){
  return mode_of(d).openace()&&d.value("openace_pause_attention",Json()).is_object();
 }
 static std::string key(const Json&d){
  if(openace_retry(d)){
   const auto&row=d.at("openace_pause_attention");
   std::string request;
   const auto progress=d.find("openace_progress");
   if(progress!=d.end()&&progress->value("session",Json())==d.value("session",Json())){
    const auto operation=progress->find("operation");
    if(operation!=progress->end()&&operation->is_object()&&
       operation->value("head",Json())==row.value("head",Json())&&operation->value("tool",Json())==row.value("tool",Json()))
     request=operation->value("id","");
   }
   return d.value("session","")+":"+Json::array({row.at("code"),row.value("head",Json()),row.value("source",Json()),row.value("tool",Json()),
                                                 request}).dump();
  }
  return d.value("session","")+":"+d.value("paused_filament",Json::object()).value("origin",Json::object()).dump();
 }
 void*button(const char*text,int x,int y,int width){
  auto*b=stock_function<void*(*)(void*)>(lv_obj_create)(panel_);stock_dialog_backdrop(b);
  lv::place_aligned(b,x,y,width,56);auto*l=stock_function<void*(*)(void*)>(lv_label_create)(b);label(l,text);center_button_caption(b,l,text);
  stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(l,reinterpret_cast<void*>(MyriadPro_Bold_24),0);
  lv::place_aligned(l,4,8,width-8,40);
  lv::on_event<StockPausePrompt,&StockPausePrompt::pressed>(b,7,this);return b;
 }
public:
 std::function<void(unsigned)> review;
 std::function<bool()> resume;
 static bool eligible(const Json&d){
  if(openace_retry(d))return true;
  if(!paused_filament_for(d)||d["paused_filament"].value("serviced",false))return false;
  for(const auto*k:{"filament_operation","toolhead_operation"}){
   const auto op=d.value(k,Json::object());const auto state=op.value("state","");
   if(state=="pending"||state=="running"||(!mode_of(d).standalone()&&(state=="unknown"||(state=="failed"&&!op.value("recovered",false)))))return false;
  }
  const auto head=d["paused_filament"].value("head","");
  for(const auto&h:d.value("heads",Json::array()))if(h.value("id","")==head)
   return h.value("loaded",Json::object()).value("state","")=="empty";
  return false;
 }
 void close(){auto*p=root_;root_=panel_=screen_=load_=resume_=body_=nullptr;shown_.clear();body_text_.clear();ready_=review_head_=-1;if(stock_object_valid(p))stock_function<void(*)(void*)>(lv_obj_del)(p);}
 void dismiss(){if(!shown_.empty())dismissed_=shown_;close();}
 void update(const Json&d,bool allow=true){
  auto*screen=stock_function<void*(*)(void*)>(lv_disp_get_scr_act)(nullptr);
  if(!allow||!stock_object_valid(screen)||(stock_object_valid(root_)&&screen_!=screen)){close();return;}
  if(!d.value("fresh",false)){if(stock_object_valid(root_))readiness(false,"Waiting for printer status...",false);return;}
  if(!eligible(d)){
   if(mode_of(d).openace()&&d.value("job",Json::object()).value("state","")!="paused")dismissed_.clear();
   close();return;
  }
  const auto id=key(d);if(id==dismissed_){close();return;}
  const bool can_resume=openace_retry(d)&&!openace_resume_disconnected(d.at("openace_pause_attention"));
  if(stock_object_valid(root_)&&screen_==screen&&shown_==id){readiness(true,guidance(d),can_resume);return;}
  close();if(!stock_object_valid(screen))return;
  screen_=screen;shown_=id;root_=stock_function<void*(*)(void*)>(lv_obj_create)(screen);if(!root_){shown_.clear();return;}
  if(!lv::on_event<StockPausePrompt,&StockPausePrompt::deleted>(root_,33,this)){close();return;}
  stock_function<void(*)(void*,const void*,unsigned)>(lv_obj_add_style)(root_,reinterpret_cast<void*>(0x463c8d8),0);
  stock_dialog_backdrop(root_);
  const int w=stock_function<int(*)(void*)>(lv_obj_get_width)(screen),h=stock_function<int(*)(void*)>(lv_obj_get_height)(screen);
  lv::place_aligned(root_,0,0,w,h);
  const int pw=std::min(560,w-24),ph=std::min(280,h-24);
  panel_=stock_function<void*(*)(void*)>(lv_obj_create)(root_);if(!panel_){close();return;}
  stock_dialog_backdrop(panel_);lv::place_aligned(panel_,(w-pw)/2,(h-ph)/2,pw,ph);
  stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(panel_,lv::theme::card,0);
  stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(panel_,255,0);
  const bool retry=openace_retry(d);
  const auto head=retry?d.at("openace_pause_attention").value("head",Json()):d["paused_filament"].value("head",Json());
  auto caption=retry?std::string("Print paused"):std::string("Filament needed");
  if(head.is_string()){
   const auto id=head.get<std::string>();
   if(id.size()==2&&id[0]=='h'&&id[1]>='0'&&id[1]<='3')caption+=" - "+head_label(id);
  }
  auto*title=stock_function<void*(*)(void*)>(lv_label_create)(panel_);label(title,caption);lv::place_aligned(title,16,16,pw-32,36);
  if(!retry)review_head_=head.get_ref<const std::string&>()[1]-'0';
  if(retry){resume_=button("RESUME",16,ph-72,pw/2-24);button("CLOSE",pw/2+8,ph-72,pw/2-24);}
  else{load_=button("LOAD",16,ph-72,pw/2-24);button("CANCEL",pw/2+8,ph-72,pw/2-24);}
  auto*body=stock_function<void*(*)(void*)>(lv_obj_create)(panel_);stock_dialog_backdrop(body);lv::place_aligned(body,16,58,pw-32,ph-146);
  stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(body,16);stock_function<void(*)(void*,int)>(lv_obj_set_scroll_dir)(body,12);
  body_=stock_function<void*(*)(void*)>(lv_label_create)(body);readiness(true,guidance(d),can_resume);
  stock_function<void(*)(void*,int,int)>(lv_obj_set_pos)(body_,0,0);stock_function<void(*)(void*,int)>(lv_obj_set_width)(body_,pw-40);stock_function<void(*)(void*,int)>(lv_label_set_long_mode)(body_,0);
 }
private:
 static std::string guidance(const Json&d){
  if(openace_retry(d)){
   const auto&notice=d.at("openace_pause_attention");
   const auto message=notice.value("message","");
   if(!message.empty())return message;
   return notice.value("resume",false)?"Check the filament path, then use Resume.":"Check the filament path.";
  }
  for(const auto*key:{"filament_operation","toolhead_operation"}){
   const auto op=d.value(key,Json::object());const auto state=op.value("state","");
   if(mode_of(d).standalone()&&(state=="unknown"||(state=="failed"&&!op.value("recovered",false))))
    return "Check the filament in the head, then press Load. The print stays paused.";
  }
  return "The print is paused. Load filament into this head, then use Resume when ready.";
 }
 void readiness(bool ready,const std::string&text,bool can_resume){
  if(stock_object_valid(resume_)){
   const bool hidden=stock_function<bool(*)(void*,unsigned)>(lv_obj_has_flag)(resume_,1);
   if(hidden==can_resume)stock_function<void(*)(void*,unsigned)>(can_resume?lv_obj_clear_flag:lv_obj_add_flag)(resume_,1);
  }
  if(ready_!=int(ready)&&stock_object_valid(load_)){
   stock_function<void(*)(void*,unsigned)>(ready?lv_obj_clear_state:lv_obj_add_state)(load_,128);
   auto*caption=stock_function<void*(*)(void*,int)>(lv_obj_get_child)(load_,0);
   stock_function<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(caption,ready?lv::theme::text:lv::theme::muted,0);
  }
  ready_=int(ready);
  if(text!=body_text_){label(body_,text);body_text_=text;}
 }
 void deleted(void*e){
  auto*o=this;
  if(o&&stock_function<void*(*)(void*)>(lv_event_get_target)(e)==o->root_){o->root_=o->panel_=o->screen_=o->load_=o->resume_=o->body_=nullptr;o->shown_.clear();}
 }
 void pressed(void*e){
  auto*o=this;if(!o||!stock_object_valid(o->root_))return;
  if(stock_function<void*(*)(void*)>(lv_disp_get_scr_act)(nullptr)!=o->screen_){o->close();return;}
  auto*target=stock_function<void*(*)(void*)>(lv_event_get_target)(e);
  if(target==o->resume_){
   if(o->ready_==1&&!stock_function<bool(*)(void*,unsigned)>(lv_obj_has_flag)(target,1)&&o->resume&&o->resume())o->dismiss();
   return;
  }
  const bool load=target==o->load_;
  if(!load){o->dismiss();return;}
  if(o->ready_!=1||o->review_head_<0)return;
  const auto head=unsigned(o->review_head_);
  o->dismiss();if(o->review)o->review(head);
 }
};
}}
