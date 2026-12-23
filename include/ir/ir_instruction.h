#pragma once
#include "ir/ir_type.h"
#include <cstdint>
#include <string>
#include <vector>

namespace rx::ir {
enum class ValueKind { None, Local, Integer, Global, Null };
// IR操作数统一表示
struct Value {
  Type type = Type::Void;
  ValueKind kind = ValueKind::None;
  std::string name;  // 不包含%,@
  std::uint32_t bits = 0;  // 保存常量内容
  static Value local(Type type, std::string name);
  static Value integer(Type type, std::uint32_t bits);
  static Value global(std::string name);
  static Value nullPtr();
  bool isVoid() const { return type == Type::Void; }
};

enum class Opcode {
  Alloca,
  Load,
  Store,
  Add,
  Sub,
  Mul,
  SDiv,
  UDiv,
  SRem,
  URem,
  And,
  Or,
  Xor,
  Shl,
  AShr,
  LShr,
  ICmp,
  ZExt,
  Call,
  Branch,
  CondBranch,
  Return,
  Unreachable,
  GetElementPtr
};

enum class Predicate { Eq, Ne, SLt, SLe, SGt, SGe, ULt, ULe, UGt, UGe };

struct Instruction {
  Opcode opcode = Opcode::Unreachable;
  Value result;  // the value produced by the instruction
  Type type = Type::Void;  // allocated/loaded/stored type, or the call return type
  std::vector<Value> operands;
  std::vector<std::string> targets;  // 分支目标基本块名
  std::string callee;
  Predicate predicate = Predicate::Eq;
  bool isTerminator() const;
};
} // namespace rx::ir
