// Part of screen_preview.cpp (included there, one translation unit).
// Filament editor in Settings > Filament scrolled to the bottom, one page per
// appearance: Single (Standard), Gradient with 5 colours, Co-extrusion with
// 3 colours. Standalone owner with a profile list (the longest form) and an
// unsaved colour change, so the notice under the form has two lines.
Json editor_scrolled_page(const std::string&appearance,const Json&extra,const std::string&id,const std::string&title){
 Json identity={{"brand","Generic"},{"material","PLA"},{"color","#d03030"},{"appearance",appearance}};
 if(!extra.empty())identity["additional_colors"]=extra;
 Json d={{"owner","standalone"},{"session","preview"},{"fresh",true},{"job",{{"state","idle"}}},
  {"units",Json::array()},{"capabilities",{{"save_identity",true},{"load",true}}},{"heads",Json::array()},{"sources",Json::array()},
  {"materials",Json::array({"PLA","PETG","ABS"})},{"brands",Json::array({"Generic","Polymaker"})},
  {"filament_catalogue",Json::array({{{"name","Generic PLA"},{"identity",{{"brand","Generic"},{"material","PLA"},{"color","#ffffff"}}}}})}};
 for(unsigned i=0;i<4;++i){
  const auto head="h"+std::to_string(i);
  d["heads"].push_back({{"id",head},{"name",head_label(i)},{"actual",28},{"target",0},{"loaded",{{"state","empty"}}}});
  d["sources"].push_back({{"id","external:"+head},{"kind","external"},{"head",head},{"name",head_label(i)},{"available",true},
   {"identity",i==1?identity:Json{{"brand","Generic"},{"material","PLA"},{"color","#2f7fd0"}}}});
 }
 StockNavigationTabs tabs;auto f=filament_frame(1,tabs);
 StockFilamentNative view;view.attach(f.widgets,f.page,f.actions,f.tips);
 view.ace_mode(true,0);view.clear_ace_filter();view.tool_data(d,10,220);view.tick(true,true);
 view.ace_controls().open_head_identity("h1");view.ace_controls().colour_draft("external:h1","#e0c020");
 view.tick(true,true);view.tick(true,true);
 // Scroll the editor pane to its bottom, as a finger drag would.
 for(auto*pane:f.content->children)if(pane->live&&pane->dir==12){
  int bottom=0;for(auto*c:pane->children)if(c->live&&!(c->flags&1))bottom=std::max(bottom,c->y+c->h);
  pane->scroll=std::max(0,bottom-pane->h);
 }
 auto result=capture(id,title,pane_scenario,pane_note+"Production: StockAceFilaments filament editor (standalone, profile list), "
  "scrolled to the bottom; the notice under the form shows both lines.");
 reset();return result;
}
void editor_scrolled_pages(Json&pages){
 pages.push_back(editor_scrolled_page("standard",Json::array(),"editor-scrolled-single","Filament editor: Single, scrolled to the bottom"));
 pages.push_back(editor_scrolled_page("gradient",Json::array({"#f4f4f0","#3060d0","#30b050","#202020"}),
  "editor-scrolled-gradient","Filament editor: Gradient (5 colours), scrolled to the bottom"));
 pages.push_back(editor_scrolled_page("co-extrusion",Json::array({"#f4f4f0","#3060d0"}),
  "editor-scrolled-coextrusion","Filament editor: Co-extrusion (3 colours), scrolled to the bottom"));
}
