// Vendor popup hooks: completed-print popup, reprint review, recovery/stop/reset
// confirmations and runout dialogs.
// Fragment of bootstrap.cpp: included inside namespace wmp_openace's anonymous
// namespace and uses the hook state declared there. Not a standalone header.
extern "C" void unified_draw_preview(void*parent)noexcept;
static bool popup_button_live(void*button,int kind){
 using namespace wmp_ui::native;
 const auto current_kind=*reinterpret_cast<const int*>(0x384e938);
 // The vendor can clear its modal bookkeeping while the retained recovery
 // prompt remains visible beneath our discard panel. Its current LVGL buttons
 // and callback still identify that prompt; do not rewrite vendor state.
 if(!button||(current_kind!=kind&&!(kind==3&&current_kind==-1)))return false;
 return lv::shown_under(button,stock_function<void*(*)(void*)>(lv_disp_get_layer_top)(nullptr),12);
}
struct CompletedPopup {
 void* button=nullptr;
 void* body=nullptr;
 void* message=nullptr;
 void* image=nullptr;
 std::uint64_t generation=0;
 bool thumbnail_requested=false;
 std::string file, reminder, displayed;
};
static CompletedPopup completed_popup;

static void bind_completed_popup(void*button,const std::string&path){
 using namespace wmp_ui::native;
 if(!preview_path(path)||!popup_button_live(button,6))return;
 const auto parent=stock_function<void*(*)(void*)>(lv_obj_get_parent);
 const auto child=stock_function<void*(*)(void*,int)>(lv_obj_get_child);
 const auto count=stock_function<unsigned(*)(void*)>(lv_obj_get_child_cnt);
 const auto is_type=stock_function<bool(*)(void*,const void*)>(lv_obj_check_type);
 auto*card=parent(button);
 auto*ok=*reinterpret_cast<void*volatile*>(0x386ebe0);
 if(!stock_object_valid(card)||count(card)!=4||child(card,3)!=button||child(card,2)!=ok
     ||!popup_button_live(ok,6))return;
 auto*title=child(card,0);
 auto*body=child(card,1);
 auto*message=stock_object_valid(body)&&count(body)==1?child(body,0):nullptr;
 const auto*label=reinterpret_cast<const void*>(lv_label_class);
 if(!stock_object_valid(title)||!stock_object_valid(message)||!is_type(title,label)||!is_type(message,label))return;
 const auto get=stock_function<const char*(*)(void*)>(lv_label_get_text);
 const char*reminder=get(message);
 if(!reminder||!*reminder)return;
 const auto width=stock_function<int(*)(void*)>(lv_obj_get_content_width)(card);
 const auto height=stock_function<int(*)(void*)>(lv_obj_get_content_height)(card);
 if(width<650||height<300)return;
 const auto align=stock_function<void(*)(void*,int,int,int)>(lv_obj_align);
 const auto size=stock_function<void(*)(void*,int,int)>(lv_obj_set_size);
 const auto label_width=stock_function<void(*)(void*,int)>(lv_obj_set_width);
 label_width(title,width-288);align(title,1,18,18);
 size(button,132,46);align(button,1,width-264,8);
 size(ok,100,46);align(ok,1,width-118,8);
 size(body,width-36,height-70);align(body,1,18,64);
 label_width(message,width-52);align(message,1,8,20);
 completed_popup.button=button;
 completed_popup.body=body;
 completed_popup.generation=popup_generation.load();
 completed_popup.message=message;
 completed_popup.file=path;
 completed_popup.reminder=reminder;
}

