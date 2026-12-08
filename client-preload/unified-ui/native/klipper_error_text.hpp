// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// klipper_error_text: the message of a Klipper command error without the
// wrappers Klipper adds around a macro's own text, e.g.
//   "Error evaluating 'gcode_macro G29:gcode': gcode.CommandError: Choose a
//    bed temperature from 40 to 115 C."  ->  "Choose a bed temperature from
//    40 to 115 C."
// Removed from the start, repeatedly: "Error evaluating '<template>': " and
// "<module>.<Name>Error: " (a dotted name ending in "Error"). Any other text
// is returned unchanged.
#include <cctype>
#include <string>
namespace wmp_ui { namespace native {
inline std::string klipper_error_text(std::string text){
 static const std::string evaluating="Error evaluating '";
 for(bool changed=true;changed;){
  changed=false;
  if(text.compare(0,evaluating.size(),evaluating)==0){
   const auto end=text.find("': ",evaluating.size());
   if(end!=std::string::npos){text.erase(0,end+3);changed=true;continue;}
  }
  std::size_t i=0;
  while(i<text.size()&&(std::isalnum(static_cast<unsigned char>(text[i]))||text[i]=='_'||text[i]=='.'))++i;
  if(i>5&&text.compare(i,2,": ")==0&&text.find('.')<i&&text.compare(i-5,5,"Error")==0){text.erase(0,i+2);changed=true;}
 }
 return text;
}
}}
