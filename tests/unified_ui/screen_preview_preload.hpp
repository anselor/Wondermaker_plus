// Part of screen_preview.cpp (included there, one translation unit).
// Auto-preload pages in Settings > Filament: the filament editor with the
// preload header (RELEASE, PREVIOUS, NEXT/LOAD) and the load's progress and
// result (PreloadFlow's ProcedureView). Fixtures:
// tests/fixtures/preload/preload_status.json.
Json preload_scenario(const std::string&root,const std::string&name,bool openace=false){
 std::ifstream in(root+"tests/fixtures/preload/preload_status.json");Json all;in>>all;
 Json d={{"owner",openace?"openace":"standalone"},{"session","preview"},{"fresh",true},{"job",{{"state","idle"}}},
  {"units",Json::array()},{"capabilities",{{"save_identity",true},{"load",true}}},{"heads",Json::array()},{"sources",Json::array()},
  {"materials",Json::array({"PLA","PETG","ABS"})},{"brands",Json::array({"Generic","Polymaker"})}};
 const char*colours[]={"#d03030","#2f7fd0","#30b050","#e0c020"};
 for(unsigned i=0;i<4;++i){
  const auto id="h"+std::to_string(i);
  d["heads"].push_back({{"id",id},{"name",head_label(i)},{"actual",i==0?150:28},{"target",i==0?220:0},{"loaded",{{"state","empty"}}}});
  d["sources"].push_back({{"id","external:"+id},{"kind","external"},{"head",id},{"name",head_label(i)},{"available",true},
   {"identity",{{"brand","Polymaker"},{"material","PLA"},{"color",colours[i]}}}});
 }
 if(openace)d["openace_preload"]=true;
 for(auto it=all.at(name).begin();it!=all.at(name).end();++it)d[it.key()]=it.value();
 return d;
}
Json preload_page(const std::string&root,const std::string&id,const std::string&title,const std::string&head,const PreloadPage&page){
 const auto data=preload_scenario(root,"three_gripped");
 StockNavigationTabs tabs;auto f=filament_frame(1,tabs);
 StockFilamentNative view;view.attach(f.widgets,f.page,f.actions,f.tips);
 view.ace_mode(true,0);view.clear_ace_filter();view.tool_data(data,10,220);view.tick(true,true);
 view.ace_controls().open_load("external:"+head);view.ace_controls().preload(page);
 view.tick(true,true);view.tick(true,true);
 auto result=capture(id,title,pane_scenario,pane_note+"Production: StockAceFilaments load editor with a PreloadPage "
  "(Runtime::update_preload); header RELEASE, PREVIOUS, NEXT or LOAD as 128 x 48 targets.");
 reset();return result;
}
Json preload_progress_page(const std::string&root,const std::string&id,const std::string&title,const std::vector<std::string>&steps){
 StockNavigationTabs tabs;auto f=filament_frame(1,tabs);
 PreloadFlow flow;
 for(const auto&step:steps)flow.observe(preload_scenario(root,step));
 flow.open_at("");flow.render(surface::tab_pane(f.content));
 auto result=capture(id,title,pane_scenario,pane_note+"Production: PreloadFlow's ProcedureView in the Filament content, "
  "rows in load-queue order, the current head's step and heat reading as the heading ("+steps.back()+").");
 flow.close();reset();return result;
}
void preload_pages(const std::string&root,Json&pages){
 PreloadPage page;page.on=true;page.notice="Filament held in Head 2.";
 page.head="h1";page.single=true;page.title="Head 2 \xc2\xb7 Load filament";
 pages.push_back(preload_page(root,"preload-single","Preload: one head",page.head,page));
 page.single=false;page.first=false;page.last=false;page.title="Head 2 \xc2\xb7 2 of 3";
 pages.push_back(preload_page(root,"preload-middle","Preload: middle page",page.head,page));
 page.head="h3";page.last=true;page.title="Head 4 \xc2\xb7 3 of 3";page.notice="Filament held in Head 4.";
 pages.push_back(preload_page(root,"preload-last","Preload: last page",page.head,page));
 pages.push_back(preload_progress_page(root,"preload-progress","Preload: loading",{"standalone_running"}));
 pages.push_back(preload_progress_page(root,"preload-failed","Preload: load failed",{"standalone_running","standalone_failed"}));
}
