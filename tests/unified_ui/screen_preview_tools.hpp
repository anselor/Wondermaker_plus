// SPDX-License-Identifier: GPL-3.0-or-later
// Part of screen_preview.cpp (included after screen_preview_mapping.hpp).
// Settings > Tools drawn by the production StockFilamentNative /
// StockToolheadView from openACE data projected by project(): an ACE-fed
// and a hand-fed loaded head, an empty head and a head that is not mounted.
namespace tools_preview {

inline Json page(Json data,unsigned head,const std::string&id,const std::string&title,const std::string&note){
 StockNavigationTabs tabs;auto f=filament_frame(2,tabs);
 StockFilamentNative view;view.attach(f.widgets,f.page,f.actions,f.tips);
 view.tool_mode(true,head);view.tool_data(data,10,220);
 view.tick(true,true);view.tick(true,true);
 auto result=capture(id,title,"tools-tab","Tab pane. Production: StockFilamentNative in tool mode; StockToolheadView draws the circled-number "
  "head chips (HeadTabs), the filament tile (TileArt, 180 x 128, 48 px edit pencil), Load/Unload and Dock/Mount, the distance "
  "chips (JogPad), nozzle temperature (TempField), nozzle type and Retract/Extrude (138 x 92, line chevrons). Stand-in: the stock "
  "Filament page objects it adopts. "+note);
 reset();return result;
}

// `mounted`: the one head on the carriage. The projection derives every
// head's "mounting" from the single attachment (projection.hpp), so exactly
// one head is "Mounted".
inline Json data_for(const std::string&root,bool empty_head3,int mounted){
 auto ui=mapping_preview::design_ui(root);
 if(empty_head3)for(auto&h:ui["heads"])if(h.value("id","")=="h3"){h["source"]=nullptr;h["state"]="empty";}
 auto data=mapping_preview::design_project(ui);
 data["owner"]="openace";data["capabilities"]["step"]=true;data["capabilities"]["toolhead_action"]=true;data["step_reverse"]=true;
 data["job"]={{"state","idle"}};
 // The nozzle dialog is available (save_nozzle), so nozzle type reads normal.
 data["capabilities"]["save_nozzle"]=true;
 data["attachment"]={{"state","attached"},{"head","h"+std::to_string(mounted)}};
 int i=0;
 for(auto&h:data["heads"]){
  h["mounting"]=i==mounted?"Mounted":"Not mounted";h["actual"]=i==0?215:28;h["target"]=i==0?220:0;h["can_extrude"]=i==0;
  h["nozzle"]={{"diameter","0.4 mm"},{"material",i==3?"Brass":"Hardened steel"}};++i;
 }
 return data;
}

inline void pages(const std::string&root,Json&pages){
 pages.push_back(page(data_for(root,false,0),0,"tools-ace-fed","Tools: head 1, ACE-fed (A1) loaded",
  "A1 left and the circled 1 right on the tile; brand and material below; Unload and Dock."));
 pages.push_back(page(data_for(root,false,3),3,"tools-hand-fed","Tools: head 4, hand-fed loaded",
  "Hand-fed head: the circled 4 is the tile title, then brand and material."));
 pages.push_back(page(data_for(root,true,3),3,"tools-empty","Tools: head 4, hand-fed and empty",
  "Light tile reading Empty; Load in Unload's place."));
 pages.push_back(page(data_for(root,false,0),1,"tools-not-mounted","Tools: head 2, not mounted",
  "Mount in Dock's place; Retract and Extrude disabled (the head cannot extrude)."));
}
}
