// SPDX-License-Identifier: GPL-3.0-or-later
// Bed tramming: the Maintenance list row, START with it selected, HEAT and
// the cleaning stage, MEASURE and STOP transport, results, and CONTINUE
// sending the held stock START.
static void tramming_tests(Json&data){
  struct BedWire:Http{std::atomic<unsigned>calls{0};std::string script;
   std::string post(const std::string&path,const std::string&body)override{
    assert(path=="/printer/gcode/script");script=Json::parse(body).at("script");++calls;
    return "{\"result\":\"ok\"}";
   }
  } command;
  struct BedStop:Http{std::atomic<unsigned>calls{0};Json sent;
   std::string post(const std::string&path,const std::string&body)override{
    assert(path=="/printer/wmp/calibration/cancel");sent=Json::parse(body);++calls;
    return R"({"result":{"state":"requested"}})";
   }
  } cancel;
  Http wire,preview,off;Port clock;wmp_openace::UiChannel channel;Runtime bed(wire,clock,channel);
  bed.enable_background(command,preview,off);bed.enable_calibration_cancel(cancel);
  const std::string session(32,'a');
  auto ready=data;
  ready.update(Json{{"fresh",true},{"owner","standalone"},{"job",{{"state","idle"}}},
                    {"bed_level",{{"protocol",1},{"result",Json::object()}}},
                    {"calibration_session",session},{"calibration_attempt_protocol",1},{"calibration_cancel_protocol",2}});
  for(auto key:{"filament_operation","toolhead_operation","operation"})ready.erase(key);
  RuntimeReceiptTest::adoption_status(bed,ready,Json::object(),clock.now);
  // Stock Maintenance list: row 0, its separator, row 1.
  auto*container=fake::make(fake::screen);auto*list=fake::make(container);list->w=693;list->h=314;
  auto*row0=fake::make(list);row0->w=693;row0->h=74;auto*separator=fake::make(list);separator->x=21;separator->y=75;separator->w=650;separator->h=1;
  auto*row1=fake::make(list);row1->y=75;row1->w=693;row1->h=74;
  fake::vendor_rows[0]=row0;fake::vendor_rows[1]=row1;
  auto*start=fake::make(container);
  static int start_clicks=0;start_clicks=0;
  fake::bind(start,+[](void*){++start_clicks;},7,nullptr);
  bed.install_tramming_row();bed.install_tramming_row(); // A page is set up once.
  auto find=[](fake::Node*where,const std::string&value)->fake::Node*{
   for(const auto&node:fake::nodes)if(node->live&&node->text==value)
    for(auto*p=node->parent;p;p=p->parent)if(p==where)return node.get();
   return nullptr;
  };
  // Bed Tramming is the first row; the stock rows and separator move down one row.
  auto*tramming=find(list,"Bed Tramming");
  assert(tramming&&find(list,"Even out the bed screws before other calibrations."));
  auto*tram_row=tramming->parent;
  assert(tram_row->x==0&&tram_row->y==0&&tram_row->w==693&&tram_row->h==74&&tram_row->parent==list);
  assert(row0->y==75&&row1->y==150&&separator->y==150&&separator->x==21);
  {int rows=0;for(auto*c:list->children)if(c->live&&c->y==75&&c->w==650&&c->h==1)++rows;assert(rows==1);}
  assert(tramming->x==75&&tramming->y==8&&tramming->font_address==MyriadPro_Regular_22);
  fake::Node*icon=nullptr;for(auto*c:tram_row->children)if(c->kind=="image")icon=c;
  assert(icon&&icon->x==36&&icon->y==12&&icon->image==StockTrammingRow::cleared_image());
  // Not selected: START is the stock START.
  assert(!bed.offer_tramming(start));
  fake::send(tram_row,7);assert(icon->image==StockTrammingRow::selected_image());
  fake::send(tram_row,7);assert(icon->image==StockTrammingRow::cleared_image()&&!bed.offer_tramming(start));
  fake::send(tram_row,7);
  // Selected with nothing else: tramming opens with its cleaning step.
  assert(bed.offer_tramming(start));
  auto*panel=fake::sys->children.back();
  assert(find(panel,"MEASURE")&&find(panel,"HEAT")&&find(panel,"CLOSE")&&command.calls==0);
  assert(find(panel,"Tap HEAT and scrub the hot nozzle with a brass brush. If it is already clean, clear the plate and tap MEASURE."));
  auto*measure=find(panel,"MEASURE")->parent;const int measure_x=measure->x;
  fake::send(measure,7);
  test_wait([&]{return command.calls!=0;});
  // A doubled tap on MEASURE must not land on STOP.
  assert(find(panel,"STOP")&&find(panel,"STOP")->parent->x!=measure_x);
  for(const auto*child:find(panel,"STOP")->parent->parent->children)
   if(child->live&&child->x==measure_x)assert(child->flags&wmp_ui::native::lv::flag_hidden);
  assert(command.calls==1&&bed.stock_calibration_reserved());
  const auto request=RuntimeReceiptTest::calibration_request(bed);
  assert(command.script=="_WMP_BED_LEVEL SESSION="+session+" REQUEST="+request+" SEQUENCE=0");
  ready["bed_level"]["result"]={{"session",session},{"request",request},{"state","measuring"},{"point",2}};
  RuntimeReceiptTest::adoption_status(bed,ready,Json::object(),clock.now);bed.update_bed_level(ready);
  assert(find(panel,"Measuring screw 2 of 4")&&find(panel,"STOP"));
  fake::send(find(panel,"STOP")->parent,7);
  test_wait([&]{return cancel.calls!=0;});
  assert(cancel.calls==1&&cancel.sent==Json({{"request",request}}));
  auto foreign=ready;foreign["bed_level"]["result"].update(Json{{"request",std::string(32,'f')},{"state","stopped"}});
  bed.update_bed_level(foreign);assert(bed.stock_calibration_reserved());
  ready["bed_level"]["result"]["state"]="stopped";
  test_wait([&]{return !bed.stock_calibration_reserved();},[&]{bed.update_bed_level(ready);std::this_thread::yield();});
  assert(!bed.stock_calibration_reserved()&&find(panel,"CLOSE")&&find(panel,"MEASURE"));
  fake::send(find(panel,"CLOSE")->parent,7);assert(!panel->live&&start_clicks==0);
  // With Bed Leveling selected too: HEAT runs the cleaning stage, then
  // CONTINUE sends the held START once and clears the row.
  fake::vendor_selected[0]=1;
  // Until Klipper confirms the stopped run's cleanup, START is the stock
  // START, whose admission gives the refusal.
  assert(!bed.offer_tramming(start));
  ready["calibration_attempt"]={{"request",request},{"session",session},{"cancel_requested",true},{"cancel_cleanup",{{"state","complete"}}}};
  RuntimeReceiptTest::adoption_status(bed,ready,Json::object(),clock.now);
  assert(bed.offer_tramming(start));panel=fake::sys->children.back();
  assert(find(panel,"CONTINUE")&&!find(panel,"CLOSE"));
  fake::send(find(panel,"HEAT")->parent,7);
  test_wait([&]{return command.calls==2;});
  const auto clean_request=RuntimeReceiptTest::calibration_request(bed);
  assert(command.script=="_WMP_BED_LEVEL SESSION="+session+" REQUEST="+clean_request+" SEQUENCE=0 STAGE=clean");
  auto gone=[&](const char*text){auto*n=find(panel,text);return !n||(n->parent->flags&1);};
  assert(find(panel,"STOP")&&gone("HEAT")&&gone("MEASURE"));
  ready["bed_level"]["result"]={{"session",session},{"request",clean_request},{"state","heating"},{"head",2}};
  RuntimeReceiptTest::adoption_status(bed,ready,Json::object(),clock.now);bed.update_bed_level(ready);
  assert(find(panel,"Heating Head 3 at the front for cleaning"));
  ready["bed_level"]["result"]["state"]="cleaning";
  test_wait([&]{return !bed.stock_calibration_reserved();},[&]{bed.update_bed_level(ready);std::this_thread::yield();});
  assert(find(panel,"Scrub the Head 3 nozzle with a brass brush, clear the plate, then tap MEASURE."));
  assert(!gone("MEASURE")&&gone("HEAT")&&!gone("CONTINUE"));
  ready["bed_level"]["result"]["state"]="cooled";bed.update_bed_level(ready);
  assert(find(panel,"Head 3 cooled after 10 minutes. Tap HEAT to heat it again, or MEASURE.")&&!gone("HEAT"));
  fake::send(find(panel,"CONTINUE")->parent,7);
  assert(panel->live&&start_clicks==0); // Sent from the GUI tick, not inside the click.
  bed.update_bed_level(ready);
  assert(!panel->live&&start_clicks==1&&icon->image==StockTrammingRow::cleared_image());
  assert(!bed.offer_tramming(start));
  fake::vendor_selected[0]=0;
  fake::del(container);for(auto&row:fake::vendor_rows)row=nullptr;
  StockBedLevel results;
  assert(results.create(fake::sys));
  panel=fake::sys->children.back();
  const auto rows=Json::array({
   {{"corner",0},{"reference",true},{"repeatability",0.012}},
   {{"corner",1},{"turns","00:00"},{"repeatability",0.0}},
   {{"corner",2},{"direction","CW"},{"turns","00:15"},{"repeatability",0.031}},
   {{"corner",3},{"direction","CCW"},{"turns","00:08"}}
  });
  // A corner reads as name, result and spread lines; its arrow is CW, CCW or "".
  auto corner=[&](fake::Node*name,bool arrow=false)->std::string{
   if(!name)return "<missing>";
   const auto&c=name->parent->children;std::size_t i=0;while(i<c.size()&&c[i]!=name)++i;
   if(i+3>=c.size())return "<layout>";
   if(arrow){auto*img=c[i+3];if(img->flags&1)return "";
    return img->source==&bed_screw_arrow_clockwise?"CW":img->source==&bed_screw_arrow_counter?"CCW":"?";}
   std::string text=name->text;for(std::size_t k=1;k<=2;++k)if(!c[i+k]->text.empty())text+="\n"+c[i+k]->text;
   return text;
  };
  auto at=[&](const char*name,bool arrow=false){return corner(find(panel,name),arrow);};
  results.update({{"state","complete"},{"fresh",true},{"rows",rows}});
  assert(at("Front right")=="Front right\nReference\nProbe spread 0.012 mm"&&at("Front right",true).empty());
  assert(at("Front left")=="Front left\nNo adjustment\nProbe spread 0.000 mm"&&at("Front left",true).empty());
  assert(at("Rear left")=="Rear left\n1/4 turn (90\xc2\xb0)\nProbe spread 0.031 mm"&&at("Rear left",true)=="CW");
  assert(at("Rear right")=="Rear right\n1/8 turn (48\xc2\xb0)"&&at("Rear right",true)=="CCW");
  results.update({{"state","complete"},{"fresh",false},{"rows",rows}});
  assert(at("Front right")=="Front right"&&at("Rear left",true).empty());
  // An unsteady screw is marked; the other screws keep their results.
  auto partial=rows;partial[1]=Json{{"corner",1},{"failed",true},{"reference",false},{"repeatability",0.10}};
  results.update({{"state","complete"},{"fresh",true},{"rows",partial},{"lowered",true}});
  assert(at("Front left")=="Front left\nInconsistent readings\nProbe spread 0.100 mm"&&at("Front left",true).empty());
  assert(at("Rear left",true)=="CW"&&at("Front right")=="Front right\nReference\nProbe spread 0.012 mm");
  assert(find(panel,"Front left: no steady reading. Clean the nozzle and measure again. The bed is lowered so the other screws can be turned."));
  results.update({{"state","failed"},{"fresh",true},{"unstable",Json::array({
   {{"corner",1},{"repeatability",0.10}}
  })}});
  assert(at("Front left")=="Front left\nInconsistent readings\nProbe spread 0.100 mm");
  assert(at("Rear left")=="Rear left"&&at("Rear left",true).empty());
  results.dismiss();
}
