// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "stock_api.hpp"
#include "stock_dialog_backdrop.hpp"
#include "button_caption.hpp"
#include "ui/form_page.hpp"
#include "stock_palette.hpp"
#include "ui/opacity_slider.hpp"
#include "ui/appearance_mask.hpp"
#include <algorithm>
#include <string>
#include <functional>
namespace wmp_ui { namespace native {
// RGB-only palette: appearances such as rainbow need a richer identity model.
// Each family runs light to dark with a visible step between neighbours.
constexpr unsigned kFilamentSolidShades=7;
constexpr unsigned kFilamentSolidColourCount=10*kFilamentSolidShades;
inline const char* filament_solid_colour(unsigned index){
 static const char* const colours[]={
  "#ffffff","#dadada","#b8b9ba","#97999b","#4a5560","#333333","#0c0809",
  "#fff4d6","#e7ceb5","#d2b48c","#b9875a","#a0522d","#714623","#4b2e20",
  "#ffd6d6","#ff9e9e","#ff5555","#ff0000","#cd001a","#800020","#400010",
  "#ffe0b2","#ffad42","#ff8000","#fe5000","#b35900","#8a4000","#5c2900",
  "#fffcc8","#ffff00","#fce300","#e5c229","#bc991c","#806415","#493c0b",
  "#bdebd0","#00ff00","#88cc44","#00b140","#008060","#265b31","#12331c",
  "#c7f2ec","#00ffff","#80e0cc","#49c5b1","#00a0a0","#007878","#003d3d",
  "#cceeff","#8ab8ff","#009cde","#2444aa","#0000ff","#03257e","#001333",
  "#e4d1ff","#d0b5f5","#bb88ee","#9255cc","#7f00ff","#5f249f","#2c104d",
  "#f5b6cd","#ef94c8","#dd77bb","#ff00ff","#e10098","#a40070","#530039"};
 static_assert(sizeof(colours)/sizeof(colours[0])==kFilamentSolidColourCount,"palette size");
 return index<kFilamentSolidColourCount?colours[index]:nullptr;
}
// The filament colour picker on the tab pane: ten colour families (2 x 5), an
// opacity slider (OpacitySlider: Clear 00 .. Solid FF, snaps at 00/80/FF),
// then the family's seven shades drawn at the chosen opacity over the grey
// checker. A shade tap returns "#RRGGBB" (solid) or "#RRGGBBAA"; at Clear the
// shade is kept as the RGB of "#RRGGBB00". Measured layout (tab pane 695 x
// 357): families y 56 and 126, slider y 196..276, shades y 280..336.
class SolidColourPicker {
 FormPage form_;OpacitySlider opacity_;AppearanceMask masks_[kFilamentSolidShades];
 int width_=0,height_=0;unsigned family_=0,alpha_=kFilamentSolid;std::uint32_t current_=0;bool current_valid_=false;
 static unsigned begin(unsigned family){return family*kFilamentSolidShades;}
 // Family tile colour: a mid shade of the family.
 static unsigned sample(unsigned family){static const unsigned offset[]={2,2,2,2,3,3,3,2,2,2};return begin(family)+offset[family];}
 static const char* family_name(unsigned i){static const char* names[]={"Neutral","Brown / beige","Red","Orange","Yellow","Green","Teal / cyan","Blue","Violet","Pink / magenta"};return names[i];}
 static constexpr unsigned family_count=10;
 static constexpr int family_y=56,family_h=64,family_step=70,slider_y=196,shade_y=280,selected_border=4;
public:
 static unsigned family_of(unsigned index){return index/kFilamentSolidShades;}
 static const char* family_label(unsigned family){return family<family_count?family_name(family):nullptr;}
 std::function<void(const std::string&)>chosen;
 std::function<void()>cancelled;
 SolidColourPicker(){
  form_.action=[this](const std::string&id){if(id=="cancel"){auto callback=cancelled;close();if(callback)callback();}};
  form_.field=[this](const std::string&id){picked(id);};
  opacity_.changed=[this](unsigned alpha,bool done){
   const unsigned before=alpha_;alpha_=alpha;
   // While dragging, redraw the shades every 8 steps; always on release.
   if(done||alpha/8!=before/8||alpha==kFilamentClear||alpha==kFilamentSolid)draw_shades();
  };
 }
 SolidColourPicker(const SolidColourPicker&)=delete;SolidColourPicker&operator=(const SolidColourPicker&)=delete;
 void*modal()const{return form_.active()?form_.root():nullptr;}
 OpacitySlider&opacity(){return opacity_;}
 unsigned alpha()const{return alpha_;}
 void close(){opacity_.close();form_.close();}
 // Over the parent's content area.
 bool show(void*parent,const std::string&selected){
  surface::Area area;area.parent=parent;
  if(stock_object_valid(parent)){
   area.w=stock_function<int(*)(void*)>(lv_obj_get_content_width)(parent);area.h=stock_function<int(*)(void*)>(lv_obj_get_content_height)(parent);
  }
  return show(area,selected);
 }
 // On a surface (normally the tab pane).
 bool show(const surface::Area&area,const std::string&selected){
  close();if(!stock_object_valid(area.parent))return false;
  const int w=area.w,h=area.h;
  if(w<400||h<340)return false;
  FormLayout layout;layout.background=lv::theme::card;
  layout.title_x=16;layout.title_y=12;layout.title_reserve=164;layout.title_h=40;layout.title_font=lv::theme::font_title;layout.rule=false;
  layout.bar_inset=16;layout.bar_y=8;layout.action_w=132;layout.action_h=48;layout.action_caption_h=40;
  layout.top_layers=true;
  if(!form_.open(area,layout))return false;
  form_.title("Filament colour");
  form_.actions({ActionBar::Action("cancel","CANCEL")});
  if(!form_.action_button("cancel")){close();return false;}
  width_=w;height_=h;
  current_valid_=filament_colour_parts(selected,current_,alpha_);
  if(!current_valid_){current_=0;alpha_=kFilamentSolid;}
  const int cell=(w-32)/5;
  family_=0;
  for(unsigned i=0;i<kFilamentSolidColourCount;++i){std::uint32_t rgb=0;stock_rgb(filament_solid_colour(i),rgb);if(current_valid_&&(rgb&0xffffffU)==current_)family_=family_of(i);}
  for(unsigned i=0;i<family_count;++i){
   std::uint32_t rgb=0;stock_rgb(filament_solid_colour(sample(i)),rgb);
   const char* caption_text=i==1?"Brown /\nbeige":i==6?"Teal /\ncyan":i==9?"Pink /\nmagenta":family_name(i);
   if(!form_.add(FieldRow::swatch("family-"+std::to_string(i),0xff292b2eU,16+int(i%5)*cell,family_y+int(i/5)*family_step,cell-10,family_h).bordered(4,rgb).captioned(caption_text))){close();return false;}
  }
  if(!opacity_.create(form_.rows_parent(),16,slider_y,w-32,track_colour(),alpha_)){close();return false;}
  if(!show_family(family_)){close();return false;}
  return true;
 }
private:
 // The track fades in the selected colour, else the family's mid shade.
 std::uint32_t track_colour()const{
  if(current_valid_)return current_;
  std::uint32_t rgb=0;stock_rgb(filament_solid_colour(sample(family_)),rgb);return rgb&0xffffffU;
 }
 int shade_height()const{return std::min(56,height_-shade_y-16);}
 bool show_family(unsigned family){
  for(unsigned i=0;i<kFilamentSolidColourCount;++i)form_.remove("shade-"+std::to_string(i));
  family_=family;opacity_.colour(track_colour());
  const unsigned count=begin(family+1)-begin(family);const int cell=(width_-32)/int(count);
  for(unsigned i=begin(family);i<begin(family+1);++i){
   std::uint32_t rgb=0;stock_rgb(filament_solid_colour(i),rgb);
   const bool selected=current_valid_&&(rgb&0xffffffU)==current_;
   if(!form_.add(FieldRow::swatch("shade-"+std::to_string(i),rgb,16+int(i-begin(family))*cell,shade_y,cell-10,shade_height()).bordered(selected?selected_border:0,lv::theme::accent,8)))return false;
  }
  draw_shades();
  return true;
 }
 // Each shade at the current opacity over the grey checker. At Clear an
 // unselected shade keeps a 4 px ring of its colour round the checker.
 void draw_shades(){
  const unsigned count=kFilamentSolidShades;const int cell=(width_-32)/int(count);
  for(unsigned k=0;k<count;++k){
   const unsigned i=begin(family_)+k;auto*swatch=form_.control("shade-"+std::to_string(i));if(!lv::valid(swatch))continue;
   std::uint32_t rgb=0;stock_rgb(filament_solid_colour(i),rgb);
   const bool selected=current_valid_&&(rgb&0xffffffU)==current_;
   const int inset=selected?0:alpha_==kFilamentClear?selected_border:0,frame=(selected?selected_border:0)+inset;
   const Json identity={{"color",filament_colour_hex(rgb,alpha_)}};
   masks_[k].render(swatch,identity,inset,inset,cell-10-2*frame,shade_height()-2*frame,std::max(0,8-frame));
  }
 }
 void picked(const std::string&id){
  const auto dash=id.find('-');if(dash==std::string::npos)return;
  const unsigned index=unsigned(std::stoul(id.substr(dash+1)));
  if(id.compare(0,dash,"family")==0){if(index<family_count&&!show_family(index))close();return;}
  if(index>=kFilamentSolidColourCount)return;
  std::uint32_t rgb=0;stock_rgb(filament_solid_colour(index),rgb);
  const std::string colour=filament_colour_hex(rgb,alpha_);
  auto callback=chosen;close();if(callback)callback(colour);
 }
};
}}
