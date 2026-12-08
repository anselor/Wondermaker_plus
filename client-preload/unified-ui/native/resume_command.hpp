// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../model.hpp"
namespace wmp_ui { namespace native {
// The command the screen's Resume sends. A saved-tool retry uses WM+'s
// WMP_RECOVERY_RETRY_TOOL; during an openACE start-up hold (RB-14) the same
// button sends the marked _WMP_OPENACE_HOLD_RESUME, which openACE accepts as
// the hold's release. Empty: status is stale, send nothing.
inline std::string resume_command_for(const Json&snapshot){
 if(!snapshot.contains("recovery_tool_retry"))return "RESUME";
 if(!snapshot.value("fresh",false))return {};
 return snapshot.value("openace_hold",Json()).is_object()?"_WMP_OPENACE_HOLD_RESUME":"WMP_RECOVERY_RETRY_TOOL";
}
}}
