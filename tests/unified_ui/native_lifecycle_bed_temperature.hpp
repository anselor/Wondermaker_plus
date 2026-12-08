// SPDX-License-Identifier: GPL-3.0-or-later
// Maintenance Bed Leveling bed temperature (stock_bed_temperature.hpp): the
// stepper in the stock Bed Leveling row and the G29 BED= it sends.
namespace {
// Stand-in for the stock auto_check_prepare_page in its tab pane: the list
// (693x314 at y 41) with row 0 (Bed Leveling) and row 1, and row 0's icon,
// title and second line at their stock positions (16 px second line
// measured at 307 px).
struct MaintenanceRows {
 fake::Node*panel,*list,*rows[2],*icon,*title,*detail;
 explicit MaintenanceRows(fake::Node*page){
  panel=fake::make(page);panel->x=90;panel->y=110;panel->w=695;panel->h=357;
  list=fake::make(panel);list->x=1;list->y=41;list->w=693;list->h=314;
  for(int i=0;i<2;++i){rows[i]=fake::make(list);rows[i]->x=0;rows[i]->y=75*i;rows[i]->w=693;rows[i]->h=74;}
  icon=fake::make(rows[0]);icon->x=36;icon->y=12;icon->w=20;icon->h=20;
  title=static_cast<fake::Node*>(fake::make_label(rows[0]));title->text="Bed Leveling";title->x=75;title->y=8;title->w=128;title->h=28;
  detail=static_cast<fake::Node*>(fake::make_label(rows[0]));detail->text="Keep the bed flat to improve print quality.";
  detail->x=75;detail->y=42;detail->w=307;detail->h=20;
  for(int i=0;i<6;++i)fake::vendor_rows[i]=i<2?rows[i]:nullptr;
 }
 ~MaintenanceRows(){for(auto&row:fake::vendor_rows)row=nullptr;}
};
struct Rect{int x,y,w,h;};
Rect screen_rect(const fake::Node*n){Rect r{n->x,n->y,n->w,n->h};for(auto*p=n->parent;p&&p!=fake::screen;p=p->parent){r.x+=p->x;r.y+=p->y;}return r;}
bool overlaps(const Rect&a,const Rect&b){return a.x<b.x+b.w&&b.x<a.x+a.w&&a.y<b.y+b.h&&b.y<a.y+a.h;}
fake::Node*row_control(fake::Node*row,const std::string&text){
 for(auto*c:row->children){if(c->text==text)return c;for(auto*l:c->children)if(l->text==text)return c;}
 return nullptr;
}
bool shown(const fake::Node*n){return n&&n->live&&!(n->flags&1);}
const std::string degrees(int value){return std::to_string(value)+" \xc2\xb0""C";}
}
void bed_temperature_tests(const Json&data){
 // The stock row tap toggles the selection and reaches the Maintenance hook.
 auto toggle_row=[](fake::Node*row){fake::bind(row,&wmp_openace::unified_maintenance_event,7,reinterpret_cast<void*>(1));};
 auto toggle=+[](void*){fake::vendor_selected[0]^=1;};
 // Klipper does not publish bed_temperature_max: the field never shows, with
 // or without Bed Leveling selected, and START sends the bare G29.
 {
  ScrubRun t(data,1,{{0,0,0,0}},1);MaintenanceRows stock(t.page);
  assert(!t.ready.contains("bed_temperature_max"));
  wmp_openace::unified_page_to("auto_check_prepare_page");
  assert(!shown(row_control(stock.rows[0],"Bed temperature")));
  const auto stock_event=wmp_openace::original_maintenance_event.exchange(toggle);toggle_row(stock.rows[0]);
  fake::send(stock.rows[0],7);assert(fake::vendor_selected[0]==1);
  for(const char*text:{"Bed temperature","-","+"})assert(!shown(row_control(stock.rows[0],text)));
  assert(!shown(row_control(stock.rows[0],degrees(55))));
  for(auto value:{Json(),Json("115")}){t.ready["bed_temperature_max"]=value;t.status();
   fake::send(stock.rows[0],7);fake::send(stock.rows[0],7);assert(fake::vendor_selected[0]==1&&!shown(row_control(stock.rows[0],"Bed temperature")));}
  t.ready.erase("bed_temperature_max");t.status();
  assert(stock.rows[1]->children.empty());
  wmp_openace::original_maintenance_event.store(stock_event);
  fake::send(t.start,7);assert(ScrubRun::delegated()==1&&t.r.stock_calibration_reserved());
  t.r.run_stock_calibration_worker([&]{wmp_openace::forward_stock_command(bed_level_send,"G29");wmp_openace::forward_stock_command(0x4b7a1c,"M400");});
  assert((ScrubRun::sent()==std::vector<std::string>{ScrubRun::wrapped("G29",0,t.request()),ScrubRun::wrapped("M400",1,t.request())}));
 }
 // Published limit 100: selecting Bed Leveling shows "Bed temperature" with
 // 55 °C; - and + move by 5 °C and stop at 40 and 100; START sends exactly
 // G29 BED=<value> through the calibration wrapper.
 {
  ScrubRun t(data,1,{{0,0,0,0}},1);t.ready["bed_temperature_max"]=100;t.status();MaintenanceRows stock(t.page);
  wmp_openace::unified_page_to("auto_check_prepare_page");
  auto*caption=row_control(stock.rows[0],"Bed temperature");
  assert(caption&&!shown(caption)&&!shown(row_control(stock.rows[0],degrees(55))));
  const auto stock_event=wmp_openace::original_maintenance_event.exchange(toggle);toggle_row(stock.rows[0]);
  fake::send(stock.rows[0],7);assert(fake::vendor_selected[0]==1);
  auto*value=row_control(stock.rows[0],degrees(55));
  auto*down=row_control(stock.rows[0],"-");auto*up=row_control(stock.rows[0],"+");
  assert(shown(caption)&&shown(value)&&shown(down)&&shown(up));
  assert(value->font_address==MyriadPro_Regular_22&&caption->font_address==MyriadPro_Regular_16);
  // Geometry: finger-sized buttons inside row 0 and the tab pane, clear of
  // the stock icon, title and second line, and of each other.
  const auto pane=surface::tab_pane(fake::screen);
  const Rect pane_rect{pane.x,pane.y,pane.w,pane.h};
  for(auto*n:{down,up})assert(n->w>=lv::theme::min_touch&&n->h>=lv::theme::min_touch);
  std::vector<fake::Node*> ours{caption,value,down,up};
  for(std::size_t i=0;i<ours.size();++i){
   auto*n=ours[i];assert(n->parent==stock.rows[0]);
   assert(n->x>=0&&n->y>=0&&n->x+n->w<=stock.rows[0]->w&&n->y+n->h<=stock.rows[0]->h);
   const auto r=screen_rect(n);
   assert(r.x>=pane_rect.x&&r.y>=pane_rect.y&&r.x+r.w<=pane_rect.x+pane_rect.w&&r.y+r.h<=pane_rect.y+pane_rect.h);
   for(auto*s:{stock.icon,stock.title,stock.detail})assert(!overlaps(r,screen_rect(s)));
   for(std::size_t j=i+1;j<ours.size();++j)assert(!overlaps(r,screen_rect(ours[j])));
  }
  // Taps on the caption or value do not reach the row toggle.
  assert(caption->flags&2&&value->flags&2);
  fake::send(up,7);assert(value->text==degrees(60));
  fake::send(down,7);fake::send(down,7);assert(value->text==degrees(50));
  for(int i=0;i<5;++i)fake::send(down,7);
  assert(value->text==degrees(40)&&(down->state&128)&&!(up->state&128));
  for(int i=0;i<20;++i)fake::send(up,7);
  assert(value->text==degrees(100)&&(up->state&128)&&!(down->state&128));
  for(int i=0;i<8;++i)fake::send(down,7);
  assert(value->text==degrees(60));
  // Deselected: hidden, and its buttons ignore taps.
  fake::send(stock.rows[0],7);assert(fake::vendor_selected[0]==0&&!shown(value)&&!shown(up));
  fake::send(up,7);assert(value->text==degrees(60));
  fake::send(stock.rows[0],7);assert(shown(value));
  wmp_openace::original_maintenance_event.store(stock_event);
  fake::send(t.start,7);assert(ScrubRun::delegated()==1&&t.r.stock_calibration_reserved());
  t.r.run_stock_calibration_worker([&]{wmp_openace::forward_stock_command(bed_level_send,"G29");});
  assert((ScrubRun::sent()==std::vector<std::string>{ScrubRun::wrapped("G29 BED=60",0,t.request())}));
  // The value stays for this touchscreen session: a new page shows 60.
  fake::del(stock.panel);MaintenanceRows again(t.page);
  wmp_openace::unified_page_to("auto_check_prepare_page");
  assert(shown(row_control(again.rows[0],degrees(60))));
 }
 // The gate is read again at START: a limit that goes away after the page
 // opened gives a bare G29; back again, START sends the prefilled value. A
 // run not started from Maintenance START (the setup guide's admission)
 // sends the worker's G29 unchanged.
 {
  ScrubRun t(data,1,{{1,0,0,0}},1);t.ready["bed_temperature_max"]=100;t.status();MaintenanceRows stock(t.page);
  wmp_openace::unified_page_to("auto_check_prepare_page");
  assert(shown(row_control(stock.rows[0],degrees(55))));
  assert(t.r.begin_stock_calibration());t.r.stock_calibration_enqueued();
  t.r.run_stock_calibration_worker([&]{wmp_openace::forward_stock_command(bed_level_send,"G29");});
  const auto guide=t.request();
  t.ready.erase("bed_temperature_max");t.status();
  fake::send(t.start,7);assert(t.r.stock_calibration_reserved()&&t.request()!=guide);
  t.r.run_stock_calibration_worker([&]{wmp_openace::forward_stock_command(bed_level_send,"G29");});
  const auto withdrawn=t.request();
  t.ready["bed_temperature_max"]=100;t.status();
  fake::send(t.start,7);assert(t.r.stock_calibration_reserved()&&t.request()!=withdrawn);
  t.r.run_stock_calibration_worker([&]{wmp_openace::forward_stock_command(bed_level_send,"G29");});
  assert((ScrubRun::sent()==std::vector<std::string>{ScrubRun::wrapped("G29",0,guide),ScrubRun::wrapped("G29",0,withdrawn),
   ScrubRun::wrapped("G29 BED=55",0,t.request())}));
 }
 // Key path end to end: the subscription feed's wmp_screen
 // maintenance__bed_temperature_max becomes wmp_recovery.bed_temperature_max
 // (screen_maintenance_field, as in Runtime's status read), which project()
 // passes on as bed_temperature_max, the key the field reads.
 auto feed=[](const Json&screen){
  Json status={{"webhooks",{{"state","ready"}}},{"print_stats",{{"state","standby"},{"filename",""}}}};
  for(auto field=screen.begin();field!=screen.end();++field)assert(screen_maintenance_field(status,field.key(),field.value()));
  assert(!screen_maintenance_field(status,"case_light",Json::object()));
  return project(status,Json::object(),false,"session");
 };
 for(const bool published:{true,false}){
  const auto view=feed(published?Json{{"maintenance__bed_temperature_max",115},{"maintenance__homing",false}}
                                :Json{{"maintenance__homing",false}});
  assert(published?view.at("bed_temperature_max")==115:!view.contains("bed_temperature_max"));
  ScrubRun t(data,1,{{1,0,0,0}},1);
  if(view.contains("bed_temperature_max"))t.ready["bed_temperature_max"]=view.at("bed_temperature_max");
  t.status();MaintenanceRows stock(t.page);
  wmp_openace::unified_page_to("auto_check_prepare_page");
  auto*value=row_control(stock.rows[0],degrees(55));
  assert(shown(value)==published&&shown(row_control(stock.rows[0],"Bed temperature"))==published);
  if(published){auto*up=row_control(stock.rows[0],"+");for(int i=0;i<20;++i)fake::send(up,7);
   assert(value->text==degrees(115)&&(up->state&128));for(int i=0;i<12;++i)fake::send(row_control(stock.rows[0],"-"),7);}
  fake::send(t.start,7);assert(t.r.stock_calibration_reserved());
  t.r.run_stock_calibration_worker([&]{wmp_openace::forward_stock_command(bed_level_send,"G29");});
  assert((ScrubRun::sent()==std::vector<std::string>{ScrubRun::wrapped(published?"G29 BED=55":"G29",0,t.request())}));
 }
 // A START value is clamped into a limit lowered after the page opened.
 {
  StockBedTemperature field;fake::vendor_selected[0]=1;
  assert(field.start_value(Json{{"bed_temperature_max",100}})==55&&field.start_value(Json{{"bed_temperature_max",45}})==45);
  assert(field.start_value(Json::object())==0);
  fake::vendor_selected[0]=0;assert(field.start_value(Json{{"bed_temperature_max",100}})==0);
 }
 // The limit counts only as a number from 40 up.
 assert(StockBedTemperature::high(Json{{"bed_temperature_max",100}})==100&&StockBedTemperature::high(Json{{"bed_temperature_max",115.0}})==115);
 for(const auto&limit:{Json(),Json("120"),Json(20),Json(true)})assert(StockBedTemperature::high(Json{{"bed_temperature_max",limit}})==0);
 assert(StockBedTemperature::high(Json::object())==0);
}
// Maintenance shown again by the calibration result page's BACK. That BACK
// (StockCalibrationStatus -> Runtime::leave_stock_calibration) navigates
// through stock_, the vendor page_to, not through unified_page_to. The stock
// page manager deletes the page's children when it leaves it and the vendor
// setup builds new rows when it shows it again; navigate() models that.
void bed_temperature_after_result_back(const Json&data){
 struct CancelHttp:wmp_openace::HttpPort{
  std::atomic<unsigned>calls{0};
  std::string get(const std::string&)override{assert(false);return {};}
  std::string post(const std::string&path,const std::string&)override{
   assert(path=="/printer/wmp/calibration/cancel");calls.fetch_add(1);return R"({"result":{"state":"requested"}})";
  }
 } cancel;
 ScrubRun t(data,1,{{0,0,0,1}},1);t.r.enable_calibration_cancel(cancel);
 t.ready["bed_temperature_max"]=115;t.ready["calibration_cancel_protocol"]=2;t.ready["calibration_attempt"]=Json::object();t.status();
 std::unique_ptr<MaintenanceRows> stock(new MaintenanceRows(t.page));
 const auto stock_event=wmp_openace::original_maintenance_event.exchange(+[](void*){fake::vendor_selected[0]^=1;});
 auto rebuild=[&]{fake::del(stock->panel);stock.reset();stock.reset(new MaintenanceRows(t.page));
  fake::bind(stock->rows[0],&wmp_openace::unified_maintenance_event,7,reinterpret_cast<void*>(1));fake::vendor_selected[0]=0;};
 std::vector<std::string> navigated;
 t.r.set_stock_navigation([&](const char*name){navigated.push_back(name);if(std::string(name)=="auto_check_prepare_page")rebuild();});
 rebuild();wmp_openace::unified_page_to("auto_check_prepare_page");
 // Offset calibration (Rapid) started from Maintenance and cancelled while homing.
 wmp_openace::original_maintenance_event.store(stock_event);
 fake::send(t.start,7);assert(t.r.stock_calibration_reserved());
 const auto request=t.request();
 t.r.run_stock_calibration_worker([&]{
  wmp_openace::forward_stock_command(offset_home,"G28");
  assert(t.r.request_calibration_cancel());
  const auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(10);
  while(cancel.calls.load()==0){assert(std::chrono::steady_clock::now()<limit);std::this_thread::yield();}
 });
 t.ready["calibration_attempt"]=calibration_attempt_result({{"protocol",1},{"session",std::string(32,'a')},{"request",request},
  {"operation","calibration"},{"state","failed"},{"error","Calibration cancellation requested; stopped after G28"},
  {"cancel_requested",true},{"cancel_phase","after G28"},{"executed",true},{"next",1},
  {"cancel_cleanup",{{"state","complete"},{"offsets","restored"},{"park","held"},{"error",""}}}});
 t.status();t.r.gui_step();
 // The result page (the vendor's auto_checking page) and its BACK/DONE.
 auto*result=fake::make(fake::screen);t.r.stock_calibration_created(result);t.r.update_stock_calibration();
 fake::Node*back=nullptr;
 for(auto&n:fake::nodes)if(n->live&&(n->text=="BACK"||n->text=="DONE"))for(auto*q=n->parent;q;q=q->parent)if(q==result){back=n->parent;break;}
 assert(back);fake::send(back,7);
 assert(navigated==std::vector<std::string>{"auto_check_prepare_page"});
 fake::del(result);
 wmp_openace::original_maintenance_event.store(+[](void*){fake::vendor_selected[0]^=1;});
 // Bed Leveling selected on the page shown again: the field shows.
 fake::send(stock->rows[0],7);assert(fake::vendor_selected[0]==1);
 assert(shown(row_control(stock->rows[0],"Bed temperature"))&&shown(row_control(stock->rows[0],degrees(55))));
 auto*up=row_control(stock->rows[0],"+");fake::send(up,7);assert(shown(row_control(stock->rows[0],degrees(60))));
 // A page set up by any other path that skips the page-open hook: the GUI
 // tick adopts its row 0; Bed Leveling already selected shows the field.
 rebuild();fake::vendor_selected[0]=1;
 assert(!row_control(stock->rows[0],"Bed temperature"));
 t.r.gui_step();assert(shown(row_control(stock->rows[0],degrees(60))));
 // Leaving Maintenance and opening it again through page_to.
 rebuild();wmp_openace::unified_page_to("auto_check_prepare_page");
 fake::send(stock->rows[0],7);assert(shown(row_control(stock->rows[0],degrees(60))));
 // The freed rows of the earlier pages are never read: only stock_row() is.
 wmp_openace::original_maintenance_event.store(stock_event);
 fake::vendor_selected[0]=0;
}
// Klipper error text on the calibration result: only the macro's message.
void klipper_error_text_test(){
 const std::string g29="Choose a bed temperature from 40 to 115 C.";
 assert(klipper_error_text("Error evaluating 'gcode_macro G29:gcode': gcode.CommandError: "+g29)==g29);
 assert(klipper_error_text("Error evaluating 'gcode_macro A:gcode': gcode.CommandError: Error evaluating 'gcode_macro B:gcode': "
  "jinja2.exceptions.UndefinedError: 'params' is undefined")=="'params' is undefined");
 assert(klipper_error_text("extras.wmp_calibration.CalibrationError: Head 2 is not docked")=="Head 2 is not docked");
 for(const std::string plain:{"Must home axis first: 150.000 135.000 0.000 [0.000]","Error: not a module prefix",
   "CommandError: no dotted module","Error evaluating 'unterminated"})assert(klipper_error_text(plain)==plain);
 assert(klipper_error_text("").empty());
 // The stopped page of a run whose G29 the macro refused.
 StockCalibrationStatus view;auto*page=fake::make(fake::screen);
 auto*card=fake::make(page);card->x=90;card->y=55;card->w=695;card->h=357;
 auto*title=static_cast<fake::Node*>(fake::make_label(card));title->x=33;title->y=12;title->font_address=MyriadPro_Regular_16;
 const std::string session(32,'a'),request(32,'b');view.created(page,false,title);view.begin(session,request);
 view.update({{"fresh",true},{"calibration_session",session},{"calibration_failed",""},{"maintenance_worker_returned",true},
  {"calibration_attempt",{{"protocol",1},{"session",session},{"request",request},{"state","failed"},
   {"error","Error evaluating 'gcode_macro G29:gcode': gcode.CommandError: "+g29}}}});
 bool found=false;
 for(auto&n:fake::nodes)if(n->live&&n->text.find("Calibration stopped.")==0)for(auto*q=n->parent;q;q=q->parent)if(q==page){
  assert(n->text=="Calibration stopped.\n\n"+g29+"\n\nInspect the printer before retrying.");found=true;break;}
 assert(found);
 view.created(nullptr);fake::del(page);
}
// --bed-temperature-fit: one JSON line per stepper label at the lowest and
// highest values, and the stock row's second line, in row coordinates.
static int bed_temperature_fit(){
 auto*page=fake::make(fake::screen);MaintenanceRows stock(page);fake::vendor_selected[0]=1;
 StockBedTemperature field;assert(field.attach(Json{{"bed_temperature_max",115}}));
 auto*up=row_control(stock.rows[0],"+");auto*down=row_control(stock.rows[0],"-");
 auto emit=[&](const char*role,const fake::Node*n){
  std::cout<<Json{{"role",role},{"text",n->text},{"font",n->font_address},{"x",n->x},{"y",n->y},{"w",n->w},{"h",n->h},{"row_w",stock.rows[0]->w}}.dump()<<"\n";};
 emit("stock_detail",stock.detail);
 for(int i=0;i<20;++i)fake::send(down,7);
 emit("caption",row_control(stock.rows[0],"Bed temperature"));emit("value",row_control(stock.rows[0],degrees(StockBedTemperature::low)));
 for(int i=0;i<20;++i)fake::send(up,7);
 emit("value",row_control(stock.rows[0],degrees(115)));
 for(const char*caption:{"-","+"}){auto*b=row_control(stock.rows[0],caption);emit("button",b->children.at(0));}
 fake::vendor_selected[0]=0;fake::del(page);return 0;
}
