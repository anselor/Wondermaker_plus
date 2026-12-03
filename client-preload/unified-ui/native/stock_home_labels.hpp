// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_api.hpp"
#include <cstdio>
#include <cstring>
#include <string>

namespace wmp_ui { namespace native {
inline void home_status_label(void* label, const char* caption) {
 if (!label || !caption) return;
 const auto current = stock_function<const char*(*)(void*)>(lv_label_get_text)(label);
 if (!current || std::strcmp(current, caption) != 0)
  stock_function<void(*)(void*,const char*)>(lv_label_set_text)(label, caption);
}

#if defined(__aarch64__)
// Stock 1.1.13 has separate transition branches with side effects. Only
// compare the terminal widgets for its ordinary idle, printing and paused paths.
template<class Hidden,class Update>
inline void refresh_home_tips(Hidden hidden,Update update,const char* activity=nullptr,const std::string&resume_hold={}) {
 const bool busy = stock_function<bool(*)()>(stock_is_printing)();
 const auto* transitions = reinterpret_cast<const unsigned char*>(0xe645378);
 const auto& state = *reinterpret_cast<const std::string*>(0xe645338);
 if (busy && (transitions[0] || transitions[1] || transitions[2] || transitions[3]
              || (state != "printing" && state != "paused"))) {
  update();
  return;
 }
 const auto text = stock_function<const char*(*)(void*)>(lv_label_get_text);
 const auto translate = stock_function<const char*(*)(const char*)>(lv_i18n_get_text);
 const auto matches = [&](std::uintptr_t slot, const char* expected) {
  void* label = *reinterpret_cast<void**>(slot);
  const char* actual = label ? text(label) : nullptr;
  return actual && expected && std::strcmp(actual,expected)==0;
 };
 void* group = *reinterpret_cast<void**>(0x386d010);
 const bool paused = state == "paused";
 const bool pending_pause=resume_hold=="PAUSING";
 const bool pause_now=resume_hold=="PAUSE NOW";
 const bool hold_action=busy&&(pending_pause||pause_now||(paused&&!resume_hold.empty()));
 const auto* resume_caption=hold_action?resume_hold.c_str():translate(paused?"RESUME":"PAUSE");
 const bool custom=busy&&activity;
 const char* caption=custom?activity:busy?translate(paused?"Printing is paused.":"Printing..."):" ";
 if (!group || (!hidden(group)&&stock_function<bool(*)(void*,unsigned)>(lv_obj_has_flag)(group,1)) == busy
     || (!custom&&!matches(0x386ced0,caption))
     || (busy && !matches(0x386d030,resume_caption)&&resume_hold!="RESUMING"&&!pending_pause&&!pause_now)){
  update();
 }
 if(custom&&!matches(0x386ced0,caption))home_status_label(*reinterpret_cast<void**>(0x386ced0),caption);

 auto* label=*reinterpret_cast<void**>(0x386d030);
 auto* button=stock_object_valid(label)?stock_function<void*(*)(void*)>(lv_obj_get_parent)(label):nullptr;
 static void* held_button=nullptr;
 if(button&&hold_action){
  if(resume_hold=="PAUSE"||pause_now)stock_function<void(*)(void*,unsigned)>(lv_obj_clear_state)(button,128);
  else stock_function<void(*)(void*,unsigned)>(lv_obj_add_state)(button,128);
  home_status_label(label,resume_caption);
  held_button=button;
 }else if(button&&held_button==button){
  stock_function<void(*)(void*,unsigned)>(lv_obj_clear_state)(button,128);
  held_button=nullptr;
 }
}

// Both labels share the bar's right edge. Reserve the right half of each
// row so changing digits only changes the text inside an anchored box.
inline void position_print_captions() {
 struct Rect {short left,top,right,bottom;};
 const auto rect=stock_function<void(*)(void*,Rect*)>(lv_obj_get_coords);
 auto* bar=*reinterpret_cast<void**>(0x386d050);
 if (!bar || !*reinterpret_cast<const unsigned char*>(0x386ceb8)) return;
 Rect anchor{};
 rect(bar,&anchor);
 const int width=(int(anchor.right)-anchor.left+1)/2;
 if (width<=0) return;
 for (unsigned i=0;i<2;++i) {
  auto* label=reinterpret_cast<void**>(0x386d068)[i];
  if (!label) continue;
  Rect box{};
  rect(label,&box);
  const bool resize=int(box.right)-box.left+1!=width;
  if (resize) {
   stock_function<void(*)(void*,int)>(lv_obj_set_width)(label,width);
   // LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN.
   stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_text_align)(label,3,0);
  }
  const bool vertical=i ? box.top==anchor.bottom+1 : box.bottom==anchor.top-1;
  if (resize || box.right!=anchor.right || !vertical)
   stock_function<void(*)(void*,void*,int,int,int)>(lv_obj_align_to)(label,bar,i?15:12,0,0);
 }
}

inline void refresh_home_icons() {
 auto& ticks=*reinterpret_cast<int*>(0x384e064);
 auto& light=*reinterpret_cast<unsigned char*>(0x386ce2c);
 // Retain the firmware's physical light read every fifty Home refreshes.
 if (++ticks>=50) {
  const int value=stock_function<int(*)()>(0x62529c)();
  if (value>=0) light=value!=0;
  ticks=0;
 }
 const auto* fans=reinterpret_cast<const unsigned char*>(0x386f4e0);
 const auto update=[](std::uintptr_t slot,std::uintptr_t source){
  void* image=*reinterpret_cast<void**>(slot);
  if (!image) return;
  const auto* want=reinterpret_cast<const char*>(source);
  const auto* current=stock_function<const void*(*)(void*)>(lv_img_get_src)(image);
  // LVGL copies file paths. Other source types can be binary descriptors.
  if (current && stock_function<int(*)(const void*)>(lv_img_src_get_type)(current)==1
      && std::strcmp(static_cast<const char*>(current),want)==0) return;
  stock_function<void(*)(void*,const void*)>(lv_img_set_src)(image,want);
 };
 update(0x386cf98,light?0x879680:0x8795b8);
 update(0x386cfa0,(fans[0]||fans[1]||fans[2])?0x8796b0:0x8795f0);
}

inline void refresh_home_status() {
 // Stock 1.1.13 Home data and formats, qualified by the executable hash.
 const int heads = *reinterpret_cast<const int*>(0x385c260);
 const auto* records = reinterpret_cast<const unsigned char*>(0x384d078);
 if (heads < 0 || heads > 4) {stock_function<void(*)()>(main_update_common)();return;}
 for (int i=0;i<heads;++i)
  if (records[8*i+2]>1) {stock_function<void(*)()>(main_update_common)();return;}

 auto temperature = [](void* label, int actual, int target) {
  char text[48];
  std::snprintf(text,sizeof(text),"%d°C/%d°C",actual,target);
  home_status_label(label,text);
 };
 const auto* bed = reinterpret_cast<const int*>(0xe64541c);
 temperature(*reinterpret_cast<void**>(0x386cf88),bed[0],bed[1]);
 if (*reinterpret_cast<const int*>(0x3850020)==2)
  temperature(*reinterpret_cast<void**>(0x386cf90),bed[2],bed[3]);

 for (int i=0;i<heads;++i) {
  temperature(reinterpret_cast<void**>(0x386cf18)[i],
              reinterpret_cast<const int*>(0xe6453d0)[i],
              reinterpret_cast<const int*>(0xe6453e0)[i]);
  const auto& name = reinterpret_cast<const std::string*>(0x386db68)[records[8*i+2]];
  home_status_label(reinterpret_cast<void**>(0x386cf38)[i],
    stock_function<const char*(*)(const char*)>(lv_i18n_get_text)(name.c_str()));
  float diameter;
  std::memcpy(&diameter,records+8*i+4,sizeof(diameter));
  char text[64];
  std::snprintf(text,sizeof(text),"%.1fmm",double(diameter));
  home_status_label(reinterpret_cast<void**>(0x386cf58)[i],text);
 }
 refresh_home_icons();
}
#else
inline void position_print_captions() {}
inline void refresh_home_tips() {stock_function<void(*)()>(main_update_tips)();}
inline void refresh_home_status() {stock_function<void(*)()>(main_update_common)();}
#endif
}}
