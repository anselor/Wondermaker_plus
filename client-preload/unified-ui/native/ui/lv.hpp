// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// UiKit primitives for the stock 1.1.13 LVGL: one function resolver, object
// placement and styling, visibility, event bindings and theme tokens. Views
// use these instead of private copies.
#include "../../screen_log.hpp"
#include <exception>
#include "../profile1113.hpp"
#include <cstdint>
#include <string>
namespace wmp_ui { namespace native {
#ifdef WMP_NATIVE_TEST
void*test_resolve(std::uintptr_t);
#endif
namespace lv {
// The one resolver: the statically linked stock LVGL, or the test fake.
template<class F>inline F fn(std::uintptr_t address){
#ifdef WMP_NATIVE_TEST
 return reinterpret_cast<F>(test_resolve(address));
#else
 return reinterpret_cast<F>(address);
#endif
}

// Theme tokens shared by all views.
namespace theme {
constexpr std::uint32_t text=0xffeeeeeeU;      // captions and body text
constexpr std::uint32_t muted=0xff888888U;     // disabled captions
constexpr std::uint32_t accent=0xffff6600U;    // current step, mounted head
constexpr std::uint32_t panel=0xff3c3e42U;     // editor and list panels
constexpr std::uint32_t card=0xff3c3f43U;      // full-page dialog background
constexpr std::uint32_t rule=0xff55575bU;      // header separator line
constexpr int min_touch=48;                     // minimum finger target, px
constexpr std::uintptr_t font_body=MyriadPro_Regular_16;
constexpr std::uintptr_t font_large=MyriadPro_Regular_22;
constexpr std::uintptr_t font_action=MyriadPro_Bold_20;
constexpr std::uintptr_t font_title=MyriadPro_Bold_24;
}

constexpr unsigned flag_hidden=1;   // LV_OBJ_FLAG_HIDDEN
constexpr unsigned state_disabled=128; // LV_STATE_DISABLED

inline bool valid(void*object){return object&&fn<bool(*)(void*)>(lv_obj_is_valid)(object);}
inline void*parent(void*object){return fn<void*(*)(void*)>(lv_obj_get_parent)(object);}
inline bool has_hidden_flag(void*object){return fn<bool(*)(void*,unsigned)>(lv_obj_has_flag)(object,flag_hidden);}
inline void*active_screen(){return fn<void*(*)(void*)>(lv_disp_get_scr_act)(nullptr);}

// Every object from `object` up to `root` is valid and not hidden.
inline bool shown_under(void*object,void*root,unsigned depth=32){
 if(!root)return false;
 for(unsigned i=0;object&&i<depth;++i){
  if(!valid(object)||has_hidden_flag(object))return false;
  if(object==root)return true;
  object=parent(object);
 }
 return false;
}
// Shown on the active screen (not on the top or system layer).
inline bool on_active_screen(void*object,unsigned depth=32){return shown_under(object,active_screen(),depth);}
// Shown on the active screen or on the top or system layer.
inline bool on_screen(void*object){
 if(!valid(object))return false;
 auto*display=fn<void*(*)()>(lv_disp_get_default)();
 auto*screen=fn<void*(*)(void*)>(lv_disp_get_scr_act)(display);
 auto*top=fn<void*(*)(void*)>(lv_disp_get_layer_top)(display);
 auto*system=fn<void*(*)(void*)>(lv_disp_get_layer_sys)(display);
 for(unsigned depth=0;object&&depth<32;++depth){
  if(!valid(object)||has_hidden_flag(object))return false;
  if(object==screen||object==top||object==system)return true;
  object=parent(object);
 }
 return false;
}
// Every object from `object` up to `root` is valid, not hidden and not
// disabled: a click on it is a real press of a usable control.
inline bool usable_under(void*object,void*root,unsigned depth=32){
 if(!root)return false;
 for(unsigned i=0;object&&i<depth;++i){
  if(!valid(object)||has_hidden_flag(object)||fn<bool(*)(void*,unsigned)>(lv_obj_has_state)(object,state_disabled))return false;
  if(object==root)return true;
  object=parent(object);
 }
 return false;
}
// No object from `object` to the top of its tree is hidden (and, with
// check_valid, each is valid). Used where the tree's root is not fixed.
inline bool shown_chain(void*object,bool check_valid=true){
 if(!object)return false;
 for(unsigned i=0;object&&i<64;++i){
  if((check_valid&&!valid(object))||has_hidden_flag(object))return false;
  object=parent(object);
 }
 return !object;
}
// `object` is `root` or one of its valid descendants (visibility ignored).
inline bool inside(void*object,void*root,unsigned depth=32){
 for(unsigned i=0;object&&i<depth;++i){
  if(!valid(object))return false;
  if(object==root)return true;
  object=parent(object);
 }
 return false;
}

inline void place(void*object,int x,int y,int width,int height){
 fn<void(*)(void*,int,int)>(lv_obj_set_pos)(object,x,y);
 fn<void(*)(void*,int,int)>(lv_obj_set_size)(object,width,height);
}
// Size, then top-left alignment within the parent's content area.
inline void place_aligned(void*object,int x,int y,int width,int height){
 fn<void(*)(void*,int,int)>(lv_obj_set_size)(object,width,height);
 fn<void(*)(void*,int,int,int)>(lv_obj_align)(object,1,x,y);
}
inline void align(void*object,int alignment,int x,int y){fn<void(*)(void*,int,int,int)>(lv_obj_align)(object,alignment,x,y);}
inline void text(void*label,const std::string&value){fn<void(*)(void*,const char*)>(lv_label_set_text)(label,value.c_str());}
inline void font(void*object,std::uintptr_t address){fn<void(*)(void*,const void*,unsigned)>(lv_obj_set_style_text_font)(object,reinterpret_cast<void*>(address),0);}
inline void colour(void*object,std::uint32_t rgb){fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(object,rgb,0);}
inline void background(void*object,std::uint32_t rgb,int opacity=255){
 fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_bg_color)(object,rgb,0);
 fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_bg_opa)(object,opacity,0);
}
inline void add_style(void*object,std::uintptr_t style,unsigned selector=0){fn<void(*)(void*,const void*,unsigned)>(lv_obj_add_style)(object,reinterpret_cast<void*>(style),selector);}
// Calls an integer style setter (lv_obj_set_style_*_opa, _radius, ...).
inline void style_value(void*object,std::uintptr_t setter,int value,unsigned selector=0){fn<void(*)(void*,int,unsigned)>(setter)(object,value,selector);}
// Label text in a font, keeping the inherited colour.
inline void caption_text(void*label,const std::string&value,std::uintptr_t font_address=theme::font_body){font(label,font_address);text(label,value);}
// Label text in a font and colour.
inline void caption(void*label,const std::string&value,std::uintptr_t font_address=theme::font_body,std::uint32_t rgb=theme::text){font(label,font_address);colour(label,rgb);text(label,value);}
// A label with the given font and colour.
inline void style_label(void*label,std::uintptr_t font_address=theme::font_body,std::uint32_t rgb=theme::text){font(label,font_address);colour(label,rgb);}
inline void hidden(void*object,bool hide){fn<void(*)(void*,unsigned)>(hide?lv_obj_add_flag:lv_obj_clear_flag)(object,flag_hidden);}
inline void enabled(void*object,bool enable){fn<void(*)(void*,unsigned)>(enable?lv_obj_clear_state:lv_obj_add_state)(object,state_disabled);}

inline void*event_target(void*event){return fn<void*(*)(void*)>(lv_event_get_target)(event);}
inline int event_code(void*event){return fn<int(*)(void*)>(lv_event_get_code)(event);}
template<class T>inline T*event_owner(void*event){return static_cast<T*>(fn<void*(*)(void*)>(lv_event_get_user_data)(event));}
constexpr int event_clicked=7;
constexpr int event_delete=33;

// One trampoline for every member event handler: the object's user data is
// the owner, and exceptions never cross into LVGL.
template<class T,void(T::*Handler)(void*)>
inline void member_event(void*event)noexcept{
 try{if(auto*owner=event_owner<T>(event))(owner->*Handler)(event);}
 // A tap that throws does nothing on screen: leave a line in wmp-screen.log.
 catch(const std::exception&e){try{screen_log("WM+ exception in a widget event: ",e.what());}catch(...){}}
 catch(...){try{screen_log("WM+ exception in a widget event.");}catch(...){}}
}
template<class T,void(T::*Handler)(void*)>
inline bool on_event(void*object,int code,T*owner){
 return fn<void*(*)(void*,void(*)(void*),int,void*)>(lv_obj_add_event_cb)(object,&member_event<T,Handler>,code,owner)!=nullptr;
}
}
}}
