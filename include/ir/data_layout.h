#pragma once
#include "ir/ir_type.h"
#include <cstdint>

namespace rx::ir {
struct Layout {
  // 对于struct，size为含padding的总大小，align为最大字段对齐
  std::uint32_t size = 0;
  std::uint32_t align = 1;
};

std::uint32_t alignTo(std::uint32_t value, std::uint32_t align);

Layout layoutOf(Type type, const TypeTable &types);

} // namespace rx::ir