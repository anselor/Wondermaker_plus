// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// TileArt: the drawing shared by the mapping cards, the source chooser trays
// and the Filament tab trays, kept in the caller's KeyedTree.
//   box     - filled rectangle (no theme padding or border), optionally a
//             tap target; never scrollable
//   label   - one-line caption, dotted when too long
//   tiles   - appearance tiles (translucent, gradient, co-extrusion) in a
//             clipped mask
//   spool   - side view of a spool, 20 x h, filament in the identity's look
//   nozzle  - 16 x 24 heater block and tip
// and the text rules the tiles share (fonts measured with
// tests/native_font_measure.py, see tests/test_mapping_tile_text_fit.py).
#include "keyed_tree.hpp"
#include "../filament_appearance.hpp"
#include "../stock_dialog_backdrop.hpp"
#include "../stock_palette.hpp"
#include "../wmp_openace_labels.hpp"
#include "../../head_label.hpp"
#include <string>
#include <vector>
namespace wmp_ui { namespace native {

struct TileArt {
 static constexpr std::uint32_t tray_bg=0xff2a2b2fU,empty_fill=0xffcfd0d2U,unknown_fill=0xff5a5b60U,dark_ink=0xff1c1d20U,
  unusable=0xffd04040U;
 // Dark text on light fills, white text on dark fills.
 static std::uint32_t ink_on(std::uint32_t rgb){
  const unsigned r=(rgb>>16)&255,g=(rgb>>8)&255,b=rgb&255;
  return (r*299+g*587+b*114)/1000>150?dark_ink:0xffffffffU;
 }
 static bool known_colour(const Json&identity){std::uint32_t rgb=0;return stock_rgb(identity_display_text(identity,"color",""),rgb);}
 static std::uint32_t identity_rgb(const Json&identity,std::uint32_t fallback=0xff888888U){
  std::uint32_t rgb=fallback;stock_rgb(identity_display_text(identity,"color",""),rgb);return rgb|0xff000000U;
 }
 // Average colour of appearance tiles: picks the text ink over them.
 static std::uint32_t mean_rgb(const std::vector<AppearanceTile>&tiles,std::uint32_t fallback){
  if(tiles.empty())return fallback;
  unsigned long sum[3]={0,0,0},area=0;
  for(const auto&t:tiles){const unsigned long a=unsigned(t.w*t.h);area+=a;for(int c=0;c<3;++c)sum[c]+=((t.colour>>(16-8*c))&255)*a;}
  if(!area)return fallback;
  return 0xff000000U|std::uint32_t(sum[0]/area)<<16|std::uint32_t(sum[1]/area)<<8|std::uint32_t(sum[2]/area);
 }
 // Material captions: the large font for up to four characters ("PETG"
 // 51 px in Bold_20), Regular_16 for longer ones ("PLA-CF" 56 px).
 static std::uintptr_t material_font(const std::string&text,std::uintptr_t large){return text.size()<=4?large:std::uintptr_t(MyriadPro_Regular_16);}
 // Usage of a sliced row: "49 g", "<1 g"; the length when the file has no
 // weight ("125 mm", "12.5 m" from 1000 mm); empty without usage.
 static std::string usage(const Json&slice){
  const auto g=slice.value("filament_used_g",Json());
  if(g.is_number()){const double v=g.get<double>();return v<0.5?"<1 g":std::to_string(long(v+0.5))+" g";}
  const auto mm=slice.value("filament_used_mm",Json());
  if(mm.is_number()){
   const double v=mm.get<double>();
   if(v<0.5)return "<1 mm";
   if(v<1000)return std::to_string(long(v+0.5))+" mm";
   const long tenths=long(v/100+0.5);return std::to_string(tenths/10)+"."+std::to_string(tenths%10)+" m";
  }
  return "";
 }
 // The filament loaded in a head from this source, if any.
 static Json loaded_identity(const Json&source,const Json&heads){
  for(const auto&h:heads)if(h.value("id","")==source.value("head","")){
   const auto l=h.value("loaded",Json::object());
   if(l.value("state","")=="loaded"&&l.value("source","")==source.value("id",""))return l.value("identity",Json::object());
  }
  return Json();
 }
 // The name a source goes by: "A1", "Head 2" for a hand-fed head.
 static std::string source_name(const Json&source,int slot=-1){
  if(source.value("kind","")=="external")return head_label(source.value("head",""),source.value("name",""));
  return identity_display_text(source,"label",slot>=0?"Slot "+std::to_string(slot+1):source.value("name",""));
 }

