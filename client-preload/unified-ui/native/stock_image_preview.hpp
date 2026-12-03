// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_api.hpp"
#include "ui/page_shell.hpp"
#include <algorithm>
#include <functional>
#include <string>
namespace wmp_ui { namespace native {
// Enlarges the file source already displayed by the stock preview. No second
// thumbnail fetch, app shell, model mutation or printer command is involved.
class StockImagePreview {
 PageShell shell_;
public:
 std::function<void()>dismissed;
 bool active()const{return shell_.active();}
 void* content()const{return shell_.root();}
 void close(){shell_.close();}
 bool show(void*parent,void*thumbnail)try{
  close();if(!stock_object_valid(parent)||!stock_object_valid(thumbnail))return false;
  const auto*source=stock_function<const void*(*)(void*)>(lv_img_get_src)(thumbnail);
  if(!source||stock_function<int(*)(const void*)>(lv_img_src_get_type)(source)!=1)return false;
  const auto*path=static_cast<const char*>(source);std::size_t length=0;
  while(length<4096&&path[length])++length;
  if(!length||length==4096)return false;
  const std::string filename(path,length);
  if(filename=="/home/t13dp/TM_T1/access/screen_preview_img.bin")return false;
  std::uint32_t header[2]={0,0};
  if(stock_function<int(*)(const void*,void*)>(lv_img_decoder_get_info)(filename.c_str(),header)!=1)return false;
  const unsigned iw=(header[0]>>10)&2047,ih=(header[0]>>21)&2047;
  if(!iw||!ih)return false;
  const int w=stock_function<int(*)(void*)>(lv_obj_get_content_width)(parent),h=stock_function<int(*)(void*)>(lv_obj_get_content_height)(parent);
  if(w<200||h<160)return false;
  const unsigned zoom=std::min(4096U,std::min(unsigned(w-32)*256/iw,unsigned(h-80)*256/ih));
  if(!zoom)return false;
  // A full-size transparent root with only the CLOSE header action.
  PageShell::Layout layout;layout.title=layout.rule=layout.body=layout.opaque=false;
  layout.bar_right=16;layout.bar_y=8;layout.bar_width=116;
  if(!shell_.open(parent,0,0,w,h,layout))return false;
  auto*image=stock_function<void*(*)(void*)>(lv_img_create)(shell_.root());if(!image){close();return false;}
  stock_function<void(*)(void*,const void*)>(lv_img_set_src)(image,filename.c_str());
  stock_function<void(*)(void*,int,int)>(lv_img_set_pivot)(image,0,0);
  stock_function<void(*)(void*,unsigned)>(lv_img_set_zoom)(image,zoom);
  stock_function<void(*)(void*,int,int)>(lv_obj_set_pos)(image,(w-int(iw*zoom/256))/2,64+(h-80-int(ih*zoom/256))/2);
  shell_.pressed=[this](const std::string&){pressed();};
  shell_.actions({{"close","CLOSE"}});if(!shell_.action("close")){close();return false;}
  return true;
 }catch(...){close();return false;}

private:
 void pressed(){
  if(!lv::on_active_screen(shell_.root()))return;
  auto callback=dismissed;close();if(callback)callback();
 }
};
}}
