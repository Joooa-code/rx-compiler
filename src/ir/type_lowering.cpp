#include "ir/type_lowering.h"

namespace rx::ir {
std::string lowerType(const semantic::TypePtr &type) {
  if (!type)
    return "";

  switch (type->kind()) {
  case semantic::TypeKind::I32:
  case semantic::TypeKind::U32:
  case semantic::TypeKind::ISize:
  case semantic::TypeKind::USize:
    return "i32";

  case semantic::TypeKind::Reference:
    return "ptr";

  case semantic::TypeKind::Bool:
    return "i1";

  case semantic::TypeKind::Unit:
    return "void";

  default:
    return "";
  }
}

} // namespace rx::ir