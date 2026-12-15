// Page and event hooks: maintenance, Home, calibration, identification, Filament,
// pickers, preview and page navigation.
// Fragment of bootstrap.cpp: included inside namespace wmp_openace's anonymous
// namespace and uses the hook state declared there. Not a standalone header.
extern "C" void unified_maintenance_event(void*event)noexcept {
 try{
  const auto gate=wmp_ui::native::stock_maintenance_event(event,[]{auto*r=runtime.load();return r&&r->stock_maintenance_allowed();});
  if(gate==2){auto*r=runtime.load();if(r)r->request_maintenance_refusal();return;}
  if(gate==3){
   auto*r=runtime.load();if(r)r->open_probe_editor();return;
  }
  if(gate)return;
  auto original=original_maintenance_event.load();if(!original)return;
  const auto action=reinterpret_cast<std::uintptr_t>(wmp_ui::native::stock_function<void*(*)(void*)>(wmp_ui::native::lv_event_get_user_data)(event));
  auto*r=runtime.load();const bool starting=action==0;
  // Accurate offset calibration first asks how the nozzles will be cleaned.
  // The choice re-sends this click with the decision made.
  // Bed Tramming selected: tramming runs first; its CONTINUE re-sends this click.
  if(starting&&r&&r->offer_tramming(wmp_ui::native::stock_maintenance_start_button(event)))return;
  if(starting&&r&&!r->nozzle_scrub_decided()&&r->offer_nozzle_scrub(wmp_ui::native::stock_maintenance_start_button(event)))return;
  if(starting&&(!r||!r->begin_stock_calibration())){if(r)r->request_maintenance_refusal();return;}
  if(starting)r->bind_bed_temperature();
  try{original(event);}catch(...){if(starting&&r)r->finish_stock_calibration_start();throw;}
  if(starting&&r)r->finish_stock_calibration_start();
  // A row tap changes the selection; the bed temperature shows with Bed Leveling.
  if(!starting&&r)r->refresh_bed_temperature();
 }catch(...){} // Do not delegate an event whose admission failed.
}
extern "C" void unified_home_event(void*event)noexcept {
 try{
  using namespace wmp_ui::native;
  const int action=stock_home_action(event);if(action<0)return;
  auto*r=runtime.load();
  if(action>=10&&action<=14){
   if(r&&r->home_external_owner()){auto original=original_home_event.load();if(original)original(event);return;}
   if(r)r->begin_home(unsigned(action));
   return;
  }
  if(r&&r->home_active())return; // No jog/disable behind an owned Home overlay.
  auto original=original_home_event.load();if(original)original(event);
 }catch(...){} // Never fall back to an unbound Home after refusal.
}
extern "C" void unified_guide_calibration_event(void*event)noexcept {
 try{
  using namespace wmp_ui::native;
  const int action=stock_guide_calibration_action(event);if(action<0)return;
  auto*r=runtime.load();
  if(action==0){if(r)r->calibration_navigation("guide_filament_page");return;} // Never delete need_oobe here.
  if(action==1){if(r)r->begin_guide_calibration(stock_function<void*(*)(void*)>(lv_event_get_target)(event));return;}
  auto original=original_guide_calibration_event.load();if(original)original(event);
 }catch(...){} // A rejected START never delegates to an unbound vendor worker.
}
extern "C" void unified_factory_event(void*event)noexcept {
 try{
  const auto gate=wmp_ui::native::stock_factory_probe_event(event,[]{auto*r=runtime.load();return r&&r->stock_maintenance_allowed();});
  if(gate==2){auto*r=runtime.load();if(r)r->request_maintenance_refusal();return;}
  if(gate==3){auto*r=runtime.load();if(r)r->open_probe_editor();return;}
  if(gate)return;
  auto original=original_factory_event.load();if(original)original(event);
 }catch(...){} // Never fall back to legacy probe preparation after interception.
}
extern "C" void unified_knife_event(void*event)noexcept {
 try{
  const auto gate=wmp_ui::native::stock_knife_event(event,[]{auto*r=runtime.load();return r&&r->stock_maintenance_allowed();});
  if(gate==2){auto*r=runtime.load();if(r)r->request_maintenance_refusal();return;}
  if(gate)return;
  auto original=original_knife_event.load();if(original)original(event);
 }catch(...){} // Never delegate after failed admission or malformed input.
}
extern "C" void unified_legacy_probe_event(void*event)noexcept {
 try{if(wmp_ui::native::stock_probe_editor_event(event)){auto*r=runtime.load();if(r)r->open_probe_editor();}}
 catch(...){} // Fully replace both callbacks; never execute old jog or save code.
}
extern "C" void unified_nozzle_flow_event(void*event)noexcept {
 try{
  if(wmp_ui::native::stock_service_event(event,[](unsigned head,bool load){auto*r=runtime.load();if(r)r->request_stock_service(head,load);}))return;
  auto original=original_nozzle_flow_event.load();if(original)original(event);
 }catch(...){} // Never fall back to an unadmitted service command.
}
extern "C" void unified_setup_identification(void*parent)noexcept {
 auto original=original_identification_setup.load();if(!original)return;original(parent);
 try{auto*r=runtime.load();if(r)r->stock_identification_created(parent);}catch(...){}
}
// Neither stale vendor events nor its background worker may publish UUIDs.
extern "C" void unified_setup_guide_identification(void*parent)noexcept {
 try{auto*r=runtime.load();if(r)r->stock_identification_created(parent,true);}catch(...){}
}
extern "C" void unified_retired_guide_identification_refresh()noexcept {}
extern "C" void unified_retired_identification_event(void*)noexcept {}
extern "C" void unified_retired_identification_worker()noexcept {}
extern "C" void unified_calibration_worker(){
 auto original=original_calibration_worker.load();if(!original)return;
 auto*r=runtime.load();if(r)r->run_stock_calibration_worker([=]{original();});else original();
}
extern "C" void unified_setup_calibration(void*parent)noexcept {
 auto original=original_calibration_setup.load();if(!original)return;
 const auto state=*reinterpret_cast<const std::uint32_t*>(0x385fc18);
 auto*r=runtime.load();const bool queues=state==1||state==4||state==7||state==10;
 if(queues&&r)r->stock_calibration_enqueued();
 // The verified enqueue has strong exception safety: its only post-commit
 // operations are noexcept notification/destruction. Keep our later UI hook
 // outside this rollback boundary.
 try{original(parent);}catch(...){if(queues&&r)r->stock_calibration_enqueue_failed();return;}
 try{auto*r=runtime.load();if(r)r->stock_calibration_created(parent,*reinterpret_cast<void**>(0x385fc28));}catch(...){}
}
extern "C" void unified_setup_about(void*parent)noexcept {
 auto original=original_about_setup.load();if(!original)return;original(parent);
 try{auto*r=runtime.load();if(r)r->stock_about_created(parent);}catch(...){}
}
extern "C" void unified_colour_pick(void*event)noexcept {
 try {
  auto*r=runtime.load();
  if(r&&event&&reinterpret_cast<int(*)(void*)>(wmp_ui::native::lv_event_get_code)(event)==7){
   const auto index=reinterpret_cast<std::uintptr_t(*)(void*)>(wmp_ui::native::lv_event_get_user_data)(event);
   if(index>=21)return;
   if(r->stock_picker_gate(reinterpret_cast<void*(*)(void*)>(wmp_ui::native::lv_event_get_target)(event))==1)return;
   if(r->stock_colour_pick(unsigned(index))){
    auto*modal=r->stock_picker_modal();
    // Non-RGB swatches are consumed without retiring the current picker/draft.
    if(wmp_ui::native::stock_solid_colour(unsigned(index))&&modal&&reinterpret_cast<bool(*)(void*)>(wmp_ui::native::lv_obj_is_valid)(modal))
     reinterpret_cast<void(*)(void*)>(wmp_ui::native::lv_obj_del)(modal);
    return;
   }
  }
 }catch(...){return;}
 auto original=original_colour_pick.load();if(original)original(event);
}

