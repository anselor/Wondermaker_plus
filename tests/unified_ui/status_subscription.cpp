// SPDX-License-Identifier: GPL-3.0-or-later
#include "native/status_subscription.hpp"
#include <cassert>
using namespace wmp_ui;using namespace wmp_ui::native;
Json initial(){return {{"wmp_screen",{{"protocol",1},{"session_id","wm-a"},{"state_revision",1},{"observed_ms",100000},
 {"healthy",true},{"owner","standalone"},{"metadata_revisions",{{"core",0}}},{"operation",nullptr}}},
 {"extruder",{{"temperature",25.0},{"target",0.0},{"can_extrude",false}}}};}
int main(){
 StatusSubscription skewed;skewed.connect(1,false);
 assert(skewed.full(1,initial(),101.158,104040));
 assert(skewed.fresh(104881)&&!skewed.fresh(104883));
 StatusSubscription view;view.connect(1,false);assert(view.full(1,initial(),100.1,100100));assert(view.take_dirty());assert(view.fresh(100500));
 assert(view.delta(1,{{"extruder",{{"target",220.0}}}},100.5,100500));
 assert(view.status()["extruder"]["target"]==220.0&&view.status()["extruder"]["temperature"]==25.0&&view.status()["extruder"]["can_extrude"]==false);
 assert(view.dirty().size()==1&&view.dirty().count("extruder.target"));assert(view.take_dirty());
 assert(view.delta(1,{{"extruder",{{"can_extrude",true}}}},100.6,100600));assert(view.status()["extruder"]["can_extrude"]==true);assert(view.take_dirty());
 assert(view.delta(1,{{"wmp_screen",{{"observed_ms",101000}}}},101.,101100));assert(!view.take_dirty()&&view.fresh(102000));
 assert(view.delta(1,Json::object(),102.,102000));assert(!view.fresh(103001)); // Empty traffic cannot renew backend evidence.
 auto state=initial();state["wmp_screen"]["observed_ms"]=103000;
 assert(view.full(1,state,103.,103000));view.take_dirty();
 assert(view.delta(1,{{"wmp_screen",{{"operation",{{"id","load"}}}}}},103.1,103100));assert(view.status()["wmp_screen"]["operation"].is_object());
 assert(view.delta(1,{{"wmp_screen",{{"operation",nullptr}}}},103.2,103200));assert(view.status()["wmp_screen"]["operation"].is_null());
 assert(!view.delta(0,{{"wmp_screen",{{"session_id","old"}}}},103.3,103300));assert(view.fresh(103300));
 assert(!view.delta(1,{{"wmp_screen",{{"session_id","new"}}}},103.3,103300));assert(!view.bound());
 view.connect(2,false);assert(view.full(2,state,103.,103000));
 assert(!view.delta(2,{{"wmp_screen",{{"metadata_revisions",{{"core",-1}}}}}},103.1,103100));
 view.connect(3,false);assert(view.full(3,state,103.,103000));assert(!view.delta(3,{{"extruder",nullptr}},103.1,103100));
 view.connect(4,false);assert(view.full(4,state,103.,103000));assert(!view.delta(4,{{"extruder",{{"unsubscribed",true}}}},103.1,103100));
 view.connect(5,true);auto ace=state;ace["wmp_screen"]["owner"]="openace";
 ace["openace_live"]={{"session_id","ace-a"},{"config_revision",0},{"fault_sequence",0},{"tag_revision",1}};
 ace["openace_material_state"]={{"session_id","ace-a"},{"legacy_session_id",12}};
 assert(view.full(5,ace,103.,103000));assert(view.delta(5,{{"openace_live",{{"tag_revision",2}}}},103.1,103100));
 assert(!view.delta(5,{{"openace_live",{{"tag_revision",1}}}},103.2,103200));
 view.connect(6,true);assert(view.full(6,ace,103.,103000));
 assert(!view.delta(6,{{"openace_material_state",{{"session_id","new-ace"},{"legacy_session_id",12}}}},103.1,103100));
 view.connect(7,false);
 auto legacy=state;
 legacy["wmp_screen"]["owner"]="openace";
 legacy["openace"]={{"session_id",12},{"inventory",{{"ace0:0",{{"color","#008060"}}}}}};
 assert(view.full(7,legacy,103.,103000));
 assert(!view.delta(7,{{"openace",{{"session_id",13}}}},103.1,103100));
 assert(!view.bound()&&view.status().empty());
 view.connect(8,false);
 legacy["openace"]={{"session_id",13},{"inventory",Json::object()}};
 assert(view.full(8,legacy,103.2,103200));
 assert(view.status().at("openace").at("inventory").empty());
 view.connect(9,false);
 auto compact=state;
 compact["openace_ui"]={{"schema",1},{"session","12"},{"revision",7},{"config_revision",3},
  {"editor_revision",4},{"busy",nullptr}};
 compact["openace_progress"]={{"schema",1},{"session","12"},{"operation",nullptr}};
 assert(view.full(9,compact,103.3,103300)&&view.take_dirty());
 const Json duplicate={{"openace_ui",compact.at("openace_ui")},
  {"openace_progress",compact.at("openace_progress")}};
 assert(view.delta(9,duplicate,103.4,103400)&&!view.take_dirty());
 const Json automatic={{"id","oa-12-1"},{"kind","select"},{"origin","runout_auto_load"},{"result",nullptr}};
 const Json active={{"openace_progress",{{"operation",automatic}}}};
 assert(view.delta(9,active,103.41,103410)&&view.take_dirty());
 assert(view.status().at("openace_progress").at("operation")==automatic);
 assert(view.delta(9,active,103.42,103420)&&!view.take_dirty());
 auto terminal=automatic;terminal["result"]="paused";
 assert(view.delta(9,{{"openace_progress",{{"operation",terminal}}}},103.43,103430)&&view.take_dirty());
 auto manual=automatic;manual["id"]="oa-12-2";manual.erase("origin");
 assert(view.delta(9,{{"openace_progress",{{"operation",manual}}}},103.44,103440)&&view.take_dirty());
 assert(view.status().at("openace_progress").at("operation")==manual);
 assert(view.delta(9,{{"openace_ui",{{"editor_revision",5},{"revision",8}}}},103.5,103500));
 assert(view.dirty().count("openace_ui.editor_revision")==1&&view.take_dirty());
 assert(!view.delta(9,{{"openace_ui",{{"editor_revision",4},{"revision",9}}}},103.6,103600));
}
