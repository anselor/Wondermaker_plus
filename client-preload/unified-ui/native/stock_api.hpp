// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ui/lv.hpp"
namespace wmp_ui { namespace native {
// Stock-named entry points to the UiKit primitives in ui/lv.hpp.
template<class F>inline F stock_function(std::uintptr_t address){return lv::fn<F>(address);}
inline bool stock_object_valid(void*object){return lv::valid(object);}
inline bool stock_object_visible(void*object){return lv::on_screen(object);}
inline void stock_object_place(void*object,int x,int y,int width,int height){lv::place(object,x,y,width,height);}
}}
