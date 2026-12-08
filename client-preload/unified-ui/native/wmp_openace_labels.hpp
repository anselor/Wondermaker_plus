// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"

namespace wmp_ui { namespace native {
// A unit's display name: "ACE A" (with " - name" when it has its own name),
// else its name, else `fallback`. Never the unit id: a name equal to the id
// counts as no name, and an id passed as the fallback becomes "ACE unit".
inline std::string ace_unit_title(const Json&unit,const std::string&fallback){
 const auto id=unit.value("id","");
 const auto letter=identity_display_text(unit,"label","");
 auto name=identity_display_text(unit,"name","");
 if(name==id)name.clear();
 if(letter.empty())return !name.empty()?name:!fallback.empty()&&fallback!=id?fallback:"ACE unit";
 const auto title="ACE "+letter;
 return name.empty()||name==title?title:title+" - "+name;
}
// The display name of unit `id` in `units`: as ace_unit_title, numbered by
// its position ("ACE 2") when it has neither letter nor name; two units of
// the same name are told apart by position ("ACE 1 - Shelf"). Empty when
// the unit is not listed.
inline std::string ace_unit_name(const Json&units,const std::string&id){
 int index=0,found=-1;
 for(const auto&unit:units){if(unit.value("id","")==id){found=index;break;}++index;}
 if(found<0)return "";
 const auto position="ACE "+std::to_string(found+1);
 const auto title=ace_unit_title(units[std::size_t(found)],position);
 index=0;
 for(const auto&unit:units){
  if(index!=found&&ace_unit_title(unit,"ACE "+std::to_string(index+1))==title)return title==position?title:position+" - "+title;
  ++index;
 }
 return title;
}

// openACE defers a Stop pressed during tip shaping until the tip is done
// (step "tip_shape"), otherwise until the pull-back ends.
inline std::string openace_held_stop_text(const std::string&step){
 return step=="tip_shape"?"Stopping after the tip":"Stopping after the pull-back";
}

inline std::string ace_slot_title(const Json&source,int slot){
 return identity_display_text(source,"label","Slot "+std::to_string(slot+1));
}

// Head line of an ACE slot: the assigned head ("Head 4"); an unassigned
// slot has no head path and reads "Detached".
inline std::string ace_slot_target(const std::string&head,bool assigned){
 return assigned?head:"Detached";
}
}}
