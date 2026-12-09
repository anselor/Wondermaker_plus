// SPDX-License-Identifier: GPL-3.0-or-later
// Part of screen_preview.cpp (included after screen_preview_tools.hpp).
// A hand-fed Unload on Settings > Tools at its last step: the heater is off
// and Klipper waits up to 3 min for the head sensor to read empty.
namespace procedure_preview {

inline Json unload_removing(const Json&fixture){
 StockNavigationTabs tabs;auto f=filament_frame(2,tabs);
 StockFilamentNative view;view.attach(f.widgets,f.page,f.actions,f.tips);
 view.tool_mode(true,2);view.tool_data(fixture,10,220);
 view.tick(true,true);view.tick(true,true);
 Json data=fixture;data["owner"]="standalone";data["session"]="preview-session";data["fresh"]=true;
 data["heads"]=Json::array({{{"id","h2"},{"actual",96},{"target",0}}});
 const char* const steps[][2]={{"homing","Home X/Y"},{"docking","Dock Head 1"},{"mounting","Mount Head 3"},
  {"preparing","Position Head 3"},{"heating","Wait for nozzle temperature"},{"feeding","Form tip, don't pull yet"},
  {"return_docking","Dock Head 3"},{"return_mounting","Mount Head 1"},{"returning","Position Head 1"},
  {"finishing","Finish and turn heater off"},{"removing","Pull the filament out"}};
 Json rows=Json::array();for(const auto&s:steps)rows.push_back({{"phase",s[0]},{"label",s[1]}});
 data["filament_operation"]={{"id","unload-1"},{"session","preview-session"},{"head","h2"},{"action","unload"},
  {"state","running"},{"phase","removing"},{"message","Pull the filament out of Head 3"},{"steps",rows}};
 StockFilamentProcedure dialog;
 dialog.cancel=[](const std::string&){return true;};
 dialog.open_tracking(view.content(),data,"h2","unload",{"unload-1","pending","Pull the filament out of Head 3"});
 auto result=capture("unload-removing","Unload: Pull the filament out",pane_scenario,
  pane_note+"Production: StockFilamentProcedure tracking a hand-fed Unload (filament_progress_view) on the Tools tab pane, "
  "at the \"removing\" wait with STOP offered. Stand-in: the stock Filament page objects it adopts.");
 dialog.close();reset();return result;
}

inline void pages(const Json&fixture,Json&out){out.push_back(unload_removing(fixture));}
}