static void refresh_completed_popup()noexcept {
 using namespace wmp_ui::native;
 try{
  auto&popup=completed_popup;
  if(!popup.button){
   auto*button=*reinterpret_cast<void*volatile*>(0x386ebe8);
   if(!popup_button_live(button,6))return;
   // The stock popup can arrive before the filename is published or before
   // LVGL has sized its card. Retry binding on GUI notifications while this
   // completion popup is still visible.
   const auto&finished_file=*reinterpret_cast<const std::string*>(0xe645430);
   bind_completed_popup(button,finished_file);
   if(!popup.button)return;
  }
  if(popup.button!=*reinterpret_cast<void*volatile*>(0x386ebe8)
      ||!stock_object_valid(popup.button)||!stock_object_valid(popup.body)||!stock_object_valid(popup.message)){
   popup=CompletedPopup{};
   return;
  }
  if(!popup_button_live(popup.button,6))return;
  // The popup can be built before the vendor's print status has settled.
  // Keep the widget binding, but show details only for the matching job.
  if(*reinterpret_cast<const std::string*>(0xe645338)!="complete"
      ||popup.file!=*reinterpret_cast<const std::string*>(0xe645430)){
   if(stock_object_valid(popup.image))
    stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(popup.image,1);
   if(!popup.displayed.empty()){
    stock_function<void(*)(void*,const char*)>(lv_label_set_text)(popup.message,popup.reminder.c_str());
    popup.displayed.clear();
   }
   return;
  }
  auto*r=runtime.load();
  if(!r)return;
  const auto summary=r->completed_print_summary();
  if(!popup.thumbnail_requested&&summary.is_object()&&summary.value("filename","")==popup.file){
   const auto revision=summary.value("file_revision",wmp_ui::Json());
   if(revision.is_array()&&revision.size()==5)
    popup.thumbnail_requested=r->request_completed_thumbnail(popup.file,popup.generation,revision);
  }
  if(!popup.image){
   const auto thumbnail=r->completed_thumbnail(popup.generation);
   if(thumbnail.is_object()&&!thumbnail.empty()){
    const int w=thumbnail.value("width",0),h=thumbnail.value("height",0);
    const auto path=thumbnail.value("path","");
    const auto body_width=stock_function<int(*)(void*)>(lv_obj_get_content_width)(popup.body);
    if(w>0&&h>0&&!path.empty()&&body_width>=580){
     if(auto*image=stock_function<void*(*)(void*)>(lv_img_create)(popup.body)){
      popup.image=image;
      const auto zoom=std::min(512,std::min(200*256/w,200*256/h));
      stock_function<void(*)(void*,const void*)>(lv_img_set_src)(image,path.c_str());
      stock_function<void(*)(void*,int,int)>(lv_img_set_pivot)(image,0,0);
      stock_function<void(*)(void*,unsigned)>(lv_img_set_zoom)(image,zoom);
      stock_function<void(*)(void*,int,int,int)>(lv_obj_align)(image,1,8,20);
      stock_function<void(*)(void*,int)>(lv_obj_set_width)(popup.message,body_width-236);
      stock_function<void(*)(void*,int,int,int)>(lv_obj_align)(popup.message,1,224,20);
     }
    }
   }
  }
  if(stock_object_valid(popup.image)&&stock_function<bool(*)(void*,unsigned)>(lv_obj_has_flag)(popup.image,1))
   stock_function<void(*)(void*,unsigned)>(lv_obj_clear_flag)(popup.image,1);
  auto text=completed_print_text(summary,popup.file);
  if(text.empty()||text==popup.displayed)return;
  const auto details=text+"\n"+popup.reminder;
  stock_function<void(*)(void*,const char*)>(lv_label_set_text)(popup.message,details.c_str());
  popup.displayed=std::move(text);
 }catch(...){}
}
extern "C" void unified_popup_build(int kind)noexcept {
 try{
  completed_popup=CompletedPopup{};
  ++popup_generation;reprint_gate.begin(kind);
  auto original=original_popup_build.load();if(!original)return;original(kind);
  if(wmp_ui::native::printed_blob_popup(kind)){
   using namespace wmp_ui::native;
   auto*action=*reinterpret_cast<void*volatile*>(0x386ebe0);
   if(popup_button_live(action,kind)){
    auto*popup=stock_function<void*(*)(void*)>(lv_obj_get_parent)(action);
    illustrate_printed_blob(popup,action);
   }
   return;
  }
  if(kind!=5&&kind!=6)return;
  auto*button=*reinterpret_cast<void*volatile*>(0x386ebe8);
  auto path=*reinterpret_cast<const std::string*>(0xe643278);
  auto*r=runtime.load();if(kind==5&&path.empty()&&r)path=r->stopped_job_file();
  reprint_gate.arm(button,path,runtime.load()&&wmp_ui::native::preview_path(path)&&popup_button_live(button,kind));
  if(kind==6)refresh_completed_popup();
 }catch(...){reprint_gate.invalidate();}
}
struct ReprintCall {wmp_ui::native::StockReprintGate::Request request;void*button;int kind;};
static void review_reprint(void*data)noexcept {
 std::unique_ptr<ReprintCall> call(static_cast<ReprintCall*>(data));
 try{
  if(!call||!reprint_gate.pending(call->request)||!popup_button_live(call->button,call->kind))return;
  auto*r=runtime.load();auto page=original_page.load();if(!r||!page)return;
  if(!reprint_gate.take(call->request))return;
  // Match only the popup dismissal prefix. Do not run stock mapping writes,
  // loading flags, mesh selection, or its direct print-file submission.
  auto*top=wmp_ui::native::stock_function<void*(*)(void*)>(wmp_ui::native::lv_disp_get_layer_top)(nullptr);
  wmp_ui::native::stock_function<void(*)(void*,unsigned)>(wmp_ui::native::lv_obj_add_flag)(top,1);
  *reinterpret_cast<int*>(0x384e938)=-1;
  page("filelist_local_page");
  auto*parent=*reinterpret_cast<void*volatile*>(0x3864330);
  if(!parent||!wmp_ui::native::stock_function<bool(*)(void*)>(wmp_ui::native::lv_obj_is_valid)(parent))return;
  // cur_page_ui is the vendor's char[80] (page_to copies into it with
  // strcpy), not a std::string. Reading it as a string rejects this handoff.
  if(std::strncmp(reinterpret_cast<const char*>(0x463c500),"filelist_local_page",80)!=0)return;
  *reinterpret_cast<unsigned char*>(0xe643270)=0;
  *reinterpret_cast<std::string*>(0xe643278)=call->request.path;
  r->arm_reprint_mapping(call->request.path);
  unified_draw_preview(parent);
  r->arm_reprint_mapping("");
 }catch(...){reprint_gate.invalidate();}
}
extern "C" void unified_factory_reset() noexcept;
// Retire a vendor popup without changing its siblings on the shared layer.
static bool hide_stock_popup(void*button,void*top){
 using namespace wmp_ui::native;
 if(!stock_object_valid(top))return false;
 auto*popup=button;
 for(unsigned depth=0;popup&&popup!=top&&depth<12;++depth){
  if(!stock_function<bool(*)(void*)>(lv_obj_is_valid)(popup))return false;
  auto*parent=stock_function<void*(*)(void*)>(lv_obj_get_parent)(popup);
  if(parent==top){stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(popup,1);return true;}
  popup=parent;
 }
 return false;
}
extern "C" void unified_popup_event(void*event)noexcept {
 try{
  if(!event)return;
  using namespace wmp_ui::native;
  const auto kind=reinterpret_cast<std::uintptr_t>(stock_function<void*(*)(void*)>(lv_event_get_user_data)(event));
  if(kind==3){
   // The stock Cancel prefix deletes PLR records and queues PARK_CURRENT_TOOL.
   // Keep its prompt underneath our opaque review until verified retirement.
   const int code=stock_function<int(*)(void*)>(lv_event_get_code)(event);
   auto*target=stock_function<void*(*)(void*)>(lv_event_get_target)(event);
   auto*button=*reinterpret_cast<void*volatile*>(0x386ebe8);
   auto*close=*reinterpret_cast<void*volatile*>(0x386ebe0);
   if(code!=7||(target!=button&&target!=close)||!popup_button_live(target,3))return;
   auto*r=runtime.load();if(r&&r->native_discard_blocks_prompt())return;
   if(target==button){
    const auto generation=popup_generation.load();
    if(r)r->native_continue_started([button,generation]{
     if(popup_generation.load()!=generation||*reinterpret_cast<void*volatile*>(0x386ebe8)!=button||!popup_button_live(button,3))return;
     auto*top=stock_function<void*(*)(void*)>(lv_disp_get_layer_top)(nullptr);
     if(hide_stock_popup(button,top))*reinterpret_cast<int*>(0x384e938)=-1;
    });
    auto original=original_popup_event.load();if(original)original(event);return;
   }
   if(!r)return;
   const auto generation=popup_generation.load();
   r->request_native_discard([close,generation]{
    if(popup_generation.load()!=generation)return;
    if(*reinterpret_cast<void*volatile*>(0x386ebe0)!=close||!popup_button_live(close,3))return;
    auto*top=stock_function<void*(*)(void*)>(lv_disp_get_layer_top)(nullptr);
    auto*popup=close;
    for(unsigned depth=0;depth<12;++depth){
     auto*parent=stock_function<void*(*)(void*)>(lv_obj_get_parent)(popup);
     if(parent==top){stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(popup,1);
      *reinterpret_cast<int*>(0x384e938)=-1;return;}
     if(!parent)return;
     popup=parent;
    }
   });return;
  }
  if(kind==69){
   // Stock Stop confirmation calls stop_printing_handler (quick_stop first)
   // and reset_plr_files before its worker reaches CANCEL_PRINT. Intercept
   // here so the managed owner records intent before either destructive prefix.
   const int code=stock_function<int(*)(void*)>(lv_event_get_code)(event);
   auto*target=stock_function<void*(*)(void*)>(lv_event_get_target)(event);
   auto*button=*reinterpret_cast<void*volatile*>(0x386ebe8);
   auto*close=*reinterpret_cast<void*volatile*>(0x386ebe0);
   if(code!=7||(target!=button&&target!=close)||!popup_button_live(target,69))return;
   if(target==close){auto original=original_popup_event.load();if(original)original(event);return;}
   auto*r=runtime.load();if(!r)return;
   const auto generation=popup_generation.load();
   if(!r->route_print_cancel()){auto original=original_popup_event.load();if(original)original(event);return;}
   // The managed result uses the same layer. Retire only the confirmation
   // that admitted this request, even if another popup has since opened.
   if(popup_generation.load()!=generation||!popup_button_live(target,69))return;
   auto*top=stock_function<void*(*)(void*)>(lv_disp_get_layer_top)(nullptr);
   if(hide_stock_popup(target,top))*reinterpret_cast<int*>(0x384e938)=-1;
   return;
  }
  if(kind==21){
   // Reset confirmation: stock first shows an endless progress popup and then
   // queues the destructive worker. Consume stale events and replace only the
   // live affirmative click; preserve the ordinary Cancel dismissal.
   const int code=stock_function<int(*)(void*)>(lv_event_get_code)(event);
   auto*target=stock_function<void*(*)(void*)>(lv_event_get_target)(event);
   auto*button=*reinterpret_cast<void*volatile*>(0x386ebe8);
   auto*close=*reinterpret_cast<void*volatile*>(0x386ebe0);
   if(code!=7||(target!=button&&target!=close)||!popup_button_live(target,21))return;
   if(target==close){auto original=original_popup_event.load();if(original)original(event);return;}
   auto*top=stock_function<void*(*)(void*)>(lv_disp_get_layer_top)(nullptr);
   stock_function<void(*)(void*,unsigned)>(lv_obj_add_flag)(top,1);
   *reinterpret_cast<int*>(0x384e938)=-1;
   unified_factory_reset();return;
  }
  if(kind!=5&&kind!=6){auto original=original_popup_event.load();if(original)original(event);return;}
  const int code=stock_function<int(*)(void*)>(lv_event_get_code)(event);
  auto*target=stock_function<void*(*)(void*)>(lv_event_get_target)(event);
  auto*button=*reinterpret_cast<void*volatile*>(0x386ebe8);
  auto*close=*reinterpret_cast<void*volatile*>(0x386ebe0);
  StockReprintGate::Request request;
  const bool live=(target==button||target==close)&&popup_button_live(target,int(kind));
  if(code==7&&live&&target==close){
   if(kind==6)completed_display.dismiss(*reinterpret_cast<const std::string*>(0xe645338),
    *reinterpret_cast<const std::string*>(0xe645430));
   reprint_gate.invalidate();auto original=original_popup_event.load();if(original)original(event);return;}
  const auto action=reprint_gate.event(int(kind),code,target,button,live,request);
  if(action==StockReprintGate::Action::Delegate){auto original=original_popup_event.load();if(original)original(event);return;}
  if(action!=StockReprintGate::Action::Review)return;
  std::unique_ptr<ReprintCall> call(new ReprintCall{request,button,int(kind)});
  if(!queue_stock_async(stock_function<int(*)(void(*)(void*),void*)>(lv_async_call),&review_reprint,std::move(call)))reprint_gate.invalidate();
 }catch(...){reprint_gate.invalidate();}
}

extern "C" void unified_draw_pop(int kind) noexcept {
 try {
  // Stock runout/tangle dialogs promise automatic heating and preparation.
  // Keep fault banners and detection, but route recovery into WM+ Filaments.
  if(kind==99||kind==100){auto*r=runtime.load();if(r)r->request(7);return;}
  auto original=original_draw_pop.load();if(original)original(kind);
 }catch(...){}
}
