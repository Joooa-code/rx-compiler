#include "ir/data_layout.h"
#include "ir/ir_builder.h"

namespace rx::ir {
// 将value向上取整到align的整数倍
std::uint32_t alignTo(std::uint32_t value, std::uint32_t align) {
  if (align == 0)
    throw IRError("invalid alignment");
  return (value + align - 1) / align * align;
}

Layout layoutOf(Type type, const TypeTable &types) {
  switch (type.kind) {
  case TypeKind::Void:
  case TypeKind::Unit:
    return {0, 1};
  case TypeKind::I1:
  case TypeKind::I8:
    return {1, 1};
  case TypeKind::I32:
  case TypeKind::Ptr:
    return {4, 4};
  case TypeKind::Array: {
    const TypeInfo &info = types.info(type);
    Layout element = layoutOf(info.element, types);
    return {element.size * info.length, element.align};
  }
  case TypeKind::Struct: {
    const TypeInfo &info = types.info(type);
    std::uint32_t offset = 0;
    std::uint32_t align = 1;
    for (Type field : info.fields) {
      Layout child = layoutOf(field, types);
      offset = alignTo(offset, child.align);
      offset += child.size;
      if (child.align > align)
        align = child.align;
    }
    return {alignTo(offset, align), align};
  }
  default:
    throw IRError("invalid type in layoutOf");
  }
}

} // namespace rx::ir