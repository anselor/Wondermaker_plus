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
// Fill the entire swatch. Native rounded-corner clipping trims partial edge
// cells smoothly; never discard whole cells to approximate a curved outline.
// Checker of light (235) and mid (155) grey cells; `tinted` mixes the colour
// in 4:1, untinted is the plain grey checker.
inline std::vector<AppearanceTile> checker_tiles(unsigned long rgb,bool tinted,int width,int height){
 std::vector<AppearanceTile> result;
 const int cell=width<40?4:8;
 for(int y=0;y<height;y+=cell)for(int x=0;x<width;x+=cell){
  const int w=std::min(cell,width-x),h=std::min(cell,height-y);
  const unsigned neutral=((x/cell+y/cell)%2)?155:235;
  std::uint32_t shade=0xff000000U;
  for(unsigned shift:{0u,8u,16u})shade|=(tinted?((((rgb>>shift)&255u)*4+neutral)/5):neutral)<<shift;
  result.push_back({x,y,w,h,shade});
 }
 return result;
}
inline std::vector<AppearanceTile> translucent_tiles(const Json&identity,int width,int height){
 if(identity_display_text(identity,"appearance","standard")!="translucent")return {};
 const auto hex=identity_display_text(identity,"color","#888888");
 return checker_tiles(std::stoul(hex.substr(1),nullptr,16),true,width,height);
}
// Clear filament (openACE "transparent"): the untinted checker, whatever its
// recorded RGB or appearance.
inline bool filament_clear(const Json&identity){return identity.is_object()&&identity.value("transparent",Json())==Json(true);}
// Additional colours (beyond "color") each appearance allows: Gradient 4
// (5 in total), Co-extrusion 2 (3 in total), Standard and Translucent none.
inline unsigned filament_extra_colour_limit(const std::string&appearance){
 return appearance=="gradient"?4u:appearance=="co-extrusion"?2u:0u;
}
inline std::vector<AppearanceTile> filament_appearance_tiles(const Json&identity,int width,int height){
 if(filament_clear(identity))return width<1||height<1?std::vector<AppearanceTile>():checker_tiles(0,false,width,height);
 const auto appearance=identity_display_text(identity,"appearance","standard");
 if(appearance=="translucent")return translucent_tiles(identity,width,height);
 if((appearance!="gradient"&&appearance!="co-extrusion")||width<1||height<1)return {};
 const auto extra=identity.value("additional_colors",Json());
 if(!extra.is_array()||extra.empty()||extra.size()>filament_extra_colour_limit(appearance))return {};
 const auto shades=[&]{
  auto values=Json::array({identity_display_text(identity,"color","")});
  for(const auto&value:extra)values.push_back(value);
  std::vector<std::uint32_t> rgb;
  for(const auto&value:values){
   if(!value.is_string())return std::vector<std::uint32_t>();
   const auto hex=value.get<std::string>();
   if(hex.size()!=7||hex.front()!='#'||hex.find_first_not_of("0123456789abcdefABCDEF",1)!=std::string::npos)
    return std::vector<std::uint32_t>();
   rgb.push_back(0xff000000U|std::stoul(hex.substr(1),nullptr,16));
  }
  return rgb;
 }();
 if(shades.empty())return {};
 std::vector<AppearanceTile> tiles;
 if(appearance=="co-extrusion"){
  const int count=int(shades.size());
  for(int i=0;i<count;++i){
   const int start=i*width/count,end=(i+1)*width/count;
   if(end>start)tiles.push_back({start,0,end-start,height,shades[i]});
  }
 }else{
  const int steps=std::min(16,width);
  for(int i=0;i<steps;++i){
   const int start=i*width/steps,end=(i+1)*width/steps;
   const double position=steps==1?0.:double(i)*(shades.size()-1)/(steps-1);
   const auto left=std::min<std::size_t>(std::size_t(position),shades.size()-2);
   const double mix=position-left;
   std::uint32_t shade=0xff000000U;
   for(unsigned shift:{0u,8u,16u}){
    const auto low=(shades[left]>>shift)&255u,high=(shades[left+1]>>shift)&255u;
    shade|=std::uint32_t(low*(1-mix)+high*mix+0.5)<<shift;
   }
   tiles.push_back({start,0,end-start,height,shade});
  }
 }
 return tiles;
}
}}
