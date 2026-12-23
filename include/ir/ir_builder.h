#pragma once
#include "ir/ir_module.h"
#include <cstddef>
#include <stdexcept>

namespace rx::ir {
class IRError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

class IRBuilder {
  Module &module_;
  // 当前函数在module_.functions中的下标
  std::size_t function_;
  // 当前基本块下标
  std::size_t block_ = 0;
  unsigned nextValue_ = 0;
  unsigned nextBlock_ = 0;
  Value temporary(Type type); // 生成SSA
  Value append(Instruction instruction);

public:
  IRBuilder(Module &module, std::size_t function);
  Function &function();
  const Function &function() const;
  const Module &module() const { return module_; }
  TypeTable &types() { return module_.types; }
  const TypeTable &types() const { return module_.types; }
  bool terminated() const;
  std::size_t createBlock();
  void setInsertPoint(std::size_t block);
  Value stackSlot(Type type);
  Value load(Type type, Value address);
  void store(Value value, Value address);
  Value gep(Type sourceType, Value baseAddress,
            std::vector<Value> indices); // indices为GEP索引
  Value binary(Opcode op, Value left, Value right);
  Value compare(Predicate predicate, Value left, Value right);
  Value zeroExtend(Value value, Type target);
  Value call(const std::string &callee, std::vector<Value> arguments);
  void branch(std::size_t target);
  void condBranch(Value condition, std::size_t yes, std::size_t no);
  void ret(Value value = {});
  void unreachable();
};
} // namespace rx::ir
