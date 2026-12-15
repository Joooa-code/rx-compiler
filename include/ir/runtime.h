#pragma once
#include "ir/ir_module.h"
namespace rx::ir {

// Builtin I/O wrappers over REIMU's printf/scanf, included exactly once.
void addRuntime(Module &module);
} // namespace rx::ir