extern "C" void unified_material_pick(void*event)noexcept {
 try {
  auto*r=runtime.load();
  if(r&&event&&reinterpret_cast<int(*)(void*)>(0x6979fc)(event)==7){
   const auto index=reinterpret_cast<std::uintptr_t(*)(void*)>(0x697a30)(event);
   // Exact verified stock table: 18 std::string material names.
   if(index>=18)return;
   if(r->stock_picker_gate(reinterpret_cast<void*(*)(void*)>(wmp_ui::native::lv_event_get_target)(event))==1)return;
   const auto&material=reinterpret_cast<const std::string*>(0x38624a8)[index];
   if(r->stock_material_pick(material)){
    auto*modal=r->stock_picker_modal();
    if(modal&&reinterpret_cast<bool(*)(void*)>(wmp_ui::native::lv_obj_is_valid)(modal))
     reinterpret_cast<void(*)(void*)>(wmp_ui::native::lv_obj_del)(modal);
    return;
   }
  }
 }catch(...){return;}
 auto original=original_material_pick.load();if(original)original(event);
}

extern "C" void unified_filament_event(void*event)noexcept {
 try{
  auto*r=runtime.load();
  const int code=event?reinterpret_cast<int(*)(void*)>(wmp_ui::native::lv_event_get_code)(event):0;
  const auto action=event?reinterpret_cast<std::uintptr_t(*)(void*)>(wmp_ui::native::lv_event_get_user_data)(event):0;
  if(r&&code==7&&action==16){
   const int gate=r->stock_picker_gate(reinterpret_cast<void*(*)(void*)>(wmp_ui::native::lv_event_get_target)(event));
   if(gate==1)return;
   if(gate==2){auto*modal=r->stock_picker_modal();r->stock_picker_cancel();
    if(modal&&reinterpret_cast<bool(*)(void*)>(wmp_ui::native::lv_obj_is_valid)(modal))
     reinterpret_cast<void(*)(void*)>(wmp_ui::native::lv_obj_del)(modal);
    return;
   }
  }
  if(r&&r->stock_filament_event(event))return;
  auto original=original_filament_event.load();if(original)original(event);
  if(r&&code==7&&action>=8&&action<=15)
   r->stock_picker_opened(*reinterpret_cast<void*volatile*>(0x3862bc0));
 }catch(...){return;}
}
extern "C" void unified_setup_filament(void*parent)noexcept {
 auto original=original_filament_setup.load();
 if(!original)return;
 original(parent); // Keep vendor sidebar, Settings tabs, styles and widgets.
 try{auto*r=runtime.load();if(r)r->stock_filament_created(parent);}catch(...){}
}
extern "C" void unified_setup_filament_guide(void*)noexcept {
 // Never construct the legacy guide's motion callbacks. The next GUI tick
 // opens the shared Filament page, including a guarded explicit Finish action.
 try{auto*r=runtime.load();if(r)r->calibration_navigation("guide_filament_page");}catch(...){}
}
extern "C" void unified_retired_guide_worker()noexcept {}
extern "C" void unified_filament_guide_event(void*event)noexcept {
 // Also consume callbacks from a guide constructed before hook installation.
 // In particular, Next must not turn off the old head or queue another worker.
 try{auto*r=runtime.load();if(r&&event&&reinterpret_cast<int(*)(void*)>(wmp_ui::native::lv_event_get_code)(event)==7)r->calibration_navigation("guide_filament_page");}catch(...){}
}
extern "C" void unified_preview_event(void*event)noexcept {
 try{
  if(!event)return;
  auto*target=reinterpret_cast<void*(*)(void*)>(wmp_ui::native::lv_event_get_target)(event);
  const auto code=reinterpret_cast<int(*)(void*)>(wmp_ui::native::lv_event_get_code)(event);
  if(preview_event_gate.consume(target,code))return;
  const auto action=reinterpret_cast<std::uintptr_t(*)(void*)>(wmp_ui::native::lv_event_get_user_data)(event);
  auto*before=*reinterpret_cast<void*volatile*>(0x386ef98);
  const bool before_valid=before&&reinterpret_cast<bool(*)(void*)>(wmp_ui::native::lv_obj_is_valid)(before);
  auto original=original_preview_event.load();if(original)original(event);
  if(code==7&&action>=9&&action<=12){
   auto*after=*reinterpret_cast<void*volatile*>(0x386ef98);
   if(after!=before||!before_valid)preview_event_gate.usb_modal(target,after);
  }
 }catch(...){return;}
}
// Legacy unbound async callbacks (including ones queued before installation)
// must not gain authority from whichever preview happens to be current now.
extern "C" void unified_preview_metadata()noexcept {}
struct PreviewMetadataCall {void*origin;std::uint64_t ticket;};
static void scheduled_preview_metadata(void*data)noexcept {
 std::unique_ptr<PreviewMetadataCall> call(static_cast<PreviewMetadataCall*>(data));
 try {
  if(!call)return;
  auto*current=*reinterpret_cast<void*volatile*>(0x386ee38);
  if(!preview_event_gate.metadata_allowed(call->origin,current,call->ticket))return;
  auto original=original_preview_metadata.load();if(original)original();
 }catch(...){}
}
extern "C" void unified_schedule_preview_metadata()noexcept {
 try {
  const auto origin=preview_event_gate.scheduled_origin();if(!origin.ticket)return;
  std::unique_ptr<PreviewMetadataCall> call(new PreviewMetadataCall{origin.content,origin.ticket});
  wmp_ui::native::queue_stock_async(reinterpret_cast<int(*)(void(*)(void*),void*)>(wmp_ui::native::lv_async_call),&scheduled_preview_metadata,std::move(call));
 }catch(...){}
}
extern "C" void unified_loading_popup(std::string text)noexcept {
 try {
  if(wmp_ui::native::StockPreviewLoadingScope::suppress())return;
  auto original=original_loading_popup.load();if(original)original(std::move(text));
 }catch(...){}
}
extern "C" void unified_draw_preview(void*parent)noexcept {
 try {
  auto*r=runtime.load();auto original=original_preview.load();if(!original)return;
  const bool usb=*reinterpret_cast<const unsigned char*>(0xe643270)!=0;
  const bool managed=r!=nullptr;
  if(managed){
   const auto path=*reinterpret_cast<const std::string*>(0xe643278);
   const bool leveling=*reinterpret_cast<const unsigned char*>(0x384ea58)!=0;
   const bool timelapse=*reinterpret_cast<const unsigned char*>(0x386ee09)!=0;
   const bool available=*reinterpret_cast<const unsigned char*>(0x386ea54)!=0;
   if(path.size()>1024||!(usb?r->prepare_usb_preview(path):r->prepare_stock_preview(path,leveling,timelapse,available)))return;
  }
  preview_event_gate.begin(parent,managed);
  {wmp_ui::native::StockPreviewLoadingScope loading(managed);
   original(parent); // Preserve the actual stock preview and surrounding page.
  }
  auto widgets=wmp_ui::native::StockPreviewInventory::capture();
  preview_event_gate.finish(widgets.content);
  if(managed){
   const auto&white=reinterpret_cast<const std::string*>(0x38626e8)[0];
   if(usb)r->usb_preview_created(widgets);else r->stock_preview_created(widgets,white);
  }
 }catch(...){preview_event_gate.finish(nullptr);}
}

