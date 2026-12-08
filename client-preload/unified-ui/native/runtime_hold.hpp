// SPDX-License-Identifier: GPL-3.0-or-later
// Runtime routes for openACE's start-up hold (RB-14, RB-15). While the hold
// owns the G-code line, openACE lends it one command at a time through
// POST /printer/openace/hold; G-code sent any other way would wait behind it.
// resume_pause_worker_ keys: 0 abort, 1 jog, 2 stock bed heater, 3 filament settings.
#pragma once
#include "runtime.hpp"
namespace wmp_ui { namespace native {
inline std::string Runtime::hold_head(const Json&hold){
 const auto label=hold.value("head",Json());
 if(!label.is_string())return "";
 const auto&text=label.get_ref<const std::string&>();
 return text.size()==6&&text.compare(0,5,"Head ")==0&&text[5]>='1'&&text[5]<='4'?std::string("h")+char(text[5]-1):"";
}
inline std::string Runtime::hold_refusal(const Json&hold){
 const auto head=hold_head(hold);
 return (head.empty()?std::string("A head"):head_label(head))+" is held at start-up. Press Resume or Stop.";
}
inline Json Runtime::current_hold(){
 const auto data_view=stock_snapshot();const auto hold=data_view->value("openace_hold",Json());
 return hold.is_object()?hold:Json();
}
// openACE's lend accepts keys [A-Z][A-Z0-9_]{0,31} and values [A-Za-z0-9_.:+-]{1,64}.
inline bool hold_param_ok(const std::string&key,const Json&value){
 if(key.empty()||key.size()>32||key[0]<'A'||key[0]>'Z'||
    key.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=std::string::npos||!value.is_string())return false;
 const auto&text=value.get_ref<const std::string&>();
 return !text.empty()&&text.size()<=64&&
  text.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.:+-")==std::string::npos;
}
// KEY=VALUE words of one G-code line after its command name; a quoted value
// loses its quotes. Returns false for anything else.
inline bool hold_line_params(const std::string&line,const std::string&command,Json&params){
 if(line.compare(0,command.size()+1,command+" ")!=0)return false;
 params=Json::object();
 std::size_t at=command.size();
 while(at<line.size()){
  if(line[at]==' '){++at;continue;}
  const auto equals=line.find('=',at);
  if(equals==std::string::npos)return false;
  const auto key=line.substr(at,equals-at);
  std::string value;
  if(equals+1<line.size()&&line[equals+1]=='"'){
   const auto close=line.find('"',equals+2);
   if(close==std::string::npos)return false;
   value=line.substr(equals+2,close-equals-2);at=close+1;
  }else{
   const auto space=line.find(' ',equals);
   value=line.substr(equals+1,space==std::string::npos?std::string::npos:space-equals-1);
   at=space==std::string::npos?line.size():space;
  }
  if(key.empty()||key.find(' ')!=std::string::npos||params.contains(key))return false;
  params[key]=value;
 }
 return true;
}
inline std::string Runtime::send_hold_run(const Json&hold,BoundedWorker*worker,unsigned key,const std::string&command,
                                          const Json&params,const std::string&what,const std::string&unconfirmed,bool page){
 const auto id=hold.value("id",Json());
 if(!id.is_string()||id.get_ref<const std::string&>().empty())
  return what+" was not sent: the start-up hold has no id. Press Resume or Stop.";
 for(auto it=params.begin();it!=params.end();++it)if(!hold_param_ok(it.key(),it.value()))
  return what+" was not sent: "+it.key()+" cannot be sent to the held print.";
 if(!worker||!off_http_)return what+" was not sent: the printer connection is unavailable.";
 const auto body=Json{{"id",id},{"action","run"},{"command",command},{"params",params}}.dump();
 if(!worker->submit(key,[this,body,what,unconfirmed,page]{
  std::string message;
  try{
   const auto reply=Json::parse(off_http_->post("/printer/openace/hold",body));
   if(reply.contains("error"))message=what+" was refused: "+reply.at("error").value("message","no reason given.");
   else{
    const auto&result=reply.at("result");
    const auto reason=result.value("reason","");
    if(!result.value("accepted",false))message=what+" was refused"+(reason.empty()?std::string("."):": "+reason);
    else if(result.contains("error"))message=what+" failed: "+result.at("error").get<std::string>();
   }
  }catch(...){message=unconfirmed;}
  std::lock_guard<std::mutex>lock(mutex_);
  if(page)off_message_=message;else if(!message.empty())maintenance_refusal_=message;
 }))return what+" was not sent. Try again.";
 return "";
}
inline bool Runtime::route_stock_heater(const std::string&command){
 const auto hold=current_hold();
 if(!hold.is_object())return false;
 std::string heater,target;Json params;
 if(command.compare(0,6,"M140 S")==0){heater="heater_bed";target=command.substr(6);}
 else if(hold_line_params(command,"SET_HEATER_TEMPERATURE",params)&&params.size()==2&&
         params.contains("HEATER")&&params.contains("TARGET")){
  heater=params["HEATER"];target=params["TARGET"];
  if(heater!="heater_bed"&&heater!="extruder"&&heater!="extruder1"&&heater!="extruder2"&&heater!="extruder3")return false;
 }else return false;
 const bool bed=heater=="heater_bed";
 const auto label=bed?std::string("Bed"):head_label(heater=="extruder"?0u:unsigned(heater.back()-'0'));
 const auto why=send_hold_run(hold,bed?resume_pause_worker_.get():off_worker_.get(),bed?2u:(heater=="extruder"?0u:unsigned(heater.back()-'0')),
  "SET_HEATER_TEMPERATURE",{{"HEATER",heater},{"TARGET",target}},label+" heater change",
  label+" heater change could not be confirmed. Check its temperature.",false);
 if(!why.empty())navigation_refused(why);
 return true;
}
inline Receipt Runtime::held_management(const std::string&command){
 const auto hold=current_hold();
 if(!hold.is_object())return {};
 Json params;
 if(!hold_line_params(command,"OPENACE_SET_FILAMENT",params))return {"","refused",hold_edit_refusal};
 const auto why=send_hold_run(hold,resume_pause_worker_.get(),3,"OPENACE_SET_FILAMENT",params,"Filament settings change",
  "Filament settings change could not be confirmed. Check the filament settings.",true);
 // Accepted for sending: nothing is tracked; a failure arrives as a line.
 return why.empty()?Receipt{"","complete",""}:Receipt{"","refused",why};
}
inline void Runtime::install_hold_routes(){
 backend_.held=[this](const std::string&command){return held_management(command);};
 filament_settings_.refusal=[this](const Request&){return current_hold().is_object()?std::string(hold_edit_refusal):std::string();};
}
}}
