// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// HeadTabs: the Head 1..Head N selector across the top of the Tools page.
// Tab ids are "head:<index>"; the selected tab uses the vendor selected
// style and a mounted head's caption is accent coloured. The tabs keep their
// existing 40 px height.
#include "lv.hpp"
#include "../../head_label.hpp"
#include <string>
namespace wmp_ui { namespace native {
struct HeadTabs{
 template<class Host,class Mounted>
 static void build(Host&host,unsigned count,unsigned selected,int width,Mounted mounted){
  for(unsigned i=0;i<count;++i){
   const auto id="head:"+std::to_string(i);
   host.button(id,head_label(i),12+int(i)*(width-24)/4,32,(width-24)/4-8,40);
   host.selection(id,i==selected);
   host.text_colour(id,mounted(i)?lv::theme::accent:lv::theme::text);
  }
 }
};
}}
