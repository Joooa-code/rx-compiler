#pragma once
#include "semantic/symbol.h"
#include <map>
#include <string>
#include <vector>

namespace rx::semantic {
class StructSymbol;
}

namespace rx::ir {
enum class TypeKind { Void, Unit, I1, I8, I32, Ptr, Array, Struct };

struct Type {
  TypeKind kind = TypeKind::Void;
  unsigned id = 0;
  static const Type Void;
  static const Type Unit;
  static const Type I1;
  static const Type I8;
  static const Type I32;
  static const Type Ptr;
};
inline const Type Type::Void{TypeKind::Void, 0};
inline const Type Type::Unit{TypeKind::Unit, 0};
inline const Type Type::I1{TypeKind::I1, 0};
inline const Type Type::I8{TypeKind::I8, 0};
inline const Type Type::I32{TypeKind::I32, 0};
inline const Type Type::Ptr{TypeKind::Ptr, 0};
inline bool operator==(Type left, Type right) {
  return left.kind == right.kind && left.id == right.id;
}
inline bool operator!=(Type left, Type right) { return !(left == right); }
inline bool operator<(Type left, Type right) {
  if (left.kind != right.kind)
    return left.kind < right.kind;
  return left.id < right.id;
}
inline bool isInteger(Type type) {
  return type.kind == TypeKind::I1 || type.kind == TypeKind::I8 ||
         type.kind == TypeKind::I32;
}
inline unsigned bitWidth(Type type) {
  switch (type.kind) {
  case TypeKind::I1:
    return 1;
  case TypeKind::I8:
    return 8;
  case TypeKind::I32:
    return 32;
  default:
    return 0;
  }
}

struct TypeInfo {
  TypeKind kind = TypeKind::Void;
  Type element;
  std::uint32_t length = 0;
  std::string name;
  std::vector<Type> fields;
};

class TypeTable {
private:
  std::vector<TypeInfo> infos_;
  std::map<std::tuple<TypeKind, std::uint32_t, std::uint32_t>, std::uint32_t>
      arrays_; // 元素类型种类，元素类型 ID，数组长度
  std::map<const semantic::StructSymbol *, std::uint32_t> structs_;
  bool hasVec_ = false;
  Type vec_;

public:
  Type array(Type element, std::uint32_t length);
  Type structure(const semantic::StructSymbol &symbol,
                 std::vector<Type> fields);
  Type vec(); // data len capacity
  // 根据一个复合类型的Type，取出它在TypeTable中保存的详细类型信息TypeInfo
  const TypeInfo &info(Type type) const;
  bool valid(Type type) const;
  const std::vector<TypeInfo> &all() const { return infos_; }
};

} // namespace rx::ir
