// Part of native_lifecycle.cpp (included there, one translation unit).
// ui/surface.hpp: the full screen and the current tab's content pane.
static void surface_area_test(int line,const surface::Area&a,void*parent,int x,int y,int w,int h){
 if(a.parent!=parent||a.x!=x||a.y!=y||a.w!=w||a.h!=h){
  std::cerr<<"surface line "<<line<<": "<<a.x<<","<<a.y<<","<<a.w<<","<<a.h<<(a.parent==parent?"":" (other parent)")<<" want "<<x<<","<<y<<","<<w<<","<<h<<"\n";assert(false);
 }
}
#define surface_area(...) surface_area_test(__LINE__,__VA_ARGS__)

static void surface_tests(){
 fake::screen_coords=true;
 // Full screen: the display size at the parent's origin.
 surface_area(surface::full_screen(),fake::screen,0,0,800,480);
 surface_area(surface::full_screen(fake::sys),fake::sys,0,0,800,480);
 // A layer LVGL has not sized yet gives no surface.
 fake::top->pending_layout=true;assert(!surface::full_screen(fake::top).valid()&&!surface::tab_pane(fake::top).valid());
 fake::top->pending_layout=false;
 // No panel object: the stock panel rectangle in screen coordinates, on the
 // screen and on both layers.
 for(auto*layer:{fake::screen,fake::top,fake::sys})surface_area(surface::tab_pane(layer),layer,90,110,695,357);
 surface_area(surface::tab_pane(),fake::screen,90,110,695,357);
 // A null page (a page that is gone) gives no surface.
 assert(!surface::tab_pane(nullptr).valid()&&!surface::full_screen(nullptr).valid()&&!surface::print_card(nullptr).valid());
 // A large object over the sidebar or the status bar is not a content panel.
 {auto*stray=fake::make(fake::screen);stray->x=20;stray->y=60;stray->w=760;stray->h=400;
  surface_area(surface::tab_pane(),fake::screen,90,110,695,357);fake::del(stray);}
 // The print page's preview card, inside the screen's tab pane.
 surface_area(surface::print_card(fake::screen),fake::screen,116,172,248,198);
 // A stock page below the status bar, without a panel: the same rectangle on the page.
 auto*page=fake::make(fake::screen);page->y=55;page->h=425;
 surface_area(surface::tab_pane(page),page,90,55,695,357);
 // With the stock sidebar wrapper (full width: not a panel) and content panel.
 auto*wrapper=fake::make(page);wrapper->h=425;
 auto*panel=fake::make(page);panel->x=92;panel->y=57;panel->w=693;panel->h=355;panel->inset_x=panel->inset_y=4;
 surface_area(surface::tab_pane(page),page,92,57,693,355);
 // The screen and the layers find the same panel in screen coordinates.
 for(auto*layer:{fake::screen,fake::sys})surface_area(surface::tab_pane(layer),layer,92,112,693,355);
 // The panel itself: its content area.
 surface_area(surface::tab_pane(panel),panel,0,0,689,351);
 // A hidden panel is not the current tab's.
 panel->flags|=1;surface_area(surface::tab_pane(page),page,90,55,695,357);panel->flags&=~1U;
 // Areas inside an area keep the parent and offset from its corner.
 const auto inner=surface::tab_pane(page).inner(26,62,248,198);surface_area(inner,page,118,119,248,198);
 (void)wrapper;fake::del(page);
 assert(!surface::tab_pane(page).valid());
 fake::screen_coords=false;
}

// PageShell, FormPage, ProcedureView and LayerPopup open on a surface.
static void surface_component_test(){
 auto box=[](void*o,void*parent,int x,int y,int w,int h){auto*n=static_cast<fake::Node*>(o);
  assert(n);surface::Area a;a.parent=n->parent;a.x=n->x;a.y=n->y;a.w=n->w;a.h=n->h;surface_area(a,parent,x,y,w,h);};
 auto*page=fake::make(fake::screen);
 PageShell shell;assert(shell.open(surface::tab_pane(page)));box(shell.root(),page,90,110,695,357);shell.close();
 FormPage form;assert(form.open(surface::full_screen(page),FormLayout()));box(form.root(),page,0,0,800,480);form.close();
 ProcedureView procedure;assert(procedure.open(surface::tab_pane(page)));box(procedure.root(),page,90,110,695,357);procedure.close();
 LayerPopup popup;assert(popup.open(surface::tab_pane(fake::sys)));box(popup.root(),fake::sys,90,110,695,357);
 assert(popup.width()==695&&popup.height()==357);popup.close();
 assert(popup.open(fake::sys));box(popup.root(),fake::sys,0,0,800,480);assert(popup.width()==800);popup.close();
 // An invalid surface opens nothing.
 assert(!shell.open(surface::Area())&&!form.open(surface::Area(),FormLayout())&&!procedure.open(surface::Area())&&!popup.open(surface::Area()));
 fake::del(page);
}

