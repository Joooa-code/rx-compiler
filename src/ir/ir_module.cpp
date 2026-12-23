#include "ir/ir_module.h"
#include <utility>
namespace rx::ir {
Value Value::local(Type t, std::string n) {
  return {t, ValueKind::Local, std::move(n), 0};
}
Value Value::integer(Type t, std::uint32_t n) {
  return {t, ValueKind::Integer, {}, n};
}
Value Value::global(std::string n) {
  return {Type::Ptr, ValueKind::Global, std::move(n), 0};
}
Value Value::nullPtr() {
  return {Type::Ptr, ValueKind::Null, {}, 0};
}
bool Instruction::isTerminator() const {
  return opcode == Opcode::Branch || opcode == Opcode::CondBranch ||
         opcode == Opcode::Return || opcode == Opcode::Unreachable;
}
bool BasicBlock::terminated() const {
  return !instructions.empty() && instructions.back().isTerminator();
}
const Function *Module::findFunction(const std::string &name) const {
  for (const auto &f : functions)
    if (f.name == name)
      return &f;
  return nullptr;
}
} // namespace rx::ir
