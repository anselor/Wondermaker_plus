// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// ControlSet: keyed buttons and labels placed directly in a stock content
// object, the host for HeadTabs, JogPad and TempField. A control is created
// on the first request for its id and moved, resized and re-captioned on
// later requests. Buttons use the vendor button style and pressed style.
//
// The stock page owns the objects: mount() with a new content object forgets
// the previous controls without deleting them, and a deleted object drops
// out of the set. pressed(id) runs for a click on a control of the current
// content that is enabled through enabled() and not hidden.
#include "lv.hpp"
#include "../button_caption.hpp"
#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <string>
#include <utility>
namespace wmp_ui { namespace native {
class ControlSet{
public:
 static constexpr std::uintptr_t button_style=0x463c8e8,pressed_style=0x463c8f8;
 static constexpr std::uintptr_t selected_style=0x463c918,unselected_style=0x463c908;
 std::function<void(const std::string&)> pressed;
 ControlSet()=default;
 ControlSet(const ControlSet&)=delete;
 ControlSet&operator=(const ControlSet&)=delete;
 void*content()const{return content_;}
 void mount(void*content){if(content_!=content){content_=content;objects_.clear();icons_.clear();}}
 bool has(const std::string&id)const{return objects_.count(id)!=0;}
 // Object and caption label (the same object for a label). Throws for an
 // unknown id.
 std::pair<void*,void*> widgets(const std::string&id)const{return objects_.at(id);}
 void button(const std::string&id,const std::string&text,int x,int y,int w,int h){control(id,text,x,y,w,h,true);}
 void label(const std::string&id,const std::string&text,int x,int y,int w,int h){control(id,text,x,y,w,h,false);}
 void visible(const std::string&id,bool show){auto it=objects_.find(id);if(it!=objects_.end())lv::hidden(it->second.first,!show);}
 // Recorded even before the control exists; a disabled control ignores taps.
 void enabled(const std::string&id,bool enable){enabled_[id]=enable;auto it=objects_.find(id);if(it!=objects_.end())lv::enabled(it->second.first,enable);}
 // The vendor's selected/unselected styles, including colour and border.
 void selection(const std::string&id,bool selected){
  auto*object=objects_.at(id).first;
  for(auto style:{unselected_style,selected_style})
   lv::fn<void(*)(void*,const void*,unsigned)>(lv_obj_remove_style)(object,reinterpret_cast<void*>(style),0);
  lv::add_style(object,selected?selected_style:unselected_style);
 }
 void text_colour(const std::string&id,std::uint32_t rgb){lv::colour(objects_.at(id).second,rgb);}
 // A stock image (path) centred in the control, size x size, recoloured to
 // rgb (0: as drawn). Not clickable: taps reach the control.
 void icon(const std::string&id,const std::string&path,int size,std::uint32_t rgb){
  auto*object=objects_.at(id).first;auto&entry=icons_[id];
  if(!lv::valid(entry.object)||lv::parent(entry.object)!=object){entry=Icon();entry.object=lv::fn<void*(*)(void*)>(lv_img_create)(object);if(!entry.object)return;}
  if(entry.path!=path){entry.path=path;lv::fn<void(*)(void*,const void*)>(lv_img_set_src)(entry.object,entry.path.c_str());}
  lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(entry.object,2);
  const int w=lv::fn<int(*)(void*)>(lv_obj_get_content_width)(object),h=lv::fn<int(*)(void*)>(lv_obj_get_content_height)(object);
  lv::place_aligned(entry.object,(w-size)/2,(h-size)/2,size,size);
  lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_img_recolor)(entry.object,rgb,0);
  lv::fn<void(*)(void*,unsigned char,unsigned)>(lv_obj_set_style_img_recolor_opa)(entry.object,rgb?255:0,0);
 }
private:
 struct Binding{ControlSet*owner;void*object;void*content;std::string id;};
 struct Icon{void*object=nullptr;std::string path;};std::map<std::string,Icon>icons_;
 std::list<Binding> bindings_;std::map<std::string,std::pair<void*,void*>> objects_;std::map<std::string,bool> enabled_;
 void*content_=nullptr;
 void control(const std::string&id,const std::string&text,int x,int y,int w,int h,bool clickable){
  auto it=objects_.find(id);
  if(it==objects_.end()){
   void*object=lv::fn<void*(*)(void*)>(clickable?lv_btn_create:lv_label_create)(content_);
   if(!object)return;
   void*caption=object;
   if(clickable){
    lv::add_style(object,button_style);lv::add_style(object,pressed_style,0x20);
    caption=lv::fn<void*(*)(void*)>(lv_label_create)(object);
   }
   lv::style_label(caption,lv::theme::font_body,lv::theme::text);
   bindings_.push_back({this,object,content_,id});auto*b=&bindings_.back();
   lv::fn<void*(*)(void*,void(*)(void*),int,void*)>(lv_obj_add_event_cb)(object,&event,0,b);
   it=objects_.emplace(id,std::make_pair(object,caption)).first;
  }
  auto*object=it->second.first;auto*caption=it->second.second;
  lv::place_aligned(object,x,y,w,h);
  lv::text(caption,text);
  if(clickable)center_button_caption(object,caption,text);
 }
 static void event(void*e)noexcept{
  try{
   auto*b=static_cast<Binding*>(lv::fn<void*(*)(void*)>(lv_event_get_user_data)(e));if(!b)return;auto*owner=b->owner;
   const int code=lv::event_code(e);
   if(code==lv::event_delete){
    auto it=owner->objects_.find(b->id);if(it!=owner->objects_.end()&&it->second.first==b->object)owner->objects_.erase(it);
    for(auto i=owner->bindings_.begin();i!=owner->bindings_.end();++i)if(&*i==b){owner->bindings_.erase(i);break;}
   }else if(code==lv::event_clicked&&owner->content_==b->content){
    if(owner->enabled_.count(b->id)&&!owner->enabled_.at(b->id))return;
    if(lv::has_hidden_flag(b->object))return;
    const auto id=b->id;if(owner->pressed)owner->pressed(id);
   }
  }catch(...){}
 }
};
}}
