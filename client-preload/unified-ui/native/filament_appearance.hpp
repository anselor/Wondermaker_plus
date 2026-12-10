// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"
#include "stock_api.hpp"
#include <vector>
namespace wmp_ui { namespace native {
inline void clip_appearance(void*object,int radius=-1){
 if(radius>=0)stock_function<void(*)(void*,int,unsigned)>(lv_obj_set_style_radius)(object,radius,0);
 stock_function<void(*)(void*,bool,unsigned)>(lv_obj_set_style_clip_corner)(object,true,0);
}
struct AppearanceTile {int x,y,w,h;std::uint32_t colour;};
// A colour stop: RGB and opacity (FF solid, 00 clear).
struct AppearanceStop {std::uint32_t rgb;unsigned alpha;};
// The colour of a stop drawn over a neutral grey checker cell.
inline std::uint32_t over_checker(const AppearanceStop&stop,unsigned neutral){
 std::uint32_t shade=0xff000000U;
 for(unsigned shift:{0u,8u,16u})shade|=((((stop.rgb>>shift)&255u)*stop.alpha+neutral*(255u-stop.alpha)+127u)/255u)<<shift;
 return shade;
}
// Fill the entire swatch. Native rounded-corner clipping trims partial edge
// cells smoothly; never discard whole cells to approximate a curved outline.
// Checker of light (235) and mid (155) grey cells, #EBEBEB and #9B9B9B, with
// each cell's colour (`at` its centre x) laid over at its opacity. Opacity 00
// is the plain grey checker.
template<class At>
inline std::vector<AppearanceTile> checker_tiles(At at,int width,int height){
 std::vector<AppearanceTile> result;
 const int cell=width<40?4:8;
 for(int y=0;y<height;y+=cell)for(int x=0;x<width;x+=cell){
  const int w=std::min(cell,width-x),h=std::min(cell,height-y);
  result.push_back({x,y,w,h,over_checker(at(x+w/2),((x/cell+y/cell)%2)?155u:235u)});
 }
 return result;
}
// Clear filament: opacity 00 (openACE "transparent" or "#RRGGBB00").
inline bool filament_clear(const Json&identity){return identity.is_object()&&filament_alpha(identity)==kFilamentClear;}
// Additional colours (beyond "color") each appearance allows: Gradient 4
// (5 in total), Co-extrusion 2 (3 in total), Standard none.
inline unsigned filament_extra_colour_limit(const std::string&appearance){
 return appearance=="gradient"?4u:appearance=="co-extrusion"?2u:0u;
}
// The colour stops of an identity: its colour at the identity's opacity, then
// for Gradient and Co-extrusion each extra colour at its own. Empty when a
// colour is unreadable.
inline std::vector<AppearanceStop> filament_appearance_stops(const Json&identity){
 std::vector<AppearanceStop> stops;
 std::uint32_t rgb=0;unsigned alpha=0;
 if(!filament_colour_parts(identity_display_text(identity,"color",""),rgb,alpha))return stops;
 stops.push_back({rgb,filament_alpha(identity)});
 // openACE transparent=true makes the whole filament clear.
 if(identity.value("transparent",Json())==Json(true)&&stops[0].alpha==kFilamentClear)return stops;
 const auto appearance=identity_display_text(identity,"appearance","standard");
 if(appearance!="gradient"&&appearance!="co-extrusion")return stops;
 const auto extra=identity.value("additional_colors",Json());
 if(!extra.is_array()||extra.empty()||extra.size()>filament_extra_colour_limit(appearance))return stops;
 std::vector<AppearanceStop> all=stops;
 for(const auto&value:extra){
  if(!value.is_string()||!filament_colour_parts(value.get<std::string>(),rgb,alpha))return stops;
  all.push_back({rgb,alpha});
 }
 return all;
}
// The tiles drawn over a swatch's base colour: none for a solid single colour;
// stripes (co-extrusion) or a 16-step blend (gradient); and the grey checker
// under every colour that is not solid.
inline std::vector<AppearanceTile> filament_appearance_tiles(const Json&identity,int width,int height){
 if(width<1||height<1)return {};
 auto stops=filament_appearance_stops(identity);
 if(stops.empty()){
  if(!filament_clear(identity))return {};
  stops.push_back({0,kFilamentClear});
 }
 const bool coextrusion=identity_display_text(identity,"appearance","standard")=="co-extrusion";
 const bool solid=std::all_of(stops.begin(),stops.end(),[](const AppearanceStop&s){return s.alpha>=kFilamentSolid;});
 if(solid&&stops.size()==1)return {};
 const int count=int(stops.size());
 // The stop (co-extrusion) or blend (gradient) at x, in 16 steps.
 const auto at=[&](int x)->AppearanceStop{
  if(count==1)return stops[0];
  if(coextrusion)return stops[std::min(count-1,x*count/width)];
  const int steps=std::min(16,width),step=std::min(steps-1,x*steps/width);
  const double position=steps==1?0.:double(step)*(count-1)/(steps-1);
  const auto left=std::min<std::size_t>(std::size_t(position),stops.size()-2);
  const double mix=position-left;
  AppearanceStop out{0,unsigned(stops[left].alpha*(1-mix)+stops[left+1].alpha*mix+0.5)};
  for(unsigned shift:{0u,8u,16u}){
   const auto low=(stops[left].rgb>>shift)&255u,high=(stops[left+1].rgb>>shift)&255u;
   out.rgb|=std::uint32_t(low*(1-mix)+high*mix+0.5)<<shift;
  }
  return out;
 };
 if(!solid)return checker_tiles(at,width,height);
 std::vector<AppearanceTile> tiles;
 const int stripes=coextrusion?count:std::min(16,width);
 for(int i=0;i<stripes;++i){
  const int start=i*width/stripes,end=(i+1)*width/stripes;
  if(end>start)tiles.push_back({start,0,end-start,height,0xff000000U|(coextrusion?stops[i]:at(start)).rgb});
 }
 return tiles;
}
}}
