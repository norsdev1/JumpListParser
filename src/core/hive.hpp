// Reads single numbers from a registry file (NTUSER.DAT) of a user who is not logged on. The file itself is not changed.
#pragma once
#include "bytes.hpp"

namespace jl {

bool isHive(View file);
bool hiveNumber(View file, const std::string& key, const std::string& name, uint32_t& out);   // false: there is no such value

}
