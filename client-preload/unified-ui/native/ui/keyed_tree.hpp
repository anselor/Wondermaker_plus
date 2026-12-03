// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// KeyedTree: a retained LVGL widget tree reconciled by key.
//
// A view renders a frame by asking for widgets by (parent, constructor, key).
// The first request for a key creates the object; later requests in later
// frames return the same object. Label text and styles are written only when
// they change, so an unchanged frame performs no allocation, no text write and
// no style addition. When a frame ends, widgets whose keys were not requested
// in that frame are deleted.
//
// Keys describe widget identity, not current telemetry.
//
// Usage per frame:
//   tree.begin_frame();
//   auto*p=tree.widget(parent,lv_label_create,"title");tree.text(p,"Hello");
//   tree.retire();   // only after the whole frame rendered successfully
#include "lv.hpp"
#include <algorithm>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
namespace wmp_ui { namespace native {

class KeyedTree {
public:
 // Per-widget state remembered between frames. `options` is free for the
 // client (for example the last dropdown option string written).
 struct Widget{void*object=nullptr;unsigned frame=0;std::string text,options;bool text_set=false;std::vector<std::pair<std::uintptr_t,unsigned>>styles;};

 // Start a new frame. Widgets requested after this are kept by retire().
 void begin_frame(){++frame_;}

 // The widget for (parent, constructor, key), created with `factory(parent)`
 // if there is none or the previous object is no longer valid.
 void*widget(void*parent,std::uintptr_t factory,const std::string&key){
  auto&entry=widgets_[Key(parent,factory,key)];
  if(!lv::valid(entry.object)){entry=Widget();entry.object=lv::fn<void*(*)(void*)>(factory)(parent);if(!entry.object)throw std::runtime_error("Keyed widget allocation failed");}
  entry.frame=frame_;return entry.object;
 }

 // State of a widget created by widget(). Throws for an untracked object.
 Widget&record(void*object){for(auto&entry:widgets_)if(entry.second.object==object)return entry.second;throw std::runtime_error("Untracked keyed widget");}

 // Label text, written only when it differs from the last write.
 bool text(void*object,const std::string&t){
  auto&entry=record(object);
  if(entry.text_set&&entry.text==t)return false;
  lv::fn<void(*)(void*,const char*)>(lv_label_set_text)(object,t.c_str());entry.text=t;entry.text_set=true;return true;
 }

 // Stock LVGL appends duplicate styles and has a six-bit style count, so a
 // retained widget attaches each style/selector pair only once.
 void style(void*object,std::uintptr_t address,unsigned selector=0){
  auto&styles=record(object).styles;const auto key=std::make_pair(address,selector);
  if(std::find(styles.begin(),styles.end(),key)!=styles.end())return;
  styles.push_back(key);
  lv::fn<void(*)(void*,const void*,unsigned)>(lv_obj_add_style)(object,reinterpret_cast<void*>(address),selector);
 }

 // Delete every widget not requested in the current frame. `before_delete`
 // runs for each retired object (valid or not) before it is deleted, so the
 // client can drop its own references.
 void retire(const std::function<void(void*)>&before_delete=std::function<void(void*)>()){
  std::vector<void*>obsolete;
  for(auto it=widgets_.begin();it!=widgets_.end();){if(it->second.frame!=frame_){obsolete.push_back(it->second.object);it=widgets_.erase(it);}else ++it;}
  for(auto*object:obsolete){if(before_delete)before_delete(object);if(lv::valid(object))lv::fn<void(*)(void*)>(lv_obj_del)(object);}
 }

 // Forget all widgets without deleting them (the caller cleaned the parent).
 void clear(){widgets_.clear();}
 std::size_t size()const{return widgets_.size();}

 // A key from a position, for widgets identified by where they are placed.
 static std::string position_key(int x,int y){return std::to_string(x)+":"+std::to_string(y);}

private:
 using Key=std::tuple<void*,std::uintptr_t,std::string>;
 std::map<Key,Widget>widgets_;unsigned frame_=0;
};

}}
