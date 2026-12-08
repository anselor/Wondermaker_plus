// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// KeyedWidgets: plain LVGL objects kept in a KeyedTree, for views that do
// their own layout, styling and event binding but leave creation and
// retirement to the tree. Each call returns the object for (parent, key),
// created on the first request of a frame sequence and the same object on
// later requests; keys not requested in a frame are deleted by retire().
//   box    - lv_obj
//   label  - lv_label
//   image  - lv_img
//   button - lv_btn (no caption; request a label under it)
#include "keyed_tree.hpp"
#include <string>
namespace wmp_ui { namespace native {

struct KeyedWidgets {
 static void*box(KeyedTree&tree,void*parent,const std::string&key){return tree.widget(parent,lv_obj_create,key);}
 static void*label(KeyedTree&tree,void*parent,const std::string&key){return tree.widget(parent,lv_label_create,key);}
 static void*image(KeyedTree&tree,void*parent,const std::string&key){return tree.widget(parent,lv_img_create,key);}
 static void*button(KeyedTree&tree,void*parent,const std::string&key){return tree.widget(parent,lv_btn_create,key);}
};

}}
