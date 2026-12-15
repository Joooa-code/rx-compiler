#pragma once
#include "ir/ir_module.h"

namespace rx::ir {
bool verifyModule(const Module &module, std::string &error);
} // namespace rx::ir
