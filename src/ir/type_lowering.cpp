#include "ir/type_lowering.h"
#include "ir/ir_builder.h"
namespace rx::ir {
Type lowerType(const semantic::TypePtr &type, TypeTable &types) {
  using K = semantic::TypeKind;
  switch (type->kind()) {
  case K::I32:
  case K::U32:
  case K::ISize:
  case K::USize:
    return Type::I32;
  case K::Bool:
    return Type::I1;
  case K::Reference:
  case K::Box:
    return Type::Ptr;
  case K::Vec:
    return types.vec();
  case K::Unit:
  case K::Never:
    return Type::Void;

  case K::Array: {
    const auto &element = type->elementType();
    Type elementType = lowerType(element, types);
    return types.array(elementType, type->arrayLength());
  }
  case K::Struct: {
    const auto *symbol = type->structSymbol();
    std::vector<Type> fields;
    fields.reserve(symbol->fields.size());
    for (const auto &field : symbol->fields)
      fields.push_back(lowerType(field.type, types));
    return types.structure(*symbol, std::move(fields));
  }

  default:
    throw IRError("IR lowering is not implemented for " +
                  semantic::typeToString(type));
  }
}
} // namespace rx::ir