// The surface rule, view by view: a view covers the whole screen only when it
// is an alert the user must not be able to ignore; every other view covers the
// current tab's content pane. Each view is opened in the fake LVGL and its
// root's parent and rectangle are checked. Views whose surface their caller
// picks (Runtime) are checked by tests/test_ui_surface_guard.py.
static fake::Node*surface_root(void*node,void*parent){
 auto*n=static_cast<fake::Node*>(node);while(n&&n->parent!=parent)n=n->parent;return n;
}
static fake::Node*surface_text(void*root,const std::string&text){
 for(const auto&n:fake::nodes)if(n->live&&n->text==text)for(auto*p=n->parent;p;p=p->parent)if(p==root)return n.get();
 return nullptr;
}
enum class Surface{tab_pane,full_screen};
static void surface_rule_check(int line,const char*view,Surface expected,fake::Node*root,void*parent,int x,int y,int w,int h){
 if(!root||root->parent!=parent||root->x!=x||root->y!=y||root->w!=w||root->h!=h){
  std::cerr<<"surface rule line "<<line<<": "<<view<<" should open on the "<<(expected==Surface::tab_pane?"tab pane":"full screen");
  if(root)std::cerr<<", opened at "<<root->x<<","<<root->y<<","<<root->w<<","<<root->h<<(root->parent==parent?"":" (other parent)");
  std::cerr<<"\n";assert(false);
 }
}
#define surface_rule(view,expected,root,parent,x,y,w,h) surface_rule_check(__LINE__,view,expected,root,parent,x,y,w,h)

static void surface_rule_table_test(){
 // Tab pane: 90,110,695,357 on the screen or a layer; 90,55 on a stock page
 // below the status bar (no content panel object in these fixtures).
 const int px=90,py=110,pw=695,ph=357;
 auto stock_page=[]{auto*p=fake::make(fake::screen);p->y=55;p->h=425;return p;};
 {// Maintenance Extruder Setup: tab pane. Setup guide: its stock full-screen frame.
  for(const bool setup:{false,true}){
   StockIdentification view;auto*page=setup?fake::make(fake::screen):stock_page();view.created(page,setup);
   view.update({{"fresh",true}},"Ready",true,false);
   auto*root=surface_root(surface_text(page,"Extruder Setup"),page);
   if(setup)surface_rule("identification (setup guide)",Surface::full_screen,root,page,0,0,800,480);
   else surface_rule("identification",Surface::tab_pane,root,page,px,55,pw,ph);
   fake::del(page);
  }
 }
 {// Maintenance calibration result: tab pane.
  StockCalibrationStatus view;auto*page=stock_page();view.created(page);
  view.update({{"fresh",true},{"calibration_session","s"},{"calibration_failed",""}});
  view.update({{"fresh",true},{"calibration_session","s"},{"calibration_failed","PID failed"}});
  surface_rule("calibration status",Surface::tab_pane,surface_root(surface_text(page,"Calibration"),page),page,px,55,pw,ph);
  fake::del(page);
 }
 {// Probe editor (paper Z): tab pane of the active screen.
  StockProbeEditor view;view.created(fake::screen);
  view.update({{"fresh",true},{"invalidated",false},{"editor",{{"available",true},{"state","idle"}}},{"actions",{{"START",true}}}});
  surface_rule("probe editor",Surface::tab_pane,surface_root(surface_text(fake::screen,"Probe calibration"),fake::screen),fake::screen,px,py,pw,ph);
  view.dismiss();
 }
 {// Nozzle scrub (Maintenance calibration): tab pane, Prepare to Re-check.
  StockNozzleScrub view;auto*page=fake::make(fake::screen);view.created(page);
  surface_rule("nozzle scrub",Surface::tab_pane,page->children.empty()?nullptr:page->children.back(),page,px,py,pw,ph);
  fake::del(page);
  // Prepare from the setup guide, which has no tabs: the guide's frame.
  page=fake::make(fake::screen);view.created(page,true);
  surface_rule("nozzle scrub (setup guide)",Surface::full_screen,page->children.empty()?nullptr:page->children.back(),page,0,0,800,480);
  fake::del(page);
 }
 {// openACE print notice: the print card inside the tab pane.
  OpenAcePrintNotice notice;notice.navigation("main_page");
  notice.update({{"fresh",true},{"session","s"},{"openace_print_notice","Slot 2 is running out."},{"openace_print_notice_head","h1"}},true);
  surface_rule("openACE print notice",Surface::tab_pane,surface_root(surface_text(fake::screen,"Slot 2 is running out."),fake::screen),fake::screen,px+26,py+62,248,198);
  notice.navigation("print_page");
 }
 {// Stop/cancel result: tab pane. Power-loss recovery: full screen.
  StockRecoveryProgress cancel,recovery;
  assert(cancel.open(fake::top,{{"id","stop-1"},{"kind","print_cancel"},{"fresh",true},{"state","pending"}}));
  surface_rule("Stop/cancel result",Surface::tab_pane,fake::top->children.back(),fake::top,px,py,pw,ph);
  cancel.close();
  assert(recovery.open(fake::top,{{"id","plr-1"},{"fresh",true},{"state","pending"}}));
  surface_rule("power-loss recovery",Surface::full_screen,fake::top->children.back(),fake::top,0,0,800,480);
  recovery.close();
 }
 {// RunningNow list and Save/Discard: tab pane on the system layer.
  RunningNowView view;assert(view.show_save_dialog());
  surface_rule("RunningNow Save/Discard",Surface::tab_pane,fake::sys->children.back(),fake::sys,px,py,pw,ph);
  view.close_dialog();
  RunningNow r;r.begin();r.running("a","First","filament");r.save("b","Second","head");r.end();
  auto*bar=fake::make(fake::screen);bar->h=55;view.update(r,bar);view.tapped("");assert(view.list_shown());
  surface_rule("RunningNow list",Surface::tab_pane,fake::sys->children.back(),fake::sys,px,py,pw,ph);
  view.close_list();fake::del(bar);
 }
}
