#pragma once
#include "filament_service_client.hpp"
#include <cassert>
struct FilamentPort:wmp_openace::HttpPort {
 using Json=wmp_ui::Json;
 Json choices=Json::array(),record;unsigned executes=0,continues=0,reviews=0,cancels=0;
 std::string get(const std::string&)override{return "{}";}
 std::string post(const std::string&path,const std::string&body)override{
  const auto request=Json::parse(body);Json result;
  const auto action=path.substr(path.find_last_of('/')+1);
  if(action=="review"){
   ++reviews;auto source=request.at("source");if(source.is_null()&&choices.size()==1)source=choices[0]["id"];
   result={{"token",std::string(64,'a')},{"plan",{{"request",{{"client_session",request.at("session")},{"request_id",request.at("id")},{"head",request.at("head")},{"action",request.at("action")},{"source",request.at("source")}}},
    {"backend_session","backend"},{"supported",true},{"allowed",!source.is_null()},{"choices",choices},{"selected_source",source},{"context","review-context"},{"reason",source.is_null()?"Choose filament":""}}}};
  }else if(action=="submit"){
   ++executes;record=request;record["receipt_revision"]=1;record["state"]="waiting";record["cancel_requested"]=false;record["reason"]="";
   record["result"]={{"waiting",{{"kind",request.at("action")=="load"?"insert_filament":"remove_filament"},{"instruction",request.at("action")=="load"?"Insert filament into Head 3":"Remove filament from Head 3"},{"continuation","next"},{"context","prompt-context"}}}};
   result=record;
  }else if(action=="continue"){
   ++continues;assert(request.at("continuation")=="next"&&request.at("context")=="prompt-context");
   record["receipt_revision"]=record.value("receipt_revision",0)+1;
   record["state"]="complete";record["result"]["waiting"]=Json();record["result"]["last_continuation"]={{"request_id",request.at("continuation_id")}};result=record;
  }else if(action=="refresh")result=record;
  else if(action=="cancel"){++cancels;record["receipt_revision"]=record.value("receipt_revision",0)+1;record["state"]="interrupted";record["cancel_requested"]=true;result=record;}
  else assert(false);
  return Json{{"result",result}}.dump();
 }
};
