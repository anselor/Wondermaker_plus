// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// FilamentTrays: the tray and tile look of the Settings > Filament overview.
// Each ACE unit is a rounded tray of four slot tiles with a footer row under
// them (unit name, dryer, Edit unit; 48 px targets); hand-fed heads share an
// "External" tray named under its tiles. A tile is filled with the filament
// (appearance tiles included) and reads, in its ink:
//   "A1" (Bold_20) with the head icon right-aligned on the same line (the
//   circled head number, or the struck ring when detached), then brand and
//   material. A hand-fed head's tile shows its circled number as the title.
// The owner (StockAceFilaments) binds the tiles, buttons and menu; this
// component draws into the owner's KeyedTree.
// Pane 670 wide: tiles 151 x 92 (135 px text), unit tray 160; External
// tiles 151 x 124, External tray 164.
#include "filament_tile.hpp"
namespace wmp_ui { namespace native {

struct FilamentTrays {
 // External tiles are taller: a 48 px Load/Unload button fits under the name and brand.
 static constexpr int margin=12,pad=8,tile_gap=8,tile_h=92,external_tile_h=124,footer_h=48,unit_h=pad+tile_h+6+footer_h+6,external_h=pad+external_tile_h+4+22+6,gap=8;
 static int tray_w(int width){return width-2*margin;}
 static int tile_w(int width){return (tray_w(width)-2*pad-3*tile_gap)/4;}
 static int tile_x(int width,int index){return pad+index*(tile_w(width)+tile_gap);}
 static int footer_y(){return pad+tile_h+6;}
 static void*tray(KeyedTree&tree,void*parent,const std::string&key,int y,int width,int height){
  return TileArt::box(tree,parent,"tray:"+key,margin,y,tray_w(width),height,TileArt::tray_bg,12);
 }
 // title: "A1" (Bold_20, left); head: icon right of it (0..3 the circled
 // number, -1 struck ring, -2 none); title_head: icon in place of the title
 // (hand-fed heads); detail: brand and material; target: third line (a
 // hand-fed head's material).
 struct Tile{std::string title,detail,target;int head=-2,title_head=-2;Json identity=Json::object();bool empty=false;};
 // A slot tile, clickable; the caller binds it. Returns the tile.
 static void*tile(KeyedTree&tree,void*tray,const std::string&key,int x,int w,const Tile&m,int h=tile_h){
  const bool known=!m.empty&&TileArt::known_colour(m.identity);
  const std::uint32_t fill=m.empty?TileArt::empty_fill:known?TileArt::identity_rgb(m.identity):TileArt::unknown_fill;
  auto*t=TileArt::box(tree,tray,"tile:"+key,x,pad,w,h,fill,6,true);clip_appearance(t,6);
  const auto ink=TileArt::ink_on(TileArt::mean_rgb(TileArt::tiles(tree,t,"tiles",known?m.identity:Json::object(),0,0,w,h,0),fill));
  const int icon=TileArt::head_icon_size;
  if(m.title_head>=0)TileArt::head_icon(tree,t,"title",m.title_head,8,2,TileArt::light(ink));
  else TileArt::label(tree,t,"title",m.title,8,7,w-16-icon-4,25,MyriadPro_Bold_20,ink);
  if(m.head>-2)TileArt::head_icon(tree,t,"head",m.head,w-8-icon,2,TileArt::light(ink));
  TileArt::label(tree,t,"detail",m.detail,8,40,w-16,20,MyriadPro_Regular_16,ink);
  TileArt::label(tree,t,"target",m.target,8,62,w-16,20,MyriadPro_Regular_16,ink);
  return t;
 }
 // The slot menu row over a tray's tiles: an accent-outlined panel with the
 // slot name; the caller adds its 48 px buttons from x menu_buttons_x.
 static constexpr int menu_buttons_x=80;
 static void*menu(KeyedTree&tree,void*tray,int width,const std::string&key,const std::string&name,int h=tile_h){
  auto*m=TileArt::box(tree,tray,"menu:"+key,pad,pad,tray_w(width)-2*pad,h,lv::theme::panel,6,true);
  lv::hidden(m,false);
  TileArt::border(m,2,lv::theme::accent);
  TileArt::label(tree,m,"name",name,12,(h-25)/2,menu_buttons_x-16,25,MyriadPro_Bold_20,lv::theme::text);
  return m;
 }
 static int menu_button_w(int width,int count){return (tray_w(width)-2*pad-menu_buttons_x-12-(count-1)*8)/count;}
};

}}
