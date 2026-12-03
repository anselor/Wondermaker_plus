// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// NoticeBar: the message line for transient captions and refusals. A message
// answers one press; it ends when cleared or when the owner's live-state
// signature differs from the one recorded when it was shown. Without a
// message the line shows the caller's fallback caption.
#include "lv.hpp"
#include <string>
namespace wmp_ui { namespace native {
class NoticeBar{
public:
 void show(std::string text,std::string signature){text_=std::move(text);signature_=std::move(signature);}
 void clear(){text_.clear();}
 // Ends the message once live state has moved on.
 void observe(const std::string&signature){if(!text_.empty()&&signature!=signature_)text_.clear();}
 bool empty()const{return text_.empty();}
 const std::string&text()const{return text_;}
 std::string caption(const std::string&fallback)const{return text_.empty()?fallback:text_;}
 // Writes the message, or `fallback`, to the line's label.
 void render(void*label,const std::string&fallback)const{lv::text(label,caption(fallback));}
private:
 std::string text_,signature_;
};
}}
