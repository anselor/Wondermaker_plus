// Part of native_lifecycle.cpp (included there, one translation unit).
// Tests for behaviour that had no direct coverage.
#include <fcntl.h>
#include <sys/stat.h>

// Home mini status: an empty ACE slot shows a grey diagonal from its
// bottom-left to its top-right; a loaded slot shows none.
static void home_mini_empty_slot_test(){
 auto*page=fake::make(fake::screen);auto*button=fake::make(page);auto*stock=fake::make(button);
 button->w=126;button->h=57;
 const auto slot_source=[](int slot,bool present){
  Json source={{"id","ace0:"+std::to_string(slot)},{"kind","ace"},{"unit","ace0"},{"slot",slot}};
  if(present)source["identity"]={{"color","#008060"}};else source["present"]=false;
  return source;
 };
 Json data={{"fresh",true},{"owner","openace"},{"units",Json::array({{{"id","ace0"},{"connected",true}}})},
  {"sources",Json::array({slot_source(0,true),slot_source(1,false),slot_source(2,false),slot_source(3,true)})},
  {"heads",Json::array()}};
 HomeMini mini;mini.update(data,page,stock);
 fake::Node*outline=nullptr;
 for(auto*child:button->children)if(child!=stock&&!(child->flags&1)&&child->children.size()==4)outline=child;
 assert(outline);
 const auto mark=[&](int slot)->fake::Node*{
  for(auto*child:outline->children[slot]->children)if(child->kind=="line"&&child->live&&!(child->flags&1))return child;
  return nullptr;
 };
 // One unit in a 126x57 button: 26x36 slots, so the stroke runs (0,33)-(23,0).
 for(int slot:{1,2}){
  auto*indicator=outline->children[slot];auto*line=mark(slot);
  assert(indicator->w==26&&indicator->h==36&&line&&line->parent==indicator);
  assert(line->line_color==0xffaaaaaaU&&line->line_point_count==2);
  assert((line->points==std::vector<std::pair<int,int>>{{0,indicator->h-3},{indicator->w-3,0}}));
  assert((line->points==std::vector<std::pair<int,int>>{{0,33},{23,0}}));
  assert(!(line->flags&2));
 }
 assert(!mark(0)&&!mark(3));
 // Slot 2 is filled and slot 4 empties: the strokes follow.
 data["sources"][1]=slot_source(1,true);data["sources"][3]=slot_source(3,false);
 mini.update(data,page,stock);
 assert(!mark(0)&&!mark(1)&&mark(2)&&mark(3));
 assert((mark(3)->points==std::vector<std::pair<int,int>>{{0,33},{23,0}})&&mark(3)->line_color==0xffaaaaaaU);
 data["sources"][2]=slot_source(2,true);data["sources"][3]=slot_source(3,true);
 mini.update(data,page,stock);
 for(int slot=0;slot<4;++slot)assert(!mark(slot));
 mini.clear();fake::del(page);
}
// Nodes created since a baseline that are live and not hidden by any ancestor.
struct CoverageShown {
 std::size_t baseline=fake::nodes.size();
 std::vector<fake::Node*>operator()(const std::string&text)const{
  std::vector<fake::Node*>out;
  for(auto i=baseline;i<fake::nodes.size();++i){const auto&n=fake::nodes[i];if(!n->live||n->text!=text||(n->flags&1))continue;
   bool visible=true;for(auto*p=n->parent;p;p=p->parent)if(p->flags&1)visible=false;
   if(visible)out.push_back(n.get());
  }
  return out;
 }
};
// CLOSE during a live print preparation leaves VIEW PROGRESS at the top of the
// tab pane; pressing it reopens the same preparation.
static void view_progress_test(){
 CoverageShown shown;
 StockPrintPreparation preparation;unsigned stops=0;preparation.stop=[&]{++stops;};
 Json data={{"owner","standalone"},{"fresh",true},{"print_preparation",{{"active",true},{"id","job-view"},{"phase","homing"},
  {"steps",Json::array({{{"phase","homing"},{"label","Home printer"}},{{"phase","bed"},{"label","Heat bed"}}})}}}};
 const auto steps_shown=[&]{return shown("1. Prepare printer").size()==1&&shown("2. Bed temperature").size()==1;};
 preparation.navigation("main_page");preparation.update(data);
 assert(shown("Preparing print").size()==1&&steps_shown()&&shown("VIEW PROGRESS").empty());
 fake::send(shown("CLOSE")[0]->parent,7);
 preparation.update(data);
 assert(shown("Preparing print").empty()&&shown("STOP").empty()&&stops==0&&preparation.owns());
 assert(shown("VIEW PROGRESS").size()==1);
 auto*button=shown("VIEW PROGRESS")[0]->parent;
 // Tab pane at (90,110): the button sits 150 px in, on its top edge.
 assert(button->parent==fake::screen&&button->x==90+150&&button->y==110&&button->w==180&&button->h==40);
 // One line inside the button: the caption box spans the button less 12 px
 // and is one Bold 20 line tall.
 {auto*caption=shown("VIEW PROGRESS")[0];
  assert(caption->font_address==MyriadPro_Bold_20&&caption->w==180-12&&caption->h==MyriadPro_Bold_20_line_height);
  assert(caption->x>=0&&caption->x+caption->w<=button->w&&caption->y>=0&&caption->y+caption->h<=button->h);}
 preparation.update(data);
 assert(shown("VIEW PROGRESS").size()==1&&shown("VIEW PROGRESS")[0]->parent==button);
 fake::send(button,7);
 preparation.update(data);
 assert(!button->live&&shown("VIEW PROGRESS").empty());
 assert(shown("Preparing print").size()==1&&steps_shown()&&shown("STOP").size()==1&&stops==0);
 // Closed again, then the preparation ends: no button and no panel.
 fake::send(shown("CLOSE")[0]->parent,7);preparation.update(data);
 button=shown("VIEW PROGRESS")[0]->parent;
 data["print_preparation"]["active"]=false;preparation.update(data);
 assert(!button->live&&shown("VIEW PROGRESS").empty()&&shown("Preparing print").empty()&&!preparation.owns());
 // On the stock card the button is the card's child at (150,0).
 auto*card=fake::make(fake::screen);card->w=696;card->h=360;fake::make(card);
 data["print_preparation"]["id"]="job-card";data["print_preparation"]["active"]=true;
 preparation.update(data,card);fake::send(shown("CLOSE")[0]->parent,7);preparation.update(data,card);
 button=shown("VIEW PROGRESS")[0]->parent;
 assert(button->parent==card&&button->x==150&&button->y==0&&button->w==180&&button->h==40);
 fake::send(button,7);preparation.update(data,card);
 assert(!button->live&&shown("Preparing print").size()==1&&steps_shown());
 preparation.close();fake::del(card);
}
// During openACE's replay of the start macro on Resume, print preparation
// takes over the stock "Resuming print..." popup, and a second Resume tap
// sends nothing.
static void resume_replay_popup_test(Port&port){
 CoverageShown shown;
 auto*popup=fake::make(fake::top);popup->w=770;popup->h=380;
 auto*row=fake::make(popup);row->w=700;row->h=140;
 auto*label=static_cast<fake::Node*>(fake::make_label(row));label->text="Resuming print...";
 Http wire;wmp_openace::UiChannel channel;Runtime runtime(wire,port,channel);
 std::vector<std::string>sent;
 runtime.set_calibration_sender([&](const std::string&command){sent.push_back(command);return true;});
 runtime.print_preparation_navigation("main_page");
 Json data={{"fresh",true},{"owner","openace"},{"session","ace-1"},{"job",{{"id","part.gcode"},{"state","paused"}}}};
 RuntimeReceiptTest::publish(runtime,data);runtime.gui_step();
 assert(runtime.send_resume()&&(sent==std::vector<std::string>{"RESUME"}));
 // openACE replays START_PRINT: preparation is active again, marked as the replay.
 data["openace_resuming"]="printer";
 data["print_preparation"]={{"active",true},{"id","job-replay"},{"phase","homing"},{"resume_replay",true},
  {"steps",Json::array({{{"phase","homing"},{"label","Home printer"}},{{"phase","bed"},{"label","Heat bed"}}})}};
 RuntimeReceiptTest::publish(runtime,data);runtime.gui_step();
 assert(shown("Preparing print").size()==1&&shown("1. Prepare printer").size()==1);
 assert(shown("Resuming paused print").empty());
 // The preparation shell is a child of the stock popup and hides its content.
 // Title -> progress panel -> preparation shell.
 auto*shell=shown("Preparing print")[0]->parent->parent;
 assert(shell->parent==popup&&(row->flags&1)&&label->live);
 assert(!runtime.send_resume()&&sent.size()==1);
 // After the 3 s request window the replay status alone still holds Resume.
 const auto started=port.now;port.now+=3100;
 RuntimeReceiptTest::publish(runtime,data);runtime.gui_step();
 assert(!runtime.send_resume()&&sent.size()==1&&shown("Preparing print").size()==1);
 assert(shown("Preparing print")[0]->parent->parent==shell);
 port.now=started;
 // Without the replay flag preparation leaves the popup and restores its
 // content; with no stock card here it opens on the tab pane.
 data["print_preparation"].erase("resume_replay");
 RuntimeReceiptTest::publish(runtime,data);runtime.gui_step();
 assert(shown("Preparing print").size()==1&&shown("Preparing print")[0]->parent->parent->parent==fake::screen);
 assert(!(row->flags&1));
 runtime.print_preparation_navigation("setting_page");
 fake::del(popup);
}
// The bed step's heading follows the measured bed against its target, and a
// brief stale status keeps the panel with STOP available only when a stop
// can be sent without fresh status.
static void preparation_bed_heading_and_stale_test(){
 const auto bed=[](double actual,double target){
  Json data={{"print_preparation",{{"active",true},{"id","job-bed"},{"phase","bed"},
   {"steps",Json::array({{{"phase","homing"},{"label","Home printer"}},{{"phase","bed"},{"label","Heat bed"}}})},
   {"temperatures",{{"bed",{{"actual",actual},{"target",target}}}}}}}};
  return data;
 };
 const auto heading=[&](double actual,double target){return print_preparation_view(bed(actual,target)).value("heading","");};
 assert(heading(70,60)=="Cooling bed"&&heading(62.5,60)=="Cooling bed");
 assert(heading(62,60)=="Bed temperature"&&heading(59,60)=="Bed temperature"&&heading(60,60)=="Bed temperature");
 assert(heading(58.5,60)=="Heating bed"&&heading(25,60)=="Heating bed");
 // No target: the step label stays.
 assert(heading(70,0)=="Heat bed");
 {auto chamber=bed(70,60);chamber["print_preparation"]["phase"]="chamber";
  chamber["print_preparation"]["steps"].push_back({{"phase","chamber"},{"label","Heat chamber"}});
  assert(print_preparation_view(chamber).value("heading","")=="Heat chamber");}

 CoverageShown shown;
 StockPrintPreparation preparation;unsigned stops=0;bool stop_available=false;
 preparation.stop=[&]{++stops;};
 preparation.stop_without_fresh_status=[&]{return stop_available;};
 auto data=bed(70,60);data["owner"]="standalone";data["fresh"]=true;
 preparation.navigation("main_page");preparation.update(data);
 auto*title=shown("Preparing print")[0];
 assert(shown("Cooling bed").size()==1&&shown("Heating bed").empty());
 data["print_preparation"]["temperatures"]["bed"]["actual"]=30;preparation.update(data);
 assert(shown("Heating bed").size()==1&&shown("Cooling bed").empty());
 auto*stop=shown("STOP")[0]->parent;assert(!(stop->state&128));
 // Stale within the display grace: same panel, STOP disabled and inert.
 auto stale=data;stale["fresh"]=false;stale["display_fresh"]=true;
 preparation.update(stale);
 assert(title->live&&shown("Preparing print").size()==1&&shown("Preparing print")[0]==title);
 stop=shown("STOP")[0]->parent;assert(stop->state&128);
 fake::send(stop,7);assert(stops==0&&title->live);
 // A stop path that does not need fresh status keeps STOP enabled.
 stop_available=true;preparation.update(stale);
 stop=shown("STOP")[0]->parent;assert(!(stop->state&128));
 stop_available=false;preparation.update(stale);
 assert(shown("STOP")[0]->parent->state&128);
 // Fresh again: STOP enabled.
 preparation.update(data);
 assert(shown("Preparing print")[0]==title&&!(shown("STOP")[0]->parent->state&128));
 // Beyond the grace the panel closes, and fresh status opens it again.
 stale["display_fresh"]=false;preparation.update(stale);
 assert(!title->live&&shown("Preparing print").empty()&&shown("STOP").empty()&&stops==0);
 preparation.update(data);
 assert(shown("Preparing print").size()==1&&!(shown("STOP")[0]->parent->state&128));
 // A stale status for another preparation does not keep this one.
 title=shown("Preparing print")[0];
 auto other=stale;other["display_fresh"]=true;other["print_preparation"]["id"]="job-other";
 preparation.update(other);
 assert(!title->live&&shown("Preparing print").empty());
 preparation.close();
}
// The completion popup's thumbnail is loaded only while the print file still
// has the revision recorded for the completed print.
static void completed_thumbnail_revision_test(Port&port){
 char dir[]="/tmp/wmp-completed-XXXXXX";assert(::mkdtemp(dir));
 const std::string root=dir,file="part.gcode",gcode=root+"/"+file,thumbs=root+"/.thumbs",png=thumbs+"/part-32x32.png";
 assert(::mkdir(thumbs.c_str(),0700)==0);
 {std::ofstream out(png,std::ios::binary);
  const unsigned char bytes[33]={137,80,78,71,13,10,26,10,0,0,0,13,'I','H','D','R',0,0,0,32,0,0,0,32,8,6,0,0,0,0,0,0,0};
  out.write(reinterpret_cast<const char*>(bytes),sizeof(bytes));}
 const auto write_gcode=[&](const std::string&body,long seconds){
  {std::ofstream out(gcode,std::ios::binary|std::ios::trunc);out<<body;}
  const struct timespec times[2]={{seconds,0},{seconds,0}};assert(::utimensat(AT_FDCWD,gcode.c_str(),times,0)==0);
  return Json{{"filename",file},{"size",body.size()},{"modified",double(seconds)},
   {"thumbnails",Json::array({{{"relative_path",".thumbs/part-32x32.png"},{"width",32},{"height",32}}})}};
 };
 struct Files : wmp_openace::HttpPort {
  std::string root;Json metadata;std::atomic<unsigned>roots{0};
  std::string get(const std::string&path)override{
   if(path==metadata_query("part.gcode"))return Json{{"result",metadata}}.dump();
   if(path=="/server/files/roots"){++roots;return Json{{"result",Json::array({{{"name","gcodes"},{"path",root}}})}}.dump();}
   throw std::runtime_error("Unexpected query: "+path);
  }
  std::string post(const std::string&,const std::string&)override{return "{\"result\":\"ok\"}";}
 } files;
 files.root=root;files.metadata=write_gcode("G28\nG1 X10\n",1700000000);
 const auto revision=validated_print_file_revision(root,file,files.metadata);
 assert(revision.is_array()&&revision.size()==5&&completed_file_matches(root,file,files.metadata,revision));
 Http wire;
 // A refused load stores nothing: one runtime per request, its preview
 // worker joined after the job has read the file roots.
 const auto refused=[&](const Json&recorded){
  wmp_openace::UiChannel channel;Runtime runtime(wire,port,channel);runtime.enable_background(wire,files,wire);
  const unsigned before=files.roots;
  assert(runtime.request_completed_thumbnail(file,7,recorded));
  assert(test_wait([&]{return files.roots!=before;},[]{std::this_thread::sleep_for(std::chrono::milliseconds(2));}));
  RuntimeReceiptTest::finish_preview(runtime);
  return runtime.completed_thumbnail(7).is_null();
 };
 {
  // Same file: the thumbnail is available for this popup generation only.
  wmp_openace::UiChannel channel;Runtime runtime(wire,port,channel);runtime.enable_background(wire,files,wire);
  assert(runtime.request_completed_thumbnail(file,1,revision));
  assert(test_wait([&]{return runtime.completed_thumbnail(1).is_object();},[]{std::this_thread::sleep_for(std::chrono::milliseconds(2));}));
  const auto thumbnail=runtime.completed_thumbnail(1);
  assert(thumbnail.value("width",0)==32&&thumbnail.value("height",0)==32&&::access(thumbnail.value("path","").c_str(),R_OK)==0);
  assert(runtime.completed_thumbnail(2).is_null());
 }
 // An invalid recorded revision is never loaded.
 assert(refused(Json::array({1,2,3}))&&refused(Json()));
 // The file was replaced after the print: no thumbnail.
 files.metadata=write_gcode("G28\nG1 X20 Y20\n",1700000100);
 const auto current=validated_print_file_revision(root,file,files.metadata);
 assert(current.is_array()&&current!=revision&&!completed_file_matches(root,file,files.metadata,revision));
 assert(refused(revision));
 assert(!refused(current)); // the replacement's own revision loads
 // Metadata that does not describe the file on disk: no thumbnail.
 files.metadata["size"]=files.metadata.at("size").get<int>()+1;
 assert(refused(current));
 ::unlink(png.c_str());::rmdir(thumbs.c_str());::unlink(gcode.c_str());::rmdir(dir);
}
static void coverage_tests(char**,Port&port){
 home_mini_empty_slot_test();
 view_progress_test();
 resume_replay_popup_test(port);
 preparation_bed_heading_and_stale_test();
 completed_thumbnail_revision_test(port);
}