extern "C" void unified_page_to(const char*name)noexcept {
 try {reprint_gate.invalidate();auto*r=runtime.load();
  if(r&&r->identification_blocks_navigation())return;
  if(r&&r->onboarding_file_navigation(name))return;
  if(r&&r->nozzle_navigation(name))return;
  if(wmp_ui::native::stock_probe_page(name)){if(r)r->open_probe_editor();return;}
  // Calibration while a run is still out reopens that run's page.
  if(r&&name&&std::strcmp(name,"auto_check_prepare_page")==0&&r->calibration_run_open())name="auto_checking_page";
  if(r&&r->calibration_navigation(name))return;
  if(r&&name&&(std::strcmp(name,"filament_page")==0||wmp_ui::native::stock_filament_service_page(name))){r->request(7);return;}
  if(r&&r->active())r->request(0);
  if(r)r->print_preparation_navigation(name);
  video_page_destination.store(name&&std::strcmp(name,"camera_page")==0);
  auto original=original_page.load();if(original)original(name);
  if(r&&name&&std::strcmp(name,"auto_check_prepare_page")==0){r->install_tramming_row();r->install_bed_temperature();}
  if(r&&name&&std::strcmp(name,"move_page")==0)r->install_raise_bed();
 }catch(...){}
}
extern "C" void unified_main_event(void*event)noexcept {
 try {auto*r=runtime.load();
  if(r&&event){auto code=reinterpret_cast<int(*)(void*)>(0x6979fc)(event);
   auto data=reinterpret_cast<std::uintptr_t(*)(void*)>(0x697a30)(event);
   // Exact stock Main callback: 1..4 open physical heater panels, 7 opens
   // Filament. The middle print action reaches this callback before stock
   // selects a Pause or Resume path using its cached print state.
   if(code==7&&((data>=1&&data<=4)||data==7)){r->request(int(data));return;}
   if(code==7&&data==11&&r->pause_filament_change())return;
  }
  auto original=original_main_event.load();if(original)original(event);
 }catch(...){}
}
