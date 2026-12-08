// Home and Control page refresh hooks: busy predicate, Control value labels
// and the Main page refresh.
// Fragment of bootstrap.cpp: included inside namespace wmp_openace's anonymous
// namespace and uses the hook state declared there. Not a standalone header.
// Stock's predicate also treats completed jobs as busy. Keep its diagnostics
// and all other states, but allow user actions after a completed print.
extern "C" bool unified_is_printing()noexcept {
 try{
  auto original=original_is_printing.load();
  if(!original)return true;
  const bool busy=original();
  return wmp_ui::native::stock_job_busy(busy,
   *reinterpret_cast<const std::string*>(0xe645170),
   *reinterpret_cast<const std::string*>(0xe645338));
 }catch(...){return true;}
}
// Keep the result card visible until dismissal, independently of admission.
extern "C" void unified_control_refresh()noexcept {
#if defined(__aarch64__)
 using namespace wmp_ui::native;
 try{
  auto**labels=reinterpret_cast<void**>(0x386f470); // Stock Control value labels.
  if(!*reinterpret_cast<const unsigned char*>(0xe64582c)){
   const float factor=*reinterpret_cast<const float*>(0xe645854);
   *reinterpret_cast<unsigned char*>(0x384eee0)=factor>=2.f?0:factor>=1.5f?1:factor>=1.f?2:3;
  }
  const auto speed=*reinterpret_cast<const unsigned char*>(0x384eee0);
  if(speed<4&&stock_object_valid(labels[0])){
   const auto*names=reinterpret_cast<const std::string*>(0x386f5a8);
   home_status_label(labels[0],stock_function<const char*(*)(const char*)>(lv_i18n_get_text)(names[speed].c_str()));
  }
  if(stock_object_valid(labels[1])){
   auto*r=runtime.load();
   const auto material=r?r->home_control_filament_type(*reinterpret_cast<const int*>(0xe64570c)):std::string("Unknown");
   home_status_label(labels[1],material.c_str());
  }
 }catch(...){}
#endif
}
extern "C" void unified_main_refresh()noexcept {
 using namespace wmp_ui::native;
 try{
  refresh_home_status();
  refresh_print_captions();
#if defined(__aarch64__)
  auto*home_runtime=runtime.load();
  const auto activity=home_runtime?home_runtime->home_activity_caption():std::string();
  const auto stock_visibility=[home_runtime](std::uintptr_t address){
   if(home_runtime)home_runtime->before_home_visibility_update();
   stock_function<void(*)()>(address)();
   if(home_runtime)home_runtime->after_home_visibility_update();
  };
  refresh_home_tips(
   [home_runtime](void*group){return home_runtime&&home_runtime->print_preparation_hides(group);},
   [&]{stock_visibility(main_update_tips);},
   activity.empty()?nullptr:activity.c_str(),home_runtime?home_runtime->main_resume_hold():std::string());
#else
  refresh_home_tips();
#endif
  auto original=original_is_printing.load();
  const bool stock_visible=original?original():stock_function<bool(*)()>(stock_is_printing)();
  const bool show=completed_display.visible(stock_visible,
   *reinterpret_cast<const std::string*>(0xe645338),
   *reinterpret_cast<const std::string*>(0xe645430));
  auto*mode=reinterpret_cast<unsigned char*>(0x386ceb8);
  if(show!=bool(*mode)){
   *mode=show;
#if defined(__aarch64__)
   stock_visibility(show?main_show_printing:main_hide_printing);
#else
   stock_function<void(*)()>(show?main_show_printing:main_hide_printing)();
#endif
   *reinterpret_cast<unsigned char*>(0x384e060)=1;
   *reinterpret_cast<unsigned char*>(0x386ceb9)=0;
  }
  position_print_captions();
  if(show)pace_filename_scroll();
  if(auto*r=runtime.load())r->stock_home_refreshed();
 }catch(...){}
}
