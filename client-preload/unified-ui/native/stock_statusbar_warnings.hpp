// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"

namespace wmp_ui { namespace native {
// Factory 1.1.13 uses these same codes in every language.
inline int stock_runout_head(const char*text){
 if(!text)return -1;
 if(std::strncmp(text,"!! ",3)==0)text+=3;
 const char*const codes[]={"ZRU-M002:","ZRU-M005:","ZRU-M008:","ZRU-M011:"};
 for(int head=0;head<4;++head)if(std::strncmp(text,codes[head],9)==0)return head;
 return -1;
}
inline bool openace_runout_transition(const Json&data){
 if(!data.value("fresh",false)||!mode_of(data).openace())return false;
 const auto state=data.value("job",Json::object()).value("state","");
 if(state!="printing"&&state!="paused")return false;
 if(!data.value("openace_resuming","").empty())return true;
 const auto progress=data.value("openace_progress",Json::object());
 const auto session=data.value("session","");
 if(session.empty()||progress.value("session","")!=session)return false;
 const auto operation=progress.value("operation",Json());
 if(!operation.is_object()||operation.value("id","").empty())return false;
 const auto result=operation.value("result",Json(false));
 if(result.is_null())return true;
 const auto attention=data.value("openace_pause_attention",Json::object());
 return state=="paused"&&operation.value("kind","")=="select"&&(result=="stopped"||result=="paused")&&
  attention.value("code","")=="operation_failed"&&attention.value("resume",false);
}
// A factory runout notice is only meaningful during a print. Status is
// published on change, so an idle printer's last status is current even
// when it is old; do not require a recent publication here.
inline bool stock_runout_notice_obsolete(int head,const Json&data){
 if(head<0||!data.is_object())return false;
 const auto mode=mode_of(data);
 if(!mode.controlled())return false;
 const auto job=data.value("job",Json::object()).value("state","");
 if(job!="printing"&&job!="paused")return true;
 if(openace_runout_transition(data))return true;
 const auto procedure=data.value("filament_operation",Json::object());
 const auto state=procedure.value("state","");
 const auto action=procedure.value("action","");
 return procedure.value("head","")=="h"+std::to_string(head)&&(action=="load"||action=="unload")&&
  (state=="running"||state=="pending");
}
// openACE unit-identity lines (an ACE that is not a registered unit, a unit
// with no recorded identity, two units saved with one identity) say what to
// do and no attention carries them: they stay on the status bar as written.
inline bool openace_identity_notice(const char*text){
 if(!text)return false;
 if(std::strncmp(text,"!! ",3)==0)text+=3;
 if(std::strncmp(text,"openace: ",9)!=0)return false;
 for(const auto*phrase:{"a new ACE is attached","has no recorded identity","were saved with the same ACE identity"})
  if(std::strstr(text,phrase))return true;
 return false;
}
inline bool stock_openace_console_warning(const char*text){
 if(!text)return false;
 if(std::strncmp(text,"!! ",3)==0)text+=3;
 return std::strncmp(text,"openace:",8)==0&&!openace_identity_notice(text);
}
inline std::string stock_openace_warning_caption(const Json&data){
 if(!data.is_object()||!data.value("fresh",false)||!mode_of(data).openace())return "";
 return data.value("openace_attention_message","");
}
inline bool statusbar_warning_retired(const char*text,const Json& retired){
 if(!text||!*text||!retired.is_array())return false;
 auto displayed=std::string(text);
 const auto strip_prefix=[](std::string value){
  if(value.compare(0,3,"!! ")==0)value.erase(0,3);
  return value;
 };
 displayed=strip_prefix(displayed);
 std::string prefix;
 for(const auto*suffix:{"...","\xe2\x80\xa6"}){
  const auto size=std::char_traits<char>::length(suffix);
  if(displayed.size()>=size&&displayed.compare(displayed.size()-size,size,suffix)==0){
   prefix=displayed.substr(0,displayed.size()-size);
   break;
  }
 }

 for(const auto&warning:retired){
  if(!warning.is_string())continue;
  const auto full=strip_prefix(warning.get<std::string>());
  if(displayed==full)return true;
  if(prefix.size()>9&&prefix.compare(0,9,"openace: ")==0&&full.size()>prefix.size()&&
     full.compare(0,prefix.size(),prefix)==0)return true;
 }
 return false;
}
}}
