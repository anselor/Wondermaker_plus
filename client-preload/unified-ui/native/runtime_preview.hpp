// SPDX-License-Identifier: GPL-3.0-or-later
// Runtime print start preview: stock and USB previews, metadata and thumbnails.
#pragma once
#include "runtime.hpp"
namespace wmp_ui { namespace native {
inline bool Runtime::prepare_usb_preview(const std::string&path){
 if(!usb_worker_||!preview_path(path))return false;
 const auto old=app_.operation();if(!mode_of(*stock_snapshot()).standalone()&&(old.value("state","")=="pending"||old.value("delivery_pending",false)))return false;
 stock_preview_.close();usb_preview_.close();temperature_keypad_.close();text_keyboard_.close();filament_procedure_.close();filament_refusal_notice_.close();stock_picker_.close();native_preview_session_=false;pending_preview_.clear();
 {std::lock_guard<std::mutex>lock(mutex_);selected_file_.clear();}
 preview_details_needed_.store(true);
 usb_path_=path;usb_origin_++;
 usb_error_=Json::object();
 if(!usb_worker_->inspect(usb_origin_,usb_root_,path)){
  usb_error_=usb_worker_->unresolved();
  if(usb_error_.empty())usb_error_={{"state","refused"},{"message","Another USB operation is unresolved. Close this preview and check its destination."}};
  else if(usb_error_.value("state","")!="unknown"){usb_error_["state"]="refused";usb_error_["message"]="A previous copy is still running. Reopen this preview to check it.";}
 }
 return true;
}
inline bool Runtime::prepare_stock_preview(const std::string&path,bool leveling,bool timelapse,bool available){
 const bool reprint=path==reprint_path_;reprint_path_.clear();
 if(!preview_path(path))return false;
 // Setup opens even while an earlier operation is unresolved; App keeps
 // Start disabled until it settles.
 const auto old=app_.operation();
 usb_preview_.close();
 native_previous_operation_=old.value("id","");
 stock_preview_.close();close();temperature_keypad_.close();text_keyboard_.close();filament_procedure_.close();filament_refusal_notice_.close();stock_picker_.close();
 {std::lock_guard<std::mutex>lock(mutex_);selected_file_=path;++preview_generation_;selected_options_={{"leveling",leveling},{"timelapse",timelapse},{"available",available}};}
 preview_details_needed_.store(true);
 native_preview_session_=true;pending_preview_=path;pending_options_={{"leveling",leveling},{"timelapse",timelapse},{"available",available}};
 app_.print_options(leveling,timelapse,available);app_.loading_preview(path,reprint);return true;
}
inline bool Runtime::stock_preview_created(const StockPreviewWidgets&widgets,const std::string&white){
 if(!native_preview_session_)return false;
 const bool attached=stock_preview_.attach(widgets,white);if(!attached)pending_preview_.clear();return attached;
}
inline Json Runtime::read_screen_metadata(const std::string&section,const std::string&session,const Json&revision){
 const auto body=http_.get("/printer/wmp/screen/metadata?section="+section+"&session_id="+session+"&revision:int="+revision.dump());
 if(!wmp_openace::ScreenModel::acceptable_payload(body))throw std::runtime_error("Screen metadata exceeds limit");
 auto reply=Json::parse(body).at("result");
 if(reply.at("session_id")!=session||reply.at("section")!=section||reply.at("revision")!=revision||!reply.at("values").is_object())
  throw std::runtime_error("Screen metadata context changed");
 return std::move(reply.at("values"));
}
inline void Runtime::refresh_preview(const std::string&selected,std::uint64_t generation,std::int64_t now,bool subscribed){
 {std::lock_guard<std::mutex>lock(mutex_);if(selected!=selected_file_||generation!=preview_generation_)return;
  if(selected==metadata_path_&&generation==metadata_generation_&&(subscribed||now-metadata_at_<5000))return;}
 auto&transport=preview_http_?*preview_http_:http_;Json metadata=Json::object(),thumbnail=Json::object();std::string error,root;
 bool inspect=false,inspect_ace=false;{
  std::lock_guard<std::mutex>lock(mutex_);
  const auto mode=mode_of(status_.data());
  inspect=mode.standalone()&&status_.data().value("print_material_confirmation_protocol",0)==1;
  inspect_ace=mode.openace();
 }
 try{auto reply=transport.get(metadata_query(selected));if(!wmp_openace::ScreenModel::acceptable_payload(reply))throw std::runtime_error("Status reply is too large");metadata=Json::parse(reply).at("result");(void)preview_file(selected,metadata,"",true);}
 catch(...){error="File metadata unavailable";}
 try{auto roots=Json::parse(transport.get("/server/files/roots")).at("result");if(roots.is_array()&&roots.size()<32)for(const auto&entry:roots)if(entry.value("name","")=="gcodes")root=entry.at("path").get<std::string>();}catch(...){}
 if(inspect){
  bool inspect_usage=true,manual_presets=false;Json metadata_revision;
  if(error.empty()){
   const auto file=preview_file(selected,metadata,"",true);
   const auto& identity=file.at("file_identity");
   const bool identified=identity.at("size").is_number_integer()&&identity.at("modified").is_number();
   const bool has_rows=!file.at("sliced").empty();
   manual_presets=identified&&has_rows;
   if(file.at("usage_known").get<bool>())metadata_revision=validated_print_file_revision(root,selected,metadata);
   // Usage metadata can describe presets rather than executable tools.
   // Check the local Orca header/footer even when Moonraker has usage.
   inspect_usage=!root.empty()||!identified||!has_rows||!file.at("usage_known").get<bool>();
  }
  if(inspect_usage&&(!manual_presets||!root.empty()))try{
   if(root.empty())throw std::runtime_error("G-code directory unavailable; reopen this file after reconnecting");
   auto current=[this,selected,generation]{
    std::lock_guard<std::mutex>lock(mutex_);
    return selected==selected_file_&&generation==preview_generation_;
   };
   inspected_metadata_=inspect_file_tools(root,selected,current,inspected_metadata_,3,metadata_revision);
   metadata=inspected_preview_metadata(metadata,inspected_metadata_);
   error.clear();
  }catch(const NoExplicitPreviewTool&e){
   // Older files can still present their known presets for manual mapping.
   if(!manual_presets)error=e.what();
  }catch(const std::exception&e){error=std::string(e.what())+". Review or reslice this file, then reopen it.";}
 }
 // openACE: every two-digit body tool is kept; a tool past openACE's tool
 // count gets its own row reason (openace_tool_rows).
 if(inspect_ace&&error.empty())try{
  if(root.empty())throw std::runtime_error("G-code directory unavailable");
  auto inspected=inspect_file_tools(root,selected,[this,selected,generation]{std::lock_guard<std::mutex>lock(mutex_);return selected==selected_file_&&generation==preview_generation_;},inspected_metadata_,99);
  const auto modified=metadata.value("modified",Json());
  if(metadata.value("size",Json())!=inspected.at("size")||!modified.is_number()||
     std::abs(modified.get<double>()-inspected.at("modified").get<double>())>0.000001)
   throw std::runtime_error("Print file changed before tool inspection");
  metadata["wmp_used_tools"]=inspected.at("wmp_used_tools");
  inspected_metadata_=std::move(inspected);
 }catch(const std::exception&e){error=std::string(e.what())+". Review this file before printing.";}
 if(error.empty()&&metadata.is_object()){
  metadata["wmp_observed_file_revision"]=validated_print_file_revision(root,selected,metadata);
  if(!root.empty())try{thumbnail=thumbnails_.load(root,selected,metadata);}catch(...){}
 }

 std::lock_guard<std::mutex>lock(mutex_);if(selected!=selected_file_||generation!=preview_generation_)return;
 metadata_path_=selected;metadata_generation_=generation;metadata_at_=now;metadata_=std::move(metadata);metadata_error_=error;thumbnail_=std::move(thumbnail);
}
inline std::string Runtime::paused_swap_job(const Json&snapshot){
 if(!snapshot.is_object()||!snapshot.value("fresh",false)||!mode_of(snapshot).openace())return {};
 const auto job=snapshot.value("job",Json::object());
 if(job.value("state","")!="printing")return {};
 const auto progress=snapshot.value("openace_progress",Json::object());
 const auto operation=progress.value("operation",Json());
 if(!operation.is_object()||!operation.value("result",Json(false)).is_null())return {};
 const auto kind=operation.value("kind","");
 return kind=="select"||kind=="unload"?job.value("id",""):"";
}
inline void Runtime::submit_usb_copy()try{
 if(!usb_worker_||!usb_preview_.active())return;
 const auto data_view=stock_snapshot();const auto&data=*data_view;const auto source=usb_worker_->result(usb_origin_);
 if(source.value("state","")!="ready")return;
 std::random_device random;std::string nonce;const char*hex="0123456789abcdef";
 for(unsigned n=0;n<16;++n){auto value=random()&255;nonce+=hex[value>>4];nonce+=hex[value&15];}
 if(!usb_worker_->submit(usb_origin_,data,usb_path_,nonce,source.at("size").get<std::int64_t>()))usb_error_={{"state","refused"},{"message","Copy was not queued. Close this preview and select the USB file again."}};
}
catch(...){usb_error_={{"state","refused"},{"message","Copy could not be queued. Close and reopen this preview."}};}
inline void Runtime::update_usb_preview(){
 if(!usb_worker_||!usb_preview_.active())return;
 const auto result=usb_error_.empty()?usb_worker_->result(usb_origin_):usb_error_;
 const auto state=result.value("state","");
 usb_preview_.update(result,state=="ready"||state=="copied");
}
inline void Runtime::update_stock_preview(){
 preview_details_needed_.store(stock_preview_.active()||usb_preview_.active());
 if(!native_preview_session_)return;
 // A closed preview only retains ownership while its submission receipt is
 // unresolved. Otherwise it must stop updating the shared controller behind
 // subsequent stock pages or another workflow.
 const auto previous=app_.operation();
 if(!stock_preview_.active()&&previous.value("state","")!="pending"&&!previous.value("delivery_pending",false)){
  native_preview_session_=false;pending_preview_.clear();
  // Retire worker-side file polling too. Otherwise a closed preview keeps
  // issuing metadata/roots requests every five seconds during head control.
  {std::lock_guard<std::mutex>lock(mutex_);selected_file_.clear();}
  return;
 }
 Json data,raw;
 {
  std::lock_guard<std::mutex> lock(mutex_);
  // File notifications advance the selection generation on the status worker.
  if(!status_.data().is_object()||status_.data().value("preview_generation",std::uint64_t(0))!=preview_generation_)return;
  const auto now=ui_.now_ms();
  const bool fresh=status_.fresh(now);
  // A pending delivery can change on its own channel between status messages.
  // Keep reading its evidence until the operation settles.
  if(status_.publication()!=preview_app_publication_||fresh!=preview_app_fresh_||
     !pending_preview_.empty()||previous.value("state","")=="pending"||previous.value("delivery_pending",false)){
   data=status_.data();data["fresh"]=fresh;raw=status_.raw();
   preview_app_publication_=status_.publication();preview_app_fresh_=fresh;
  }
 }
 if(data.is_object()){
  native_backend_.owner(data.value("owner","unknown"));backend_.update(raw,data.value("revision",""),data.at("fresh").get<bool>());
  reconcile(data,channel_.latest());app_.update(data);
 }
 if(stock_preview_.active()&&!pending_preview_.empty())for(const auto&file:data.value("files",Json::array()))if(file.value("id","")==pending_preview_&&!file.value("metadata_loading",false)){
  app_.event("file:"+pending_preview_);pending_preview_.clear();break;
 }
 const auto op=app_.operation();
 const bool new_start=op.value("id","")!=native_previous_operation_&&op.value("action","")=="start_print";
 if(new_start&&op.value("state","")=="pending"&&data.is_object()&&mode_of(data).standalone()&&stock_preview_.active()&&stock_){
  // Admission/file processing belongs on Home's shared progress surface.
  // Preserve the in-flight receipt; navigation never dispatches a second start.
  stock_preview_.close();pending_preview_.clear();print_preparation_.navigation("main_page");stock_("main_page");
 }else if(new_start&&op.value("state","")=="complete"){stock_preview_.close();pending_preview_.clear();}
 else stock_preview_.tick(true);
 preview_details_needed_.store(stock_preview_.active()||usb_preview_.active());
}
}}
