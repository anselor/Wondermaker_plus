// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "printed_blob_art.hpp"
#include "stock_api.hpp"

namespace wmp_ui { namespace native {

// Both stock 1.1.13 popup branches use the same cooled-blob removal text.
inline bool printed_blob_popup(int kind){return kind==88||kind==89;}

inline bool illustrate_printed_blob(void*popup,void*button){
 if(!stock_object_valid(popup)||!stock_object_valid(button))return false;
 const auto parent=stock_function<void*(*)(void*)>(lv_obj_get_parent);
 if(parent(button)!=popup)return false;
 const auto update=stock_function<void(*)(void*)>(lv_obj_update_layout);
 update(popup);
 struct Area{short x1,y1,x2,y2;};
 Area content{},action{};
 const auto coords=stock_function<void(*)(void*,Area*)>(lv_obj_get_coords);
 stock_function<void(*)(void*,Area*)>(lv_obj_get_content_coords)(popup,&content);
 coords(button,&action);

 // The pinned popup builds one 700×138 instruction container with a single
 // wrapped label. Use that row for the image, preserving the stock OK action.
 constexpr int row_width=700,row_height=138,gap=16;
 const auto children=stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt);
 const auto child=stock_function<void*(*)(void*,int)>(lv_obj_get_child);
 const auto count=children(popup);
 if(count>32)return false;
 void*body=nullptr;void*label=nullptr;Area row{};
 for(unsigned i=0;i<count;++i){
  auto*item=child(popup,int(i));
  if(item==button||!stock_object_valid(item)||children(item)!=1
     ||stock_function<bool(*)(void*,unsigned)>(lv_obj_has_flag)(item,1))continue;
  Area bounds{};coords(item,&bounds);
  if(bounds.x2-bounds.x1+1!=row_width||bounds.y2-bounds.y1+1!=row_height||bounds.y2>=action.y1)continue;
  auto*text=child(item,0);
  if(!stock_object_valid(text)||!stock_function<bool(*)(void*,const void*)>(lv_obj_check_type)(
      text,reinterpret_cast<const void*>(lv_label_class)))continue;
  if(body)return false;
  body=item;label=text;row=bounds;
 }
 if(!body||row.x1<content.x1||row.x2>content.x2||row.y1<content.y1)return false;
 auto*image=stock_function<void*(*)(void*)>(lv_img_create)(popup);
 if(!stock_object_valid(image))return false;
 const auto set_width=stock_function<void(*)(void*,int)>(lv_obj_set_width);
 const int text_width=row_width-printed_blob_art_width-gap;
 set_width(label,text_width);update(label);
 Area text{};coords(label,&text);
 if(text.y2>row.y2){
  set_width(label,row_width);
  stock_function<void(*)(void*)>(lv_obj_del)(image);
  return false;
 }
 const int x=row.x1-content.x1,y=row.y1-content.y1;
 stock_object_place(body,x,y,text_width,row_height);
 stock_function<void(*)(void*,const void*)>(lv_img_set_src)(image,&printed_blob_art);
 stock_object_place(image,x+text_width+gap,y+(row_height-printed_blob_art_height)/2,
                    printed_blob_art_width,printed_blob_art_height);
 return true;
}

}}
