// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "profile1113.hpp"
#include "../../openace-compat/screen1113/source/client/native1113_port.hpp"
#include <cstring>
namespace wmp_ui { namespace native {
// The running executable is the reviewed stock 1.1.13 client: whole-file
// profile match plus every 32-byte code window used by the native views.
inline bool stock_profile_verified() {
#if defined(WMP_NATIVE_TEST)
 return true;
#elif defined(__aarch64__)
 if(!wmp_openace::Native1113Port::profile_file_matches("/proc/self/exe"))return false;
 for(const auto&w:windows)if(std::memcmp(reinterpret_cast<void*>(w.address),w.bytes,32))return false;
 return true;
#else
 return false;
#endif
}
}}
