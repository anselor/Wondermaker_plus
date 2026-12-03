// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"
namespace wmp_ui { namespace native {
// Inventory-demand reducer. Caller supplies only a qualified paired
// live view and disconnects this reducer when that view loses freshness.
// No commands, RFID reads, transport, or motion permission live here.
class OpenAceInventoryView {
    std::uint64_t epoch_=0, serial_=0;
    Json context_, pending_, values_;
    bool connected_=false, visible_=false, ready_=false;
    std::int64_t fetched_=-1;
    static bool natural(const Json& v){return v.is_number_integer()&&v.get<std::int64_t>()>=0;}
    static Json context(const Json& live){
        if(!live.is_object()||!live.value("session_id",Json()).is_string()
           ||live.at("session_id").get<std::string>().empty()
           ||!natural(live.value("config_revision",Json()))
           ||!live.value("slot_presence",Json()).is_object()
           ||(live.contains("management_revision")&&!natural(live.at("management_revision")))
           ||(live.contains("tag_revision")&&!natural(live.at("tag_revision"))))throw std::runtime_error("Invalid inventory context");
        return Json{{"session_id",live.at("session_id")},{"config_revision",live.at("config_revision")},
            {"management_revision",live.value("management_revision",Json())},
            {"tag_revision",live.value("tag_revision",Json())},{"slot_presence",live.at("slot_presence")},
            {"connected",live.value("connected",Json())}};
    }
    void invalidate(){++serial_;pending_=Json();values_=Json();ready_=false;fetched_=-1;}
public:
    bool connect(std::uint64_t epoch){
        if(epoch<=epoch_)return false;
        epoch_=epoch;connected_=true;visible_=false;context_=Json();invalidate();return true;
    }
    void disconnected(){connected_=false;visible_=false;context_=Json();invalidate();}
    bool observe(std::uint64_t epoch,const Json& live,bool visible){
        if(epoch!=epoch_||!connected_)return false;
        try{
            auto next=context(live);
            if(next!=context_||visible!=visible_)invalidate();
            context_=std::move(next);visible_=visible;return true;
        }catch(...){disconnected();return false;}
    }
    Json request(std::int64_t now){
        if(!connected_||!visible_||!context_.is_object()||!pending_.is_null()||now<0)return Json();
        const bool legacy=context_.at("tag_revision").is_null();
        if(ready_&&(!legacy||(now>=fetched_&&now-fetched_<1500)))return Json();
        pending_={{"epoch",epoch_},{"serial",++serial_},{"context",context_}};
        return pending_;
    }
    bool accept(const Json& token,const Json& observed_live,const Json& inventory,std::int64_t now){
        if(!connected_||!visible_||pending_.is_null()||token!=pending_)return false;
        try{
            if(context(observed_live)!=context_||!inventory.is_object()||now<0){invalidate();return false;}
            values_=inventory;ready_=true;fetched_=now;pending_=Json();return true;
        }catch(...){invalidate();return false;}
    }
    void failed(const Json& token){if(!pending_.is_null()&&token==pending_)invalidate();}
    const Json& inventory()const{
        static const Json missing;
        return connected_&&visible_&&ready_?values_:missing;
    }
};
}}
