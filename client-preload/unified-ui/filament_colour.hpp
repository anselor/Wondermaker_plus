// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Filament colour text: "#RRGGBB" (solid) or "#RRGGBBAA", where AA is the
// opacity: FF solid, 80 translucent, 00 clear. One parser for every reader.
#include <nlohmann/json.hpp>
#include <cstdint>
#include <cstdio>
#include <string>
namespace wmp_ui {
constexpr unsigned kFilamentSolid=255,kFilamentTranslucent=128,kFilamentClear=0;
inline bool filament_colour_parts(const std::string&text,std::uint32_t&rgb,unsigned&alpha){
 if((text.size()!=7&&text.size()!=9)||text[0]!='#'||text.find_first_not_of("0123456789abcdefABCDEF",1)!=std::string::npos)return false;
 rgb=std::uint32_t(std::stoul(text.substr(1,6),nullptr,16));
 alpha=text.size()==9?unsigned(std::stoul(text.substr(7),nullptr,16)):kFilamentSolid;
 return true;
}
inline bool filament_colour_text(const std::string&text){std::uint32_t rgb;unsigned alpha;return filament_colour_parts(text,rgb,alpha);}
// Lower case; FF is written as "#RRGGBB".
inline std::string filament_colour_hex(std::uint32_t rgb,unsigned alpha){
 char text[10];
 if(alpha>=kFilamentSolid)std::snprintf(text,sizeof text,"#%06x",unsigned(rgb&0xffffffU));
 else std::snprintf(text,sizeof text,"#%06x%02x",unsigned(rgb&0xffffffU),alpha);
 return text;
}
// The same colour at another opacity; text that is not a colour is returned as is.
inline std::string filament_colour_with_alpha(const std::string&text,unsigned alpha){
 std::uint32_t rgb;unsigned old;return filament_colour_parts(text,rgb,old)?filament_colour_hex(rgb,alpha):text;
}
// Opacity of an identity: the colour's AA; else openACE transparent=true is
// clear (00); else a legacy "translucent" appearance is 80; else solid.
inline unsigned filament_alpha(const nlohmann::json&identity){
 if(!identity.is_object())return kFilamentSolid;
 const auto colour=identity.value("color",nlohmann::json());
 std::uint32_t rgb;unsigned alpha=kFilamentSolid;
 if(colour.is_string()&&filament_colour_parts(colour.get<std::string>(),rgb,alpha)&&colour.get<std::string>().size()==9)return alpha;
 if(identity.value("transparent",nlohmann::json())==nlohmann::json(true))return kFilamentClear;
 const auto appearance=identity.value("appearance",nlohmann::json());
 if(appearance==nlohmann::json("translucent"))return kFilamentTranslucent;
 return kFilamentSolid;
}
// openACE rows: "color_rgba" ("#RRGGBBAA", upper case, FF included; "" is
// unknown) next to "color" ("#RRGGBB"). Folds it into "color": #RRGGBB when
// solid, else #RRGGBBAA. Without it (older openACE builds) "color" and
// "transparent" stand as they are.
inline void filament_colour_from_rgba(nlohmann::json&row){
 if(!row.is_object())return;
 const auto rgba=row.value("color_rgba",nlohmann::json());row.erase("color_rgba");
 std::uint32_t rgb=0;unsigned alpha=0;
 if(!rgba.is_string()||rgba.get<std::string>().size()!=9||!filament_colour_parts(rgba.get<std::string>(),rgb,alpha))return;
 const auto text=rgba.get<std::string>();
 row["color"]=alpha>=kFilamentSolid?text.substr(0,7):text;
 if(alpha==kFilamentClear)row["transparent"]=true;
}
// A legacy "translucent" appearance becomes a standard colour at 80 (or the
// colour's own opacity when it has one).
inline void filament_migrate_translucent(nlohmann::json&identity){
 if(!identity.is_object()||identity.value("appearance",nlohmann::json())!=nlohmann::json("translucent"))return;
 const auto alpha=filament_alpha(identity);identity["appearance"]="standard";
 const auto colour=identity.value("color",nlohmann::json());
 if(colour.is_string()&&filament_colour_text(colour.get<std::string>()))identity["color"]=filament_colour_with_alpha(colour.get<std::string>(),alpha);
}
// Plain words for an opacity: "Clear", "Translucent 50%", "Solid".
inline std::string filament_alpha_text(unsigned alpha){
 if(alpha==kFilamentClear)return "Clear";
 if(alpha>=kFilamentSolid)return "Solid";
 return "Translucent "+std::to_string((alpha*100+127)/255)+"%";
}
// An identity's colour in words: "#ff0000", "#ff0000 · Translucent 50%", "Clear".
inline std::string filament_colour_caption(const nlohmann::json&identity){
 const auto alpha=filament_alpha(identity);
 if(alpha==kFilamentClear)return "Clear";
 std::string text;
 const auto colour=identity.is_object()?identity.value("color",nlohmann::json()):nlohmann::json();
 std::uint32_t rgb=0;unsigned own=0;
 if(colour.is_string()&&filament_colour_parts(colour.get<std::string>(),rgb,own))text=colour.get<std::string>().substr(0,7);
 if(alpha<kFilamentSolid)text+=(text.empty()?"":" · ")+filament_alpha_text(alpha);
 return text;
}
}
