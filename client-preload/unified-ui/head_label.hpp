// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
namespace wmp_ui {
// "Head N" for a physical head id "h0".."h3", or fallback for anything else.
inline std::string head_label(const std::string&id,const std::string&fallback=""){
 return id.size()==2&&id[0]=='h'&&id[1]>='0'&&id[1]<='3'?"Head "+std::to_string(id[1]-'0'+1):fallback;
}
// "Head N" for a head index 0..3.
inline std::string head_label(unsigned index){return "Head "+std::to_string(index+1);}
}
