#include "ir/ir_type.h"

#include "semantic/symbol.h"

#include <stdexcept>
#include <tuple>
#include <utility>

namespace rx::ir {
Type TypeTable::array(Type element, std::uint32_t length) {
  if (element == Type::Void)
    throw std::logic_error("array element cannot be void");
  const auto key = std::make_tuple(element.kind, element.id, length);
  auto found = arrays_.find(key);
  if (found != arrays_.end())
    return Type{TypeKind::Array, found->second};
  const std::uint32_t id = static_cast<std::uint32_t>(infos_.size());
  TypeInfo info;
  info.kind = TypeKind::Array;
  info.element = element;
  info.length = length;
  infos_.push_back(std::move(info));
  arrays_.emplace(key, id);
  return Type{TypeKind::Array, id};
}

Type TypeTable::structure(const semantic::StructSymbol &symbol,
                          std::vector<Type> fields) {
  auto found = structs_.find(&symbol);
  if (found != structs_.end())
    return Type{TypeKind::Struct, found->second};
  for (Type field : fields) {
    if (field == Type::Void)
      throw std::logic_error("struct field cannot be void");
  }
  const std::uint32_t id = static_cast<std::uint32_t>(infos_.size());
  TypeInfo info;
  info.kind = TypeKind::Struct;
  info.name = "rx." + symbol.name;
  info.fields = std::move(fields);
  infos_.push_back(std::move(info));
  structs_.emplace(&symbol, id);
  return Type{TypeKind::Struct, id};
}

Type TypeTable::vec() {
  if (hasVec_)
    return vec_;
  TypeInfo info;
  info.kind = TypeKind::Struct;
  info.name = "rx.builtin.Vec";
  info.fields = {Type::Ptr, Type::I32, Type::I32};
  const std::uint32_t id = static_cast<std::uint32_t>(infos_.size());
  infos_.push_back(std::move(info));
  vec_ = Type{TypeKind::Struct, id};
  hasVec_ = true;
  return vec_;
}

const TypeInfo &TypeTable::info(Type type) const {
  if (type.kind != TypeKind::Array && type.kind != TypeKind::Struct)
    throw std::logic_error("primitive type has no TypeInfo");
  if (type.id >= infos_.size())
    throw std::logic_error("invalid composite type id");
  const TypeInfo &info = infos_[type.id];
  if (info.kind != type.kind)
    throw std::logic_error("type id kind mismatch");
  return info;
}

bool TypeTable::valid(Type type) const {
  switch (type.kind) {
  case TypeKind::Void:
  case TypeKind::Unit:
  case TypeKind::I1:
  case TypeKind::I8:
  case TypeKind::I32:
  case TypeKind::Ptr:
    return type.id == 0;

  case TypeKind::Array:
  case TypeKind::Struct:
    return type.id < infos_.size() && infos_[type.id].kind == type.kind;

  default:
    return false;
  }
}

} // namespace rx::ir