// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Picture: an image object showing a source (a file path or an image
// descriptor), zoomed about its top-left corner (256 = 1:1). The caller
// positions it; deleting the parent deletes it.
#include "lv.hpp"
namespace wmp_ui { namespace native {
struct Picture{
 // The image at (x,y) of parent, or null when it cannot be created.
 static void*create(void*parent,const void*source,unsigned zoom,int x,int y){
  if(!lv::valid(parent))return nullptr;
  auto*image=lv::fn<void*(*)(void*)>(lv_img_create)(parent);if(!image)return nullptr;
  lv::fn<void(*)(void*,const void*)>(lv_img_set_src)(image,source);
  lv::fn<void(*)(void*,int,int)>(lv_img_set_pivot)(image,0,0);
  lv::fn<void(*)(void*,unsigned)>(lv_img_set_zoom)(image,zoom);
  lv::fn<void(*)(void*,int,int)>(lv_obj_set_pos)(image,x,y);
  return image;
 }
};
}}