 // Head icons: the stock circled numbers of the Filament head filter
 // (screen_filament_number_icon_N_re.bin, 35 x 35: grey ring, white digit),
 // and for a slot without a head the same ring, empty, struck through.
 // On light fills the icon takes the dark ink (image recolour).
 static constexpr int head_icon_size=35;
 static int head_index(const std::string&id){return id.size()==2&&id[0]=='h'&&id[1]>='0'&&id[1]<='3'?id[1]-'0':-1;}
 static std::string head_icon_path(int head){return "/home/t13dp/TM_T1/access/screen_filament_number_icon_"+std::to_string(head+1)+"_re.bin";}
 static constexpr std::uint32_t ring_grey=0xff7d7d80U;
 // `head` 0..3 draws its number, -1 the struck ring. Returns the icon.
 static void*head_icon(KeyedTree&tree,void*parent,const std::string&key,int head,int x,int y,bool light_fill){
  const int d=head_icon_size;
  if(head>=0){
   auto*o=tree.widget(parent,lv_img_create,key+":head");
   auto&entry=tree.record(o);const auto path=head_icon_path(head);
   if(entry.options!=path){entry.options=path;lv::fn<void(*)(void*,const void*)>(lv_img_set_src)(o,entry.options.c_str());}
   lv::place_aligned(o,x,y,d,d);lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(o,2);
   lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_img_recolor)(o,dark_ink,0);
   lv::fn<void(*)(void*,unsigned char,unsigned)>(lv_obj_set_style_img_recolor_opa)(o,light_fill?255:0,0);
   return o;
  }
  auto*g=box(tree,parent,key+":detached",x,y,d,d,0);
  auto*ring=box(tree,g,"ring",0,0,d,d,0,0x7fff);
  border(ring,2,light_fill?dark_ink:ring_grey);
  // A 2 px stroke from lower left to upper right, inside the ring.
  static const std::int16_t slash[4]={8,27,27,8};
  auto*line=tree.widget(g,lv_line_create,"slash");
  lv::style_value(line,lv_obj_set_style_line_width,2);
  lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_line_color)(line,light_fill?dark_ink:0xffffffffU,0);
  lv::fn<void(*)(void*,const void*,std::uint16_t)>(lv_line_set_points)(line,slash,2);
  lv::place(line,0,0,d,d);
  return g;
 }
 static bool light(std::uint32_t ink){return ink==dark_ink;}
 static void*box(KeyedTree&tree,void*parent,const std::string&key,int x,int y,int w,int h,std::uint32_t bg,int radius=0,bool clickable=false){
  auto*o=tree.widget(parent,lv_obj_create,key);
  stock_dialog_backdrop(o);
  lv::fn<void(*)(void*,unsigned)>(clickable?lv_obj_add_flag:lv_obj_clear_flag)(o,2);
  lv::fn<void(*)(void*,unsigned)>(lv_obj_clear_flag)(o,16);
  lv::place_aligned(o,x,y,w,h);lv::style_value(o,lv_obj_set_style_radius,radius);
  if(bg)lv::background(o,bg);else lv::style_value(o,lv_obj_set_style_bg_opa,0);
  return o;
 }
 static void border(void*o,int width,std::uint32_t rgb){
  lv::fn<void(*)(void*,std::uint32_t,unsigned)>(lv_obj_set_style_border_color)(o,rgb,0);
  lv::style_value(o,lv_obj_set_style_border_width,width);
 }
 static void*label(KeyedTree&tree,void*parent,const std::string&key,const std::string&t,int x,int y,int w,int h,std::uintptr_t font,std::uint32_t rgb,int align=1){
  auto*o=tree.widget(parent,lv_label_create,key);
  lv::style_label(o,font,rgb);lv::style_value(o,lv_obj_set_style_text_align,align);
  tree.text(o,t);lv::place_aligned(o,x,y,w,h);
  lv::fn<void(*)(void*,int)>(lv_label_set_long_mode)(o,1); // dotted
  return o;
 }
 // Appearance tiles filling (x,y,w,h) of parent; none for a plain colour.
 // A mask left from an earlier appearance is hidden.
 static std::vector<AppearanceTile> tiles(KeyedTree&tree,void*parent,const std::string&key,const Json&identity,int x,int y,int w,int h,int radius){
  const auto tiles=filament_appearance_tiles(identity,w,h);
  if(tiles.empty())return tiles;
  auto*mask=box(tree,parent,key,x,y,w,h,0,radius);clip_appearance(mask,radius);
  for(std::size_t i=0;i<tiles.size();++i)box(tree,mask,"tile:"+std::to_string(i),tiles[i].x,tiles[i].y,tiles[i].w,tiles[i].h,tiles[i].colour);
  return tiles;
 }
 // Side view of a spool, 20 x h: two flanges and the filament between them.
 static void spool(KeyedTree&tree,void*parent,const std::string&key,int x,int y,int h,const Json&identity,bool known){
  auto*g=box(tree,parent,key,x,y,20,h,0);
  const std::uint32_t flange=known?0xffd8d9dbU:lv::theme::muted;
  box(tree,g,"left",0,0,4,h,flange,2);box(tree,g,"right",16,0,4,h,flange,2);
  auto*core=box(tree,g,known?"core":"core-empty",4,4,12,h-8,known?identity_rgb(identity):0);
  if(!known){border(core,1,lv::theme::muted);return;}
  tiles(tree,g,"core-tiles",identity,4,4,12,h-8,0);
 }
 // A nozzle, 16 x 24: heater block tapering to the tip.
 static void nozzle(KeyedTree&tree,void*parent,const std::string&key,int x,int y,std::uint32_t rgb){
  auto*g=box(tree,parent,key,x,y,16,24,0);
  box(tree,g,"block",0,0,16,9,rgb,2);box(tree,g,"neck",3,9,10,5,rgb);box(tree,g,"cone",5,14,6,5,rgb);box(tree,g,"tip",7,19,2,4,rgb);
 }
};

}}
