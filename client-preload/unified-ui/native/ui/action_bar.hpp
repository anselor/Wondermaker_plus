// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// ActionBar (phase 6 stage 3): header actions at the right of a page header,
// each a fixed finger-sized target (128x48 unless the bar sets its own size),
// with one click dispatch by id. The caption is centred in the top
// caption_height pixels of the target (the whole target by default). A hidden
// action keeps its slot, so the actions to its left do not move.
#include "lv.hpp"
#include "../stock_header_action.hpp"
#include <functional>
#include <string>
#include <vector>
namespace wmp_ui { namespace native {

class ActionBar {
public:
 struct Action{std::string id,caption;bool enabled,shown;Action(std::string i,std::string c,bool e=true,bool s=true):id(std::move(i)),caption(std::move(c)),enabled(e),shown(s){}};
 static constexpr int default_width=128,default_height=48,gap=8;
 std::function<void(const std::string&)> pressed;
 // Actions are laid out right to left from right_x (their right edge). Every
 // action in one bar has the same width and height.
 void attach(void*parent,int right_x,int y,int width=default_width,int height=default_height){
  parent_=parent;right_=right_x;y_=y;width_=width;height_=height;caption_height_=height;spacing_=gap;rendered_.clear();
 }
 // caption_height 0: the whole target.
 void attach(void*parent,int right_x,int y,int width,int height,int caption_height){attach(parent,right_x,y,width,height);caption_height_=caption_height>0?caption_height:height;}
 // A bar with its own spacing between actions.
 void attach(void*parent,int right_x,int y,int width,int height,int spacing,int caption_height){attach(parent,right_x,y,width,height,caption_height);spacing_=spacing;}
 int width()const{return width_;}
 int height()const{return height_;}
 // The first action is rightmost. An unchanged set redraws nothing.
 void set(const std::vector<Action>&actions){
  std::vector<std::string> key;for(const auto&a:actions)key.push_back(a.id+"|"+a.caption+(a.enabled?"|1":"|0")+(a.shown?"|1":"|0"));
  if(key==rendered_&&all_valid())return;
  rendered_=key;
  while(buttons_.size()>actions.size()){auto*b=buttons_.back().object;buttons_.pop_back();if(lv::valid(b))lv::fn<void(*)(void*)>(lv_obj_del)(b);}
  for(std::size_t i=0;i<actions.size();++i){
   const int x=right_-int(i+1)*width_-int(i)*spacing_;
   if(i==buttons_.size()||!lv::valid(buttons_[i].object)){
    auto*b=stock_header_action(parent_,actions[i].caption,x,y_,width_,height_,caption_height_);
    if(!b)return;
    lv::on_event<ActionBar,&ActionBar::clicked>(b,lv::event_clicked,this);
    if(i==buttons_.size())buttons_.push_back({b,""});else buttons_[i].object=b;
   }
   buttons_[i].id=actions[i].id;
   stock_object_place(buttons_[i].object,x,y_,width_,height_);
   stock_header_action_caption(buttons_[i].object,actions[i].caption,actions[i].enabled,caption_height_);
   lv::hidden(buttons_[i].object,!actions[i].shown);
  }
 }
 // Drops the buttons without deleting them (their parent is being deleted).
 void forget(){buttons_.clear();rendered_.clear();}
 void clear(){for(auto&b:buttons_)if(lv::valid(b.object))lv::fn<void(*)(void*)>(lv_obj_del)(b.object);buttons_.clear();rendered_.clear();}
 // The visible button for this id, or null.
 void*button(const std::string&id)const{for(const auto&b:buttons_)if(b.id==id&&lv::valid(b.object)&&!lv::has_hidden_flag(b.object))return b.object;return nullptr;}
private:
 struct Button{void*object;std::string id;};
 void*parent_=nullptr;int right_=0,y_=0,width_=default_width,height_=default_height,caption_height_=default_height,spacing_=gap;std::vector<Button> buttons_;std::vector<std::string> rendered_;
 bool all_valid()const{for(const auto&b:buttons_)if(!lv::valid(b.object))return false;return true;}
 void clicked(void*event){
  auto*target=lv::event_target(event);
  for(const auto&b:buttons_)if(b.object==target){
   if(lv::fn<bool(*)(void*,unsigned)>(lv_obj_has_state)(target,lv::state_disabled)||lv::has_hidden_flag(target))return;
   const auto id=b.id;if(pressed)pressed(id);return;
  }
 }
};
}}
