#pragma once
#include <string>
#include "semantic/type.h"

namespace rx::ir {
std::string lowerType(const semantic::TypePtr &type);
} // namespace rx::ir