// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <map>
#include <string>
namespace wmp_ui {
// WM material defaults shared by the ACE metadata editor and its serializer.
inline int filament_default_temperature(const std::string&material){
 static const std::map<std::string,int> temperatures={{"PLA",220},{"PLA Silk",220},{"ABS",250},{"PETG",250},{"PLA Matte",220},{"PLA Metal",220},{"ABS Matte",250},{"PETG Matte",250},{"PVA",220},{"TPE",230},{"Marble",220},{"HIPS",250},{"TPU",230},{"PET",300},{"Wood",220},{"ASA",260},{"PA",260},{"PC",270},{"PCTG",260},{"PA6",260},{"PA12",260},{"PP",240}};
 const auto found=temperatures.find(material);
 return found==temperatures.end()?0:found->second;
}
}
