// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Bed Tramming as the first row of the stock Maintenance list.
//
// Stock 1.1.13 auto_check_prepare_page (setup_screen_auto_check_prepare,
// verified by disassembly): a 693x314 list holds six 693x74 row buttons
// (_ZL3btn, auto_check_rows) at y = 75 * index, each followed by a 650x1
// separator (bg 0x707070, opa 127) centred at y = 75 * (index + 1); the last
// separator is deleted. A row has its 20x20 selection image at (36,12), a
// 22 px title and a 16 px second line, text white and orange while pressed,
// style click_style. Setup clears the selection, so this row starts cleared
// with each page as well. The vendor refresh only touches its own six rows.
//
// The row is added above the vendor rows, which move down one row. Its
// selection is WM+ state: START with it selected runs tramming first
// (Runtime::offer_tramming); the vendor never sees it.
#include "ui/lv.hpp"
#include "nozzle_scrub_vendor.hpp"
#include <array>
#include <functional>
namespace wmp_ui { namespace native {
class StockTrammingRow {
public:
 static constexpr int row_w=693,row_h=74,pitch=75,separator_w=650;
 static constexpr std::uintptr_t click_style=0x463c8f8,separator_style=0x463c8d8;
 static const char*selected_image(){return "/home/t13dp/TM_T1/access/screen_maintenance_selected.bin";}
 static const char*cleared_image(){return "/home/t13dp/TM_T1/access/screen_maintenance_no_select.bin";}
 static const char*title(){return "Bed Tramming";}
 static const char*detail(){return "Even out the bed screws before other calibrations.";}
 // Called after a tap changed the selection.
 std::function<void(bool)> changed;
 StockTrammingRow()=default;
 StockTrammingRow(const StockTrammingRow&)=delete;
 StockTrammingRow&operator=(const StockTrammingRow&)=delete;
 bool selected()const{return selected_&&lv::valid(row_);}
 void*row()const{return lv::valid(row_)?row_:nullptr;}
 // Adds the row to the page whose vendor row 0 is current. A page that
 // already has it is left alone; a new page starts cleared.
 bool install(){
  auto*first=vendor_row(0);
  if(!lv::valid(first))return false;
  auto*list=lv::parent(first);
  if(!lv::valid(list))return false;
  if(lv::valid(row_)&&lv::parent(row_)==list)return true;
  row_=icon_=nullptr;selected_=false;
  const int width=lv::fn<int(*)(void*)>(lv_obj_get_content_width)(list);
  const int inset=width>separator_w?(width-separator_w)/2:0;
  // Vendor rows and their separators move down one row, in child order.
  const auto count=lv::fn<unsigned(*)(void*)>(lv_obj_get_child_cnt)(list);
  int last=-1;
  for(unsigned i=0;i<count;++i){
   auto*child=lv::fn<void*(*)(void*,int)>(lv_obj_get_child)(list,int(i));
   if(!lv::valid(child))continue;
   int index=-1;
   for(int k=0;k<6;++k)if(child==vendor_row(k)){index=k;break;}
   if(index>=0){last=index;lv::align(child,1,0,pitch*(index+1));}
   else if(last>=0)lv::align(child,1,inset,pitch*(last+2));
  }
  auto*row=lv::fn<void*(*)(void*)>(lv_btn_create)(list);
  if(!lv::valid(row))return false;
  lv::add_style(row,click_style,0);lv::add_style(row,click_style,0x20);
  lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(row,0xffffffffU,0);
  lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_text_color)(row,0xffff520fU,0x20);
  lv::place_aligned(row,0,0,row_w,row_h);
  lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(row,0x400);
  auto*icon=lv::fn<void*(*)(void*)>(lv_img_create)(row);
  auto*name=lv::fn<void*(*)(void*)>(lv_label_create)(row);
  auto*line=lv::fn<void*(*)(void*)>(lv_label_create)(row);
  if(!lv::valid(icon)||!lv::valid(name)||!lv::valid(line)||!lv::on_event<StockTrammingRow,&StockTrammingRow::pressed>(row,lv::event_clicked,this)){
   lv::fn<void(*)(void*)>(lv_obj_del)(row);return false;
  }
  lv::fn<void(*)(void*,const void*)>(lv_img_set_src)(icon,cleared_image());lv::align(icon,1,36,12);
  lv::caption_text(name,title(),lv::theme::font_large);lv::align(name,1,75,8);
  lv::caption_text(line,detail(),lv::theme::font_body);lv::align(line,1,75,42);
  auto*separator=lv::fn<void*(*)(void*)>(lv_obj_create)(list);
  if(lv::valid(separator)){
   lv::add_style(separator,separator_style,0);lv::background(separator,0xff707070U,127);
   lv::place_aligned(separator,inset,pitch,separator_w,1);
  }
  row_=row;icon_=icon;
  return true;
 }
 // Clears the selection (a run that consumed it, or a page left).
 void clear(){selected_=false;show();}
private:
 void*row_=nullptr,*icon_=nullptr;bool selected_=false;
 static void*vendor_row(int index){return nozzle_scrub_vendor_data<void*const volatile>(auto_check_rows)[index];}
 void show(){if(lv::valid(icon_))lv::fn<void(*)(void*,const void*)>(lv_img_set_src)(icon_,selected_?selected_image():cleared_image());}
 void pressed(void*event){
  if(lv::event_target(event)!=row_)return;
  selected_=!selected_;show();
  if(changed)changed(selected_);
 }
};
}}
