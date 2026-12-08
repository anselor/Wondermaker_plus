// Status bar warning label and warning callback hooks.
// Fragment of bootstrap.cpp: included inside namespace wmp_openace's anonymous
// namespace and uses the hook state declared there. Not a standalone header.
// Preserve console diagnostics and replace their dashboard copy with the
// current operator-facing openACE notice.
extern "C" void unified_statusbar_refresh(void*timer)noexcept {
 using namespace wmp_ui::native;
 try{
  auto original=original_statusbar_refresh.load();if(!original)return;
  original(timer);
  auto*r=runtime.load();if(!r)return;
  auto*label=*reinterpret_cast<void**>(stock_warning_label);
  if(!stock_object_valid(label))return;
  const auto text=stock_function<const char*(*)(void*)>(lv_label_get_text)(label);
  static void* replaced_label=nullptr;
  static std::string replacement;
  const bool owns_caption=label==replaced_label&&!replacement.empty()&&text&&replacement==text;
  if(stock_openace_console_warning(text)||owns_caption){
   auto caption=r->openace_warning_caption();
   if(!text||caption!=text)stock_function<void(*)(void*,const char*)>(lv_label_set_text)(label,caption.c_str());
   replaced_label=label;
   replacement=std::move(caption);
  }else{
   replaced_label=nullptr;
   replacement.clear();
   if(r->stock_runout_warning_obsolete(text)||statusbar_warning_retired(text,r->retired_openace_warnings()))
    stock_function<void(*)(void*,const char*)>(lv_label_set_text)(label,"");
  }
 }catch(...){}
}
// The stock WARNING popup (IGNORE / RESTART), draw_warning_pop_callback.
// Not shown for a confirmed Stop, an obsolete runout notice or a refused
// openACE command while Klipper is ready; everything else keeps it.
extern "C" void unified_warning_callback(char*text)noexcept {
 try {
  auto*r=runtime.load();
  if(r&&text&&strnlen(text,500)<500&&(r->confirmed_cancel_warning(text)||r->stock_runout_warning_obsolete(text)||r->openace_command_error(text)))return;
 }catch(...){}
 try{auto original=original_warning_callback.load();if(original)original(text);}catch(...){}
}
