// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"

namespace wmp_ui { namespace native {
inline std::string ace_unit_title(const Json&unit,const std::string&fallback){
 const auto letter=identity_display_text(unit,"label","");
 const auto name=identity_display_text(unit,"name",fallback);
 if(letter.empty())return name;
 const auto title="ACE "+letter;
 return name.empty()||name==unit.value("id",fallback)||name==title?title:title+" - "+name;
}

inline std::string ace_slot_title(const Json&source,int slot){
 return identity_display_text(source,"label","Slot "+std::to_string(slot+1));
}
}}
