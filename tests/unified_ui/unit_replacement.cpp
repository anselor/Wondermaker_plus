#include "native/ace_adoption.hpp"
#include <cassert>
using namespace wmp_ui;
using namespace wmp_ui::native;
int main(){
 const Json old_id={{"adapter","test"},{"device","old"},{"location","usb"}},new_id={{"adapter","test"},{"device","new"},{"location","usb"}};
 Json data={{"owner","openace"},{"session","session"},{"revision","rev"},{"fresh",true},{"job",{{"state","idle"}}},
  {"capabilities",{{"accept_replacement",true}}},{"unit_identity_persistence","saved"},
  {"units",Json::array({{{"id","ace0"},{"name","Front ACE"},{"accepted_identity",old_id},{"observed_identity",new_id},{"accept_context",std::string(64,'a')}}})}};
 AceAdoption review;assert(review.begin_replacement(data,"ace0"));assert(review.can_confirm(data));
 for(const auto*field:{"fresh","session","revision","capability","identity","context","job"}){
  auto changed=data;
  if(std::string(field)=="fresh")changed["fresh"]=false;
  else if(std::string(field)=="capability")changed["capabilities"]["accept_replacement"]=false;
  else if(std::string(field)=="identity")changed["units"][0]["observed_identity"]["device"]="other";
  else if(std::string(field)=="context")changed["units"][0]["accept_context"]=std::string(64,'b');
  else if(std::string(field)=="job")changed["job"]["state"]="paused";
  else changed[field]="other";
  assert(!review.can_confirm(changed));
 }
 review.confirmed({"7","pending","Waiting for identity readback"});assert(review.pending()&&!review.can_confirm(data));
 assert(review.operation()["action"]=="accept_replacement");assert(!review.begin_replacement(data,"ace0"));
 data["receipts"]["7"]={{"owner","openace"},{"session","session"},{"action","accept_replacement"},{"state","complete"}};
 review.observe(data);assert(review.pending()); // Reply alone is not replacement evidence.
 data["units"][0]["accepted_identity"]=new_id;data["units"][0]["observed_identity"]=nullptr;data["units"][0]["accept_context"]=nullptr;
 data["unit_identity_persistence"]="failed";review.observe(data);assert(review.pending());
 data["unit_identity_persistence"]="saved";data["units"][0]["observed_identity"]={{"device","third"}};
 review.observe(data);assert(review.pending());
 data["units"][0]["observed_identity"]=nullptr;review.observe(data);
 assert(!review.pending()&&review.operation()["state"]=="complete");
 assert(!review.can_confirm(data)); // Completion never resubmits acceptance.
 auto editor=data;
 editor["openace_editor_revision"]=9;
 editor["openace_editor"]={{"units",{{"ace0",{{"replacement",true},{"observed_device","spare"}}}}}};
 AceAdoption rebuild_review;
 assert(rebuild_review.begin_replacement(editor,"ace0"));
 assert(rebuild_review.can_confirm(editor));
 auto changed_editor=editor;
 changed_editor["openace_editor_revision"]=10;
 assert(!rebuild_review.can_confirm(changed_editor));
 changed_editor=editor;
 changed_editor["openace_editor"]["units"]["ace0"]["observed_device"]="different spare";
 assert(!rebuild_review.can_confirm(changed_editor));

}
