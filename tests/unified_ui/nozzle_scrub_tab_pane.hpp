// SPDX-License-Identifier: GPL-3.0-or-later
// Guided nozzle scrub in the tab pane: the run goes on while another tab is
// open, and the RunningNow status-bar icon brings the person back to it in
// its current stage. Included by nozzle_scrub_lifecycle.hpp (ScrubRun).
#pragma once
// A status-bar stand-in; the RunningNow icon is its clickable child.
struct ScrubStatusBar{
 Runtime&r;fake::Node*bar=fake::make(fake::screen);
 explicit ScrubStatusBar(Runtime&runtime):r(runtime){r.set_statusbar([this]{return static_cast<void*>(bar);});}
 ~ScrubStatusBar(){r.set_statusbar(nullptr);if(bar->live)fake::del(bar);}
 fake::Node*icon()const{for(auto*c:bar->children)if(c->live&&scrub_clickable(c))return c;return nullptr;}
 // The colour of the icon's 14 px badge dot, 0 without one.
 std::uint32_t badge()const{auto*i=icon();if(!i)return 0;for(auto*c:i->children)if(c->live&&c->w==14&&c->h==14)return c->background_color;return 0;}
};
// Stock navigation: auto_checking_page opens the calibration page again.
struct ScrubNavigation{
 std::vector<std::string>pages;
 explicit ScrubNavigation(ScrubRun&t){t.r.set_stock_navigation([this,&t](const char*name){pages.push_back(name);if(pages.back()=="auto_checking_page")t.open_calibration();});}
};
void scrub_runs_on_in_another_tab_and_the_icon_returns_to_it(const Json&data){
 ScrubRun t(data,0,{{0,0,0,1}},1);ScrubStatusBar bar(t.r);ScrubNavigation stock(t);
 const auto&now=RuntimeReceiptTest::running(t.r);
 fake::send(t.start,7);t.tap("CONFIRM");t.r.gui_step();const auto request=t.request();
 // Before the offset stage the calibration run has the entry.
 assert(t.state()==ScrubState::StockChecks&&now.entries().size()==1&&now.tap()=="calibration");
 t.run_worker();t.until([&]{return ScrubRun::sent().size()>=2&&t.label("Mounting head 1...");});
 t.r.gui_step();
 // From the offset stage the scrub's entry stands for the run.
 assert(now.entries().size()==1&&now.tap()=="nozzle-scrub");
 const auto*entry=now.find("nozzle-scrub");
 assert(entry->label=="Nozzle scrub"&&entry->icon=="calibration"&&entry->state==RunningState::running&&now.badge().empty()&&bar.icon());
 // Another tab: the calibration page closes and the screen goes with it.
 t.close_calibration();t.r.gui_step();assert(!t.panel());
 // The run goes on: status moves the flow and the held worker sends.
 t.head(100,160,"heating");t.until([&]{return t.state()==ScrubState::Heating;});
 t.head(158,160,"heating");t.until([&]{return ScrubRun::sent().size()>=3;});
 for(unsigned i=0;i<3;++i){t.r.gui_step();std::this_thread::sleep_for(std::chrono::milliseconds(20));}
 assert(t.state()==ScrubState::Scrub&&!t.panel()&&!t.returned.load()&&ScrubRun::sent().size()==3);
 assert(ScrubRun::sent()[2]==ScrubRun::wrapped("_WMP_SCRUB_ATTENTION VALUE=1",2,request));
 // The brush step waits on the person: the entry and the icon carry the attention badge.
 assert(now.tap()=="nozzle-scrub"&&now.find("nozzle-scrub")->state==RunningState::attention&&now.badge()=="attention");
 assert(bar.icon()&&bar.badge()==RunningNowView::attention_colour);
 // The icon opens the calibration page; the next tick shows the scrub there in its current stage.
 fake::send(bar.icon(),7);assert(stock.pages==std::vector<std::string>{"auto_checking_page"});
 t.r.gui_step();
 assert(t.label("Scrub the nozzle on head 1")&&t.label("CONFIRM")&&t.panel()->parent==ScrubRun::calibration());
 assert(scrub_in_pane(t.label("CONFIRM")->parent));
 // On the page already: the icon navigates nowhere.
 fake::send(bar.icon(),7);t.r.gui_step();assert(stock.pages.size()==1&&t.label("Scrub the nozzle on head 1"));
 // CONFIRM ends the wait: no badge.
 t.tap("CONFIRM");t.until([&]{return t.state()!=ScrubState::Scrub;});t.r.gui_step();
 assert(now.badge().empty()&&bar.badge()==0);
 t.until([&]{return t.returned.load();});
 assert((ScrubRun::sent()==std::vector<std::string>{
  ScrubRun::wrapped("G28",0,request),ScrubRun::wrapped("_WMP_SCRUB_HEAD T=0",1,request),
  ScrubRun::wrapped("_WMP_SCRUB_ATTENTION VALUE=1",2,request),ScrubRun::wrapped("_WMP_SCRUB_ATTENTION VALUE=0",3,request),
  ScrubRun::wrapped("_WMP_SCRUB_COOL T=0",4,request),ScrubRun::wrapped("RAPID_MODE T=0",5,request),
  ScrubRun::wrapped("PARK_CURRENT_TOOL",6,request)}));
 // Finished well: the entry and the icon go with the run.
 t.r.gui_step();assert(t.state()==ScrubState::Idle&&now.empty()&&!bar.icon());
}
// Measuring (Calibrate) in another tab: the icon returns to the readings.
void scrub_measuring_in_another_tab_returns_to_calibrate(const Json&data){
 RecheckRun r(data);ScrubStatusBar bar(r.t.r);ScrubNavigation stock(r.t);
 r.t.close_calibration();r.t.r.gui_step();
 r.measured(Json::array());
 assert(!r.t.panel()&&r.t.state()==ScrubState::Calibrate&&RuntimeReceiptTest::running(r.t.r).tap()=="nozzle-scrub");
 fake::send(bar.icon(),7);r.t.r.gui_step();
 assert(r.t.label("Returning head 1 to its dock...")&&r.t.label("Head 1")&&stock.pages.size()==1);
 r.park.store(true);r.t.until([&]{return r.t.returned.load();});
}
// A scrub that stops while another tab is open: the icon shows the failed
// badge, opens the failure in the tab pane (seen: no badge) and BACK ends it.
void scrub_failure_in_another_tab_keeps_a_failed_entry(const Json&data){
 ScrubRun t(data,0,{{0,0,0,1}},1);ScrubStatusBar bar(t.r);ScrubNavigation stock(t);
 const auto&now=RuntimeReceiptTest::running(t.r);
 fake::send(t.start,7);t.tap("CONFIRM");t.r.gui_step();
 t.run_worker();t.until([&]{return ScrubRun::sent().size()>=2&&t.panel();});
 t.close_calibration();t.r.gui_step();
 const std::string error="Head 1 did not reach 160 \xc2\xb0""C. Heaters were switched off and calibration stopped.";
 t.ready["nozzle_scrub"]={{"phase","failed"},{"head",0},{"target",160.0},{"error",error}};t.status();
 t.until([&]{return t.returned.load();});
 assert(t.withheld_rapid&&t.withheld_park&&ScrubRun::sent().size()==2);
 fake::vendor_calibration_status=14; // the vendor page holds the result
 for(unsigned i=0;i<3;++i)t.r.gui_step();
 assert(t.state()==ScrubState::Failed&&!t.panel());
 assert(now.entries().size()==1&&now.tap()=="nozzle-scrub"&&now.find("nozzle-scrub")->state==RunningState::failed&&now.badge()=="failed"&&bar.icon());
 fake::send(bar.icon(),7);assert(stock.pages==std::vector<std::string>{"auto_checking_page"});
 t.r.gui_step();
 assert(t.label(error)&&t.label("The nozzle may still be hot.")&&t.label("BACK")&&!now.find("nozzle-scrub")&&now.badge().empty());
 assert(t.panel()->parent==ScrubRun::calibration());
 t.tap("BACK");t.r.gui_step();assert(!t.panel()&&t.state()==ScrubState::Idle&&now.empty());
 fake::vendor_calibration_status=0;
}
// Prepare is in the tab pane of the Maintenance page. Another tab closes
// that page: nothing was chosen and nothing starts.
void prepare_left_by_another_tab_starts_nothing(const Json&data){
 ScrubRun t(data,0,{{0,0,0,1}},4);
 fake::send(t.start,7);assert(t.panel()&&t.panel()->parent==t.page&&scrub_in_pane(t.label("CONFIRM")->parent));
 fake::clean(t.page);t.page->y=-t.page->h;t.r.gui_step();
 assert(t.state()==ScrubState::Idle&&!t.panel()&&ScrubRun::delegated()==0&&!t.r.stock_calibration_reserved());
 assert(RuntimeReceiptTest::running(t.r).empty()&&RuntimeReceiptTest::scrub_rapid(t.r)==0);
}
// Re-check waits on the person: attention badge, also from another tab;
// the choice clears it.
void recheck_wait_carries_the_attention_badge(const Json&data){
 RecheckRun r(data);ScrubStatusBar bar(r.t.r);ScrubNavigation stock(r.t);
 const auto&now=RuntimeReceiptTest::running(r.t.r);
 r.t.r.gui_step();assert(now.badge().empty()&&bar.badge()==0); // measuring
 r.to_recheck();r.t.r.gui_step();
 assert(now.tap()=="nozzle-scrub"&&now.badge()=="attention"&&bar.badge()==RunningNowView::attention_colour);
 r.t.close_calibration();r.t.r.gui_step();
 assert(!r.t.panel()&&now.badge()=="attention"&&bar.badge()==RunningNowView::attention_colour);
 fake::send(bar.icon(),7);r.t.r.gui_step();assert(r.t.label("SAVE ANYWAY"));
 r.t.tap("SAVE ANYWAY");r.t.until([&]{return r.t.state()!=ScrubState::Recheck;});r.t.r.gui_step();
 assert(now.badge().empty()&&bar.badge()==0);
 r.t.until([&]{return r.t.returned.load();});
}
// An unattended brush step while another tab is open: the scrub view is
// gone and its page emptied; the GUI tick on the flow clock still cools the
// head after kUnattended (600 s) and the worker sends _WMP_SCRUB_COOL. The
// cooled head waits on the person: the badge stays.
void unattended_brush_wait_cools_while_on_another_tab(const Json&data){
 ScrubRun t(data,0,{{0,0,0,1}},1);ScrubStatusBar bar(t.r);ScrubNavigation stock(t);
 const auto&now=RuntimeReceiptTest::running(t.r);
 fake::send(t.start,7);t.tap("CONFIRM");t.r.gui_step();const auto request=t.request();
 t.run_worker();t.until([&]{return ScrubRun::sent().size()>=2;});
 t.head(158,160,"heating");t.until([&]{return t.state()==ScrubState::Scrub&&ScrubRun::sent().size()>=3;});
 t.close_calibration();t.r.gui_step();assert(!t.panel()&&ScrubRun::calibration()->children.empty());
 // 599 s with fresh status: still waiting.
 for(unsigned i=0;i<599;++i){RuntimeReceiptTest::scrub_advance(t.r,t.clock->now,1000);t.status();t.r.gui_step();}
 assert(t.state()==ScrubState::Scrub&&ScrubRun::sent().size()==3);
 RuntimeReceiptTest::scrub_advance(t.r,t.clock->now,1000);t.status();
 t.until([&]{return ScrubRun::sent().size()>=4;});
 assert(ScrubRun::sent()[3]==ScrubRun::wrapped("_WMP_SCRUB_COOL",3,request)&&t.state()==ScrubState::Cooled&&!t.returned.load()&&!t.panel());
 assert(now.badge()=="attention"&&bar.badge()==RunningNowView::attention_colour);
 // Back on the page: the cooled head asks for a reheat.
 fake::send(bar.icon(),7);t.r.gui_step();assert(t.label("Head 1 has cooled.")&&t.label("CONFIRM"));
 RuntimeReceiptTest::scrub_shutdown(t.r);
}
void nozzle_scrub_tab_pane(const Json&data){
 scrub_runs_on_in_another_tab_and_the_icon_returns_to_it(data);
 scrub_measuring_in_another_tab_returns_to_calibrate(data);
 scrub_failure_in_another_tab_keeps_a_failed_entry(data);
 recheck_wait_carries_the_attention_badge(data);
 unattended_brush_wait_cools_while_on_another_tab(data);
 prepare_left_by_another_tab_starts_nothing(data);
}
