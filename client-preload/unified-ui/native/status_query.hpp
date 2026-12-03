// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace wmp_ui { namespace native {
// Keep the runtime poll and the transport's exact allowlist in agreement.
inline const char* openace_screen_configuration_query() {
 return "openace=session_id,config_revision,management,units,default_tool_map,unit_settings,identity_persistence,capabilities";
}
inline const char* openace_inventory_query(bool management_revision=false) {
 if(management_revision)return "openace=inventory,management&openace_live=session_id,config_revision,tag_revision,management_revision,connected,slot_presence";
 return "openace=inventory,management&openace_live=session_id,config_revision,tag_revision,connected,slot_presence";
}
inline const char* openace_status_query() {
 return "openace=session_id,management,heads,units,default_tool_map,inventory,loaded,devices,filament_repair,blocked_tools,hub_search,operation,config_revision,job,material_change_prompt,manual_flow,unit_discovery,unit_settings,identity_persistence,capabilities";
}
}}
