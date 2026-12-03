// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui/lv.hpp"
#include <algorithm>
#include <string>
namespace wmp_ui { namespace native {
inline void center_button_caption(void*button,void*label,const std::string&text,int visible_height=0){
 lv::fn<void(*)(void*)>(lv_obj_update_layout)(button);
 const int w=lv::fn<int(*)(void*)>(lv_obj_get_content_width)(button);
 const int h=lv::fn<int(*)(void*)>(lv_obj_get_content_height)(button);
 const int bar=visible_height>0?std::min(h,visible_height):h;
 const int ch=std::max(1,std::min(bar-4,MyriadPro_Bold_20_line_height*(1+int(std::count(text.begin(),text.end(),'\n')))));
 lv::fn<void(*)(void*,int,int)>(lv_obj_set_size)(label,w-12,ch);
 lv::fn<void(*)(void*,int,int,int)>(lv_obj_align)(label,1,6,(bar-ch)/2);
 lv::fn<void(*)(void*,int,unsigned)>(lv_obj_set_style_text_align)(label,2,0);
}
}}
