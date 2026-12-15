// SPDX-License-Identifier: GPL-3.0-or-later
// Runtime status intake (poll and subscription), status snapshot and operation reconciliation.
#pragma once
#include "runtime.hpp"
namespace wmp_ui { namespace native {
inline void Runtime::worker_step(std::int64_t now)noexcept {
 auto&diagnostics=wmp_openace::screen_diagnostics();int poll_stage=0;const auto poll_started=ui_.now_ms();
 // WM-76 timing only: whole poll, query, decode+projection, delivery.
 std::uint64_t perf_poll_at=0,perf_mark=0;
 struct PollTime{std::uint64_t&at;~PollTime(){if(at)perf_add(Perf::worker_poll,perf_now_us()-at);}}poll_time{perf_poll_at};
 try {
  const bool material_visible=filament_details_needed_.load();
  const bool ace_details=material_visible||preview_details_needed_.load();
  channel_.set_management_open(ace_details);
  if(!(feed_&&MoonrakerStatusFeed::supported(objects_))&&now-last_poll_<(idle_poll_&&!filament_details_needed_.load()?1000:700))return;
  last_poll_=now;poll_stage=1;diagnostics.status_polls.fetch_add(1);
  perf_poll_at=perf_now_us();perf_mark=perf_poll_at;
  // Object discovery is configuration, not live telemetry. Refresh after
  // schema/ownership changes; retry discovery periodically until a ready
  // helper session binds the configuration. Never renew status here.
  const bool discovered=objects_.empty()||discovery_at_<0||now<discovery_at_||(!discovery_bound_&&now-discovery_at_>=30000);
  if(discovered){
   auto list=Json::parse(http_.get("/printer/objects/list"));auto objects=list.at("result").at("objects");
   if(!objects.is_array()||objects.empty()||objects.size()>1024)throw std::runtime_error("Invalid printer object list");
   for(const auto&object:objects)if(!object.is_string()||object.get<std::string>().size()>256)throw std::runtime_error("Invalid printer object name");
   objects_=std::move(objects);discovery_at_=now;
   // A subscription may deliver its initial snapshot on a later worker tick.
   // Keep rediscovery pending until that snapshot passes ownership checks.
   discovery_pending_=true;
  }
  const auto&objects=objects_;
  bool present=std::find(objects.begin(),objects.end(),"openace")!=objects.end();
  const bool subscribed=feed_&&MoonrakerStatusFeed::supported(objects);
  const bool ace_v1=present&&subscribed&&std::find(objects.begin(),objects.end(),"openace_ui")!=objects.end();
  const bool compact_ace=present&&!ace_v1&&OpenAceScreenPoll::supported(objects);
  const bool editor_supported=ace_v1&&std::find(objects.begin(),objects.end(),"openace_editor")!=objects.end();
  const bool editor_demand=editor_supported&&ace_editor_needed_.load();
  const bool editor_demand_changed=editor_demand!=previous_editor_demand_;
  const bool compact_receipts=!subscribed&&idle_poll_&&!receipt_cache_.empty()&&material_poll_.bound();
  bool heat_or_heartbeat=false;
  Json polled_status;
  Json&status=subscribed?subscription_status_:polled_status;
  std::int64_t received_at;
  if(subscribed){
   poll_stage=2;
   if(!feed_->step(objects,now))return;
   const auto&view=feed_->view();
   if(!view.fresh(ui_.now_ms()))throw std::runtime_error("Screen observation expired");
   received_at=view.received_at();
   // Publish from the validated subscription before optional UI metadata reads.
   if(received_at!=subscription_receipt_)
    publish_subscribed_case_light_status(view.status(),received_at,case_light_status_sink());
   // A plain CANCEL_PRINT settles through print_stats, even if enriching
   // an unrelated filament or preview snapshot fails during the transition.
   if(cancel_worker_&&received_at!=subscription_receipt_){
    const auto&live=view.status();
    if(live.contains("print_stats")&&live.value("webhooks",Json::object()).value("state","")=="ready")
     cancel_worker_->observe_subscribed_print_state(live.at("print_stats"),live.at("wmp_screen").at("session_id").get<std::string>());
   }
   // File events can arrive between status deltas. Advance the generation
   // before projecting or starting a lookup so older in-flight reads expire.
   const bool file_event=feed_->take_files_changed()||view.epoch()!=preview_feed_epoch_;
   preview_feed_epoch_=view.epoch();
   if(file_event){
    std::lock_guard<std::mutex> lock(mutex_);
    if(!selected_file_.empty())++preview_generation_;
   }
   const bool reusable_inventory=!present||ace_v1||
    (compact_ace&&view.status().at("openace_live").contains("tag_revision"));
   heat_or_heartbeat=status.is_object()&&!file_event&&!editor_demand_changed&&previous_details_==ace_details&&previous_material_visible_==material_visible&&
    (!ace_details||reusable_inventory)&&(!material_visible||!review_session_.empty())&&heater_fields_only(view.dirty());
   const bool demand_changed=previous_details_!=ace_details||previous_material_visible_!=material_visible||editor_demand_changed;
   previous_material_visible_=material_visible;
   previous_details_=ace_details;
   previous_editor_demand_=editor_demand;
   const bool changed=feed_->take_dirty();
   if(!file_event&&!changed&&!demand_changed&&received_at==subscription_receipt_)return;
   const auto&retained=view.status();
   const auto&screen=retained.at("wmp_screen");
   if(heat_or_heartbeat){
    auto&helper=status.at("wm_material");
    helper["observed_ms"]=screen.at("observed_ms");
    helper["state_revision"]=screen.at("state_revision");
    if(changed){
     for(const auto*heater:{"extruder","extruder1","extruder2","extruder3"}){
      if(retained.contains(heater))status.at(heater)=retained.at(heater);
     }
    }
   }else{
    const auto session=screen.at("session_id").get<std::string>();
    const auto revision=screen.at("metadata_revisions").at("core");
    if(core_session_!=session||core_revision_!=revision){
     core_values_=read_screen_metadata("core",session,revision);
     core_session_=session;
     core_revision_=revision;
    }
    status=Json::object();
    for(auto obj=retained.begin();obj!=retained.end();++obj)if(obj.key()!="wmp_screen")status[obj.key()]=obj.value();
    if(ace_v1){
     const auto&ace_ui=retained.at("openace_ui");
     status["openace"]=openace_ui_projection(ace_ui);
     if(ace_ui.contains("unclaimed_candidates"))
      status["openace_unclaimed_candidates"]=ace_ui.at("unclaimed_candidates");
     if(editor_supported){
      status["openace_editor_supported"]=true;
      const auto revision=ace_ui.value("editor_revision",Json());
      const auto&session=ace_ui.at("session");
      if(!editor_demand||editor_cache_.value("session",Json())!=session||
         editor_cache_.value("revision",Json())!=revision)editor_cache_=Json::object();
      if(!editor_demand)editor_attempt_=Json();
      const Json editor_context={session,revision};
      if(editor_demand&&revision.is_number_integer()&&editor_attempt_!=editor_context){
       editor_attempt_=editor_context;
       // Each new editor context gets one read. A stale reply never
       // replaces the current state. Reopening or a revision change retries.
       try{
        const auto response=http_.get("/printer/objects/query?openace_editor");
        if(!wmp_openace::ScreenModel::acceptable_payload(response))throw std::runtime_error("openACE editor exceeds limit");
        auto details=Json::parse(response).at("result").at("status").at("openace_editor");
        if(details.value("schema",Json())==Json(1)&&details.value("session",Json())==session&&
           details.value("revision",Json())==revision&&details.value("units",Json()).is_object()&&
           details.value("heads",Json()).is_object()&&details.value("candidates",Json()).is_array()&&
           details.value("tools",Json()).is_object())editor_cache_=std::move(details);
       }catch(...){}
      }
      status["openace_editor_revision"]=revision;
      if(editor_demand&&!editor_cache_.empty()){
       status["openace_editor"]=editor_cache_;
       status["openace"]["editor"]=editor_cache_;
      }
     }else{editor_cache_=Json::object();editor_attempt_=Json();}
     status.erase("openace_ui");
    }else if(present&&!compact_ace){
     auto&legacy=status.at("openace");
     for(auto field=legacy.begin();field!=legacy.end();){
      if(field.value().is_null()&&field.key()!="operation"&&field.key()!="job")
       field=legacy.erase(field);
      else ++field;
     }
    }

    status["wm_material"]=core_values_;
    auto&helper=status.at("wm_material");
    for(auto field=screen.begin();field!=screen.end();++field){
     const auto&name=field.key();
     if(screen_maintenance_field(status,name,field.value())){
     }else if(name=="case_light")status["wmp_case_light"]=field.value();
     else if(name=="door_1"||name=="door_2"){
      if(!field.value().is_null())status["gcode_button Door_button"+name.substr(4)]["state"]=field.value();
     }else helper[name]=field.value();
    }
   }
   subscription_receipt_=received_at;
  }else{
  std::string query="/printer/objects/query?webhooks=state&print_stats=state,filename&toolhead=extruder";
  for(const auto&key:{"extruder","extruder1","extruder2","extruder3"})if(std::find(objects.begin(),objects.end(),key)!=objects.end())query+="&"+std::string(key)+"=temperature,target,can_extrude";
  if(std::find(objects.begin(),objects.end(),"wm_material")!=objects.end()){
   auto material_query=material_poll_.bound()?(compact_receipts?MaterialPoll::compact_query():MaterialPoll::live_query()):MaterialPoll::initial_query();
   query+="&"+(present?MaterialPoll::with_openace(material_query):material_query);
  }
  if(std::find(objects.begin(),objects.end(),"wmp_case_light")!=objects.end())query+="&wmp_case_light=enabled,policy_version,attention_enabled";
  if(std::find(objects.begin(),objects.end(),"wmp_attention")!=objects.end())query+="&wmp_attention";
  if(std::find(objects.begin(),objects.end(),"configfile")!=objects.end())query+="&configfile=save_config_pending,save_config_pending_items";
  for(const auto*door:{"gcode_button Door_button1","gcode_button Door_button2"})
   if(std::find(objects.begin(),objects.end(),door)!=objects.end())query+="&gcode_button%20"+std::string(door+13)+"=state";
  if(!present){
   if(std::find(objects.begin(),objects.end(),"virtual_sdcard")!=objects.end())query+="&virtual_sdcard=is_active";
   if(std::find(objects.begin(),objects.end(),"pause_resume")!=objects.end())query+="&pause_resume=is_paused";
  }
  if(!present&&std::find(objects.begin(),objects.end(),"gcode_macro WMP_EXTRUDER_STEP")!=objects.end())query+="&gcode_macro%20WMP_EXTRUDER_STEP";
  if(std::find(objects.begin(),objects.end(),"wmp_recovery")!=objects.end())query+="&wmp_recovery";
  if(present)query+="&"+std::string(compact_ace?OpenAceScreenPoll::query():openace_status_query());
  poll_stage=2;const auto query_at=ui_.now_ms();
  perf_mark=perf_now_us();
  auto body=http_.get(query);received_at=ui_.now_ms();
  perf_add(Perf::worker_query,perf_now_us()-perf_mark);perf_mark=perf_now_us();
  const auto query_ms=received_at-query_at;if(query_ms>diagnostics.status_query_max_ms.load())diagnostics.status_query_max_ms.store(query_ms);
  poll_stage=3;if(!wmp_openace::ScreenModel::acceptable_payload(body))throw std::runtime_error("Status exceeds bounded reply limit");
  status=Json::parse(body).at("result").at("status");
  }
  if(!heat_or_heartbeat){
  if(compact_ace){
   const auto&live=status.at("openace_live");const auto&material=status.at("openace_material_state");
   Json details;
   if((!subscribed&&ace_details)||openace_screen_poll_.needs_metadata(live)){
    const auto response=http_.get("/printer/objects/query?"+std::string(subscribed?openace_screen_configuration_query():openace_status_query()));
    if(!wmp_openace::ScreenModel::acceptable_payload(response))throw std::runtime_error("openACE details exceed bound");
    details=Json::parse(response).at("result").at("status").at("openace");
   }
   status["openace"]=openace_screen_poll_.observe(live,material,details);
   if(subscribed){
    const auto epoch=feed_->view().epoch();
    if(epoch!=inventory_epoch_){inventory_.connect(epoch);inventory_epoch_=epoch;}
    if(!inventory_.observe(epoch,live,ace_details))throw std::runtime_error("Invalid inventory context");
    const auto request=inventory_.request(received_at);
    if(!request.is_null()){
     const auto response=http_.get("/printer/objects/query?"+std::string(openace_inventory_query(live.contains("management_revision"))));
     if(!wmp_openace::ScreenModel::acceptable_payload(response))throw std::runtime_error("Inventory exceeds limit");
     const auto result=Json::parse(response).at("result").at("status");
     const auto&owner=result.at("openace");
     const auto&inventory=owner.at("inventory");
     const auto&identities=owner.at("management").at("identity_settings");
     if(!inventory.is_object()||!identities.is_object())throw std::runtime_error("Invalid openACE inventory details");
     const Json details={{"inventory",inventory},{"management",owner.at("management")}};
     if(!inventory_.accept(request,result.at("openace_live"),details,received_at))
      throw std::runtime_error("Inventory changed during lookup");
    }
    const auto&details=inventory_.inventory();
    auto&owner=status.at("openace");
    if(!details.is_null()){
     owner["inventory"]=details.at("inventory");
     owner["management"]=details.at("management");
    }else if(owner.contains("management")&&owner["management"].contains("identity_settings")){
     // Slot identities can originate from a tag at continuous presence.
     // The configuration snapshot alone cannot establish their current value.
     owner["management"]["add_candidates"]=Json::array();
     auto&identities=owner["management"]["identity_settings"];
     for(auto row=identities.begin();row!=identities.end();){
      if(row.key().find(':')!=std::string::npos)row=identities.erase(row);
      else ++row;
     }
    }
   }
  }else openace_screen_poll_.invalidate();
  if(!subscribed&&status.contains("wm_material")){
   auto&material=status["wm_material"];
   if(compact_receipts){
    const auto matches=[&](const Json&receipt){return material.contains("session_id")&&material.contains("screen_receipt_revision")
      &&receipt.value("session_id",Json())==material.at("session_id")&&receipt.value("screen_receipt_revision",Json())==material.at("screen_receipt_revision");};
    if(!matches(receipt_cache_)){
     const auto response=http_.get("/printer/objects/query?wm_material="+MaterialPoll::receipt_fields());
     if(!wmp_openace::ScreenModel::acceptable_payload(response))throw std::runtime_error("Material receipt response too large");
     receipt_cache_=Json::parse(response).at("result").at("status").at("wm_material");
     if(!matches(receipt_cache_))throw std::runtime_error("Material receipts changed during refresh");
    }
    for(const auto*key:{"filament_operation","toolhead_operation","print_cancel","recovery_retirement"})material[key]=receipt_cache_.at(key);
   }else{
    receipt_cache_=Json::object();
    if(material.value("screen_receipt_revision",Json()).is_number_integer()&&material.value("session_id",Json()).is_string()){
     for(const auto*key:{"session_id","screen_receipt_revision","filament_operation","toolhead_operation","print_cancel","recovery_retirement"})receipt_cache_[key]=material.at(key);
    }
   }
   if(material_poll_.bound()&&material_poll_.needs_configuration(material)){
    const auto config_body=http_.get(MaterialPoll::configuration_query());
    if(!wmp_openace::ScreenModel::acceptable_payload(config_body))throw std::runtime_error("Material configuration exceeds bounded reply limit");
    material_poll_.enrich(material,Json::parse(config_body).at("result").at("status").at("wm_material"));
   }else if(material_poll_.bound())material_poll_.merge(material);
   else material_poll_.bind(material);
  }else material_poll_.invalidate();
  if(material_visible&&status.contains("wm_material")&&status.at("wm_material").value("filament_details_protocol",0)==1){
   // Optional editor enrichment must not erase a successful telemetry read.
   // Never merge old/cross-generation plans, and never renew received_at.
   try{
    auto&base=status.at("wm_material");
    if(subscribed){
     const auto session=base.at("session_id").get<std::string>();
     const auto revision=base.at("metadata_revisions").at("filament");
     if(session!=review_session_||revision!=review_revision_){
      material_details_.bind(base,read_screen_metadata("filament",session,revision),received_at);
      review_session_=session;
      review_revision_=revision;
     }
    }else{
     const bool idle=MaterialPoll::idle(status);
     if(!idle||!material_details_.reusable(base,received_at)){
      material_details_.invalidate();
      const bool compact=base.value("filament_screen_details_protocol",Json())==Json(1);
      const auto details_body=http_.get(compact?"/printer/wmp/filament/screen_details":"/printer/wmp/filament/details");
      if(!wmp_openace::ScreenModel::acceptable_payload(details_body))throw std::runtime_error("Filament details exceed bounded reply limit");
      const auto details=Json::parse(details_body).at("result");
      if(!details.is_object())throw std::runtime_error("Invalid filament details");
      material_details_.bind(base,details,received_at);
     }
    }
    material_details_.merge(base);
   }catch(...){
    material_details_.invalidate();
    review_session_.clear();
    diagnostics.filament_detail_failures.fetch_add(1);
    status["wm_material"]["filament_details_ready"]=false;
    status["wm_material"]["filament_procedures"]=Json::array();
   }
  }
  if(!material_visible){material_details_.invalidate();review_session_.clear();}
  }
  if(!subscribed)publish_case_light_status(status,received_at,case_light_status_sink());
  const Json empty=Json::object();
  if(present&&(!status.contains("openace")||!status.at("openace").is_object()))throw std::runtime_error("openACE unavailable");
  const auto&ace=present?status.at("openace"):empty;
  idle_poll_=material_poll_.bound()&&MaterialPoll::idle(status);
  const auto&helper=status.contains("wm_material")?status.at("wm_material"):empty;
  const auto session=helper.value("session_id",Json()).dump()+"/"+ace.value("session_id",Json()).dump()+"/"+ace.value("screen_lifetime",Json()).dump();
  const auto owner=helper.value("afc_metadata",Json::object()).value("owner","");
  const bool session_changed=!discovery_pending_&&!discovery_session_.empty()&&session!=discovery_session_;
  if(session_changed&&!present&&owner=="standalone"&&helper.value("session_id",Json()).is_string()&&!helper.value("session_id",std::string()).empty()){
   // A coherent new standalone session is not a failed status response.
   // Retire old command evidence, then rediscover and query once in this poll.
   // The recursive pass always discovers, so it cannot enter this branch again.
   worker_.disconnected();worker_.deliver(now);standalone_.invalidate();filament_settings_.invalidate();
   objects_=Json::array();discovery_at_=-1;discovery_bound_=false;last_poll_=now-700;
   worker_step(now);return;
  }
  if(session_changed||
     (owner=="openace"&&!present)||(owner=="standalone"&&present))
   throw std::runtime_error("Printer ownership changed; rediscover objects");
  discovery_session_=session;
  discovery_pending_=false;
  const auto helper_session=helper.value("session_id",Json());
  discovery_bound_=helper_session.is_string()&&!helper_session.get<std::string>().empty()
   &&status.value("webhooks",Json::object()).value("state","")=="ready";
  if(status.value("webhooks",Json::object()).value("state","")!="ready")objects_=Json::array();
  Json normalized;bool incremental=false,display_changed=false;
  std::string selected;std::uint64_t generation;
  {
   std::lock_guard<std::mutex> lock(mutex_);
   selected=selected_file_;generation=preview_generation_;
   if(heat_or_heartbeat&&status_.data().value("fresh",false)){
    // Reuse a preview only after its metadata has reached the published
    // model. A newly selected or invalidated file must rebuild its routes.
    if(selected.empty())incremental=!status_.data().contains("preview_generation");
    else if(selected==metadata_path_&&metadata_generation_==generation&&
            status_.data().value("preview_generation",std::uint64_t(0))==generation){
     const auto&file=status_.data().at("files").at(0);
     incremental=file.value("id","")==selected&&!file.value("metadata_loading",true);
    }
    if(incremental)normalized=status_.data();
   }
  }
  if(incremental){
   // Local workers add their current receipts after projection on every pass.
   // Drop the previous overlay so a replaced ticket cannot survive a heartbeat.
   normalized.erase("receipts");
   for(auto&head:normalized.at("heads")){
    const auto id=head.at("id").get<std::string>();
    const auto heater=id=="h0"?"extruder":"extruder"+id.substr(1);
    if(project_head_heat(head,status.at(heater)))display_changed=true;
   }
  }else{
   // WM-76: full projections only (worker_project also counts heater-only passes).
   const auto full_at=perf_now_us();normalized=project(status,ace,present,"wm-screen-process");perf_add(Perf::worker_full,perf_now_us()-full_at);
  }
  if(subscribed&&!feed_->view().fresh(ui_.now_ms()))throw std::runtime_error("Screen observation expired during enrichment");
  if(!incremental||!worker_.renew_delivery(present,received_at))worker_.observe_status(status,received_at);
  poll_stage=4;
  if(perf_mark)perf_add(Perf::worker_project,perf_now_us()-perf_mark);
  if(!selected.empty()&&!incremental){
   std::lock_guard<std::mutex>metadata_lock(mutex_);
   const bool cached=selected==metadata_path_&&generation==metadata_generation_;
   normalized["preview_generation"]=generation;
   project_preview(normalized,selected,cached?metadata_:Json::object(),cached?metadata_error_:"Loading file metadata");
   normalized["capabilities"]["start_print"]=print_context_ready_&&(present?normalized.value("openace_print_start_protocol",0)==1:normalized.value("print_start_protocol",0)==1);
   normalized["files"][0]["thumbnail"]=cached?thumbnail_:Json::object();
   normalized["files"][0]["metadata_loading"]=!cached;
  }
  if(cancel_resolution_worker_)cancel_resolution_worker_->observe(helper,status.value("webhooks",Json::object()).value("state","")=="ready",heat_or_heartbeat);
  if(cancel_worker_)cancel_worker_->observe(helper,status.value("print_stats",Json::object()),status.value("webhooks",Json::object()).value("state","")=="ready",heat_or_heartbeat,status.value("openace_progress",Json()));
  if(recovery_worker_)recovery_worker_->observe(helper,status.value("webhooks",Json::object()).value("state","")=="ready",heat_or_heartbeat);
  if(resolution_worker_)resolution_worker_->observe(helper,!present&&status.value("webhooks",Json::object()).value("state","")=="ready",heat_or_heartbeat);
  if(retirement_worker_)retirement_worker_->observe(helper,status.value("webhooks",Json::object()).value("state","")=="ready",heat_or_heartbeat);
  if(probe_editor_worker_)probe_editor_worker_->observe(normalized);
  if(usb_worker_)usb_worker_->observe(normalized);
  const bool unchanged_evidence=incremental&&!display_changed&&selected.empty();
  const auto observed=std::chrono::steady_clock::now();
  standalone_.observe(normalized,observed,unchanged_evidence);
  filament_settings_.observe(normalized,observed,unchanged_evidence);
  filament_client_.observe(normalized);
  if(dryer_worker_)dryer_worker_->observe(normalized);
  // Publish evidence before any command wait. The original receipt timestamp
  // still expires normally; a slow POST must not hide a newly received status.
  {std::lock_guard<std::mutex>lock(mutex_);
   const auto gap=received_at-status_.received();if(status_.received()>=0&&gap>diagnostics.status_gap_max_ms.load())diagnostics.status_gap_max_ms.store(gap);
   if(incremental&&!display_changed){
    const auto old=status_.data().find("receipts");const auto current=normalized.find("receipts");
    display_changed=(old!=status_.data().end())!=(current!=normalized.end())||
     (old!=status_.data().end()&&current!=normalized.end()&&*old!=*current);
   }
   if(!incremental||display_changed){
    if(!incremental||!selected.empty())status_.heater_base(0);
    else if(!status_.heater_base())status_.heater_base(status_.publication());
    status_.edit()=std::move(normalized);
    if(!pause_swap_job_.empty()&&pause_swap_job_!=paused_swap_job(status_.data())){
     pause_swap_job_.clear();
     pause_swap_notice_.store(false);
    }
    status_.advance();
   }
   if(!incremental)status_.raw()=ace;
   status_.received(received_at);
  }
  diagnostics.status_received_at.store(received_at);
  poll_stage=5;perf_mark=perf_now_us();worker_.deliver(received_at);
  perf_add(Perf::worker_deliver,perf_now_us()-perf_mark);
  poll_stage=6;
  if(manual_worker_)manual_worker_->notify();
  if(command_worker_)command_worker_->submit(0,[this]{if(!manual_worker_)standalone_.deliver(*command_http_);filament_settings_.deliver(*command_http_);});
  else{if(!manual_worker_)standalone_.deliver(http_);filament_settings_.deliver(http_);}
  // File lookups are background work, never a prerequisite for publishing
  // printer evidence or handling queued commands. Use the result next poll.
  // Recheck selection after command waits/navigation to avoid hidden work.
  {std::lock_guard<std::mutex>lock(mutex_);selected=selected_file_;generation=preview_generation_;}
  if(!selected.empty()){
   bool refresh;{std::lock_guard<std::mutex>lock(mutex_);refresh=selected!=metadata_path_||generation!=metadata_generation_||(!subscribed&&now-metadata_at_>=5000);}
   if(refresh){auto task=[this,selected,generation,now,subscribed]{refresh_preview(selected,generation,now,subscribed);};
    if(preview_worker_)preview_worker_->submit(0,task);else task();}
  }

 }catch(...){
  if(feed_)feed_->disconnect();
  subscription_status_=Json();
  subscription_receipt_=-1;core_session_.clear();review_session_.clear();
  invalidate_case_light_status(case_light_status_sink());
  // Preserve the same fail-closed path for every exception. Record only a
  // fixed transport category, never exception text from backend responses.
  int failure_kind=int(wmp_openace::HttpFailureKind::Other);bool rediscover=true;
  try{throw;}catch(const wmp_openace::HttpFailure&failure){
   failure_kind=int(failure.kind);
   // A transport failure says nothing about the configured object list. Keep
   // that cache so recovery needs one live query, not discovery plus a query.
   // Admission still fails closed below, and the next response must pass the
   // same session/owner validation before it can become fresh.
   if(poll_stage==2&&(failure.kind==wmp_openace::HttpFailureKind::Deadline||
      failure.kind==wmp_openace::HttpFailureKind::Connection||failure.kind==wmp_openace::HttpFailureKind::Io))rediscover=false;
  }catch(...){}
  diagnostics.status_failure_kind.store(failure_kind);
  diagnostics.status_failure_poll_ms.store(ui_.now_ms()-poll_started);
  openace_screen_poll_.invalidate();material_poll_.invalidate();material_details_.invalidate();receipt_cache_=Json::object();idle_poll_=false;
  diagnostics.status_failures.fetch_add(1);diagnostics.status_failure_stage.store(poll_stage);diagnostics.status_failure_at.store(ui_.now_ms());
  // Consume any queued legacy command against disconnected evidence. It must
  // become NotSent now, never wait to dispatch after status returns.
  worker_.disconnected();worker_.deliver(now);standalone_.invalidate();filament_settings_.invalidate();
  if(cancel_resolution_worker_)cancel_resolution_worker_->observe(Json::object(),false);
  if(probe_editor_worker_)probe_editor_worker_->observe(Json{{"fresh",false}});
  if(cancel_worker_)cancel_worker_->observe(Json::object(),Json::object(),false);
  editor_cache_=Json::object();editor_attempt_=Json();previous_editor_demand_=false;
  if(recovery_worker_)recovery_worker_->observe(Json::object(),false);
  if(resolution_worker_)resolution_worker_->observe(Json::object(),false);
  if(retirement_worker_)retirement_worker_->observe(Json::object(),false);
  {
   std::lock_guard<std::mutex>lock(mutex_);pause_swap_job_.clear();pause_swap_notice_.store(false);
   if(!status_.data().is_object()||status_.data().value("fresh",false)){status_.edit()["fresh"]=false;status_.heater_base(0);status_.advance();}
  }
  if(rediscover){objects_=Json::array();discovery_at_=-1;}
 }
}
inline const Json&Runtime::gui_snapshot(){
 std::lock_guard<std::mutex>lock(mutex_);return gui_status_.observe(status_,ui_.now_ms());
}
inline StatusSnapshot Runtime::stock_snapshot(){
 std::lock_guard<std::mutex>lock(mutex_);
 return status_.snapshot(ui_.now_ms(),status_.data().is_object()?calibration_cancel_fields_locked(status_.data()):Json::object());
}
inline void Runtime::reconcile(Json&out,const std::shared_ptr<const wmp_openace::UiSnapshot>&snapshot){
 reconcile_operation(out,snapshot,app_.operation());
}
inline void Runtime::reconcile_operation(Json&out,const std::shared_ptr<const wmp_openace::UiSnapshot>&snapshot,const Json&op){
 if(op.empty())return;
 if(op.value("action","")=="adopt_atomic"){
  const auto request=op.value("arguments",Json::object()).value("mapping",Json::object());
  auto result=AceAdoption::atomic_readback(out,request);
  if(result.is_null()&&snapshot&&op.value("id","")==std::to_string(snapshot->delivery.ticket)){
   if(snapshot->delivery.outcome==wmp_openace::Delivery::NotSent||snapshot->delivery.outcome==wmp_openace::Delivery::Refused)
    result={{"state","refused"},{"message",snapshot->delivery_message}};
   else if(snapshot->delivery.outcome==wmp_openace::Delivery::Unknown)
    result={{"state","unknown"},{"message","Adoption outcome unconfirmed. Check unit status."}};
  }
  if(result.is_object()){
   result.update({{"owner",out.at("owner")},{"session",out.at("session")},{"action","adopt_atomic"}});
   out["receipts"][op.at("id").get<std::string>()]=result;
  }
  return;
 }
 if(!snapshot)return;
 const bool mapping_save=op.value("action","")=="save_assignments";
 const bool matching_delivery=op.value("id","")==std::to_string(snapshot->delivery.ticket);
 if(mapping_save){
  const auto&request=op.at("arguments").at("mapping");
  auto result=tool_map_readback(out,request);
  const auto record=out.value("tool_map_operation",Json::object());
  const bool explicit_unknown=record.value("id","")==request.value("id","")&&
   record.value("session","")==request.value("session","")&&record.value("request",Json())==request.value("edit",Json())&&
   record.value("state","")=="unknown";
  const bool refused_delivery=matching_delivery&&(snapshot->delivery.outcome==wmp_openace::Delivery::NotSent||
   snapshot->delivery.outcome==wmp_openace::Delivery::Refused);
  if(result.value("state","")=="unknown"&&!explicit_unknown){
   if(refused_delivery)result={{"state","refused"},{"message",snapshot->delivery_message}};
   else if(ui_.now_ms()<op.value("readback_deadline",std::int64_t(0)))
    result={{"state","pending"},{"message","Waiting for slot assignments to be confirmed."}};
  }
  out["receipts"][op.value("id","")]={{"owner",out["owner"]},{"session",out["session"]},
   {"action","save_assignments"},{"state",result.at("state")},{"message",result.at("message")}};
  return;
 }
 if(!matching_delivery)return;
 std::string state="pending";
 if(snapshot->delivery.outcome==wmp_openace::Delivery::NotSent||
    snapshot->delivery.outcome==wmp_openace::Delivery::Refused)state="refused";
 else if(snapshot->delivery.outcome==wmp_openace::Delivery::Unknown)state="unknown";
 else if(snapshot->delivery.outcome==wmp_openace::Delivery::Replied&&snapshot->status_generation>snapshot->delivery.status_generation){
  auto action=op.value("action","");
  if(action=="save_identity"||action=="save_unit")state="complete"; // App additionally requires exact config readback.
  if(action=="adopt")for(const auto&unit:out["units"])if(unit.value("id","")==op.at("arguments").value("logical_name",""))state="complete";
 }
 if(op.value("action","")=="remove_unit"&&snapshot->status_generation>snapshot->delivery.status_generation&&state!="refused"){
  const auto unit=op.at("arguments").value("unit","");
  state="complete";
  for(const auto&row:out.value("units",Json::array()))if(row.value("id","")==unit){state="refused";break;}
  const auto message=state=="complete"?"ACE unit removed.":
   snapshot->delivery_message.empty()?"ACE unit is still registered. Review the current slots before retrying.":snapshot->delivery_message;
  out["receipts"][op.value("id","")]={{"owner",out["owner"]},{"session",out["session"]},{"action","remove_unit"},{"state",state},{"message",message}};return;
 }
 if(op.value("action","")=="remove_unit"&&state=="unknown")state="pending";
 out["receipts"][op.value("id","")]={{"owner",out["owner"]},{"session",out["session"]},{"action",op.value("action","")},{"state",state},{"message",snapshot->delivery_message}};
}
}}
