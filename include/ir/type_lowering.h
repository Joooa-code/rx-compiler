#pragma once
#include "ir/ir_type.h"
#include "semantic/type.h"
namespace rx::ir {
// Throws IRError if no implemented representation exists.
Type lowerType(const semantic::TypePtr &type, TypeTable &types);
} // namespace rx::ir
