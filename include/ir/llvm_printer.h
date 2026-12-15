#pragma once
#include "ir/ir_module.h"
#include <ostream>

namespace rx::ir {
// Pure serialization.
void printLLVM(const Module &module, std::ostream &out);
} // namespace rx::ir
