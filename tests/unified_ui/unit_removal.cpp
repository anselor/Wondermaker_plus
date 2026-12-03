#include "openace_backend.hpp"
#include "native/ace_unit_preview.hpp"
#include <cassert>

using namespace wmp_ui;
int main(){
 native::AceUnitPreview edit;
 Json unit={{"id","ace0"},{"name","ACE"},{"accepted_identity","usb-a"}};
 Json view={{"owner","openace"},{"fresh",true},{"session","before"},{"revision","original"},
  {"job",{{"state","idle"}}},{"units",Json::array({unit})}};
 assert(edit.begin(view,"ace0"));
 view["revision"]="unrelated";
 assert(edit.rename(view,"Dry materials"));
 auto restarted=view;restarted["session"]="after";
 assert(!edit.valid(restarted)&&!edit.can_refresh(restarted));
 view["units"][0]["accepted_identity"]="usb-b";
 assert(!edit.valid(view));
 wmp_openace::UiChannel channel;
 OpenAceBackend backend(channel);
 Json status={{"session_id",4},{"units",Json::array({{{"id","ace0"}},{{"id","ace1"}}})}};
 const Request remove={"remove_unit","rev","openace",{{"unit","ace0"}}};
 backend.update(status,"rev",true);
 assert(backend.submit(remove).state=="refused"&&!channel.take().ticket);
 status["unit_remove_unmap"]=true;
 backend.update(status,"rev",true);
 assert(backend.submit(remove).state=="pending");
 auto queued=channel.take();
 assert(queued.command=="OPENACE_UNIT_REMOVE UNIT=\"ace0\" UNMAP=1");
 assert(queued.request==Json({{"action","unit_remove"},{"unit","ace0"},{"unmap",true}}));
 channel.settle(queued.ticket);
 status["units"].erase(0);
 backend.update(status,"rev",true);
 assert(backend.submit(remove).state=="refused"&&!channel.take().ticket);
}
