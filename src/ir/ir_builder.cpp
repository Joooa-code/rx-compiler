#include "ir/ir_builder.h"
#include "ir/ir_instruction.h"
#include <algorithm>
#include <utility>
#include <vector>

namespace rx::ir {
// 绑定module和function，创建entry基本块
IRBuilder::IRBuilder(Module &m, std::size_t f) : module_(m), function_(f) {
  if (function().external || !function().blocks.empty())
    throw IRError("builder requires an unbuilt function definition");
  function().blocks.push_back({"entry", {}});
}

Function &IRBuilder::function() { return module_.functions.at(function_); }

const Function &IRBuilder::function() const {
  return module_.functions.at(function_);
}
// 当前基本块是否已有终结指令
bool IRBuilder::terminated() const {
  return function().blocks.at(block_).terminated();
}
// 生成SSA
Value IRBuilder::temporary(Type t) {
  return Value::local(t, "v" + std::to_string(++nextValue_));
}
// 将指令追加到当前基本块
Value IRBuilder::append(Instruction i) {
  if (terminated())
    throw IRError("instruction after terminator in " + function().name);
  Value result = i.result;
  function().blocks.at(block_).instructions.push_back(std::move(i));
  return result;
}

Value IRBuilder::gep(Type sourceType, Value baseAddress,
                     std::vector<Value> indices) {
  if (baseAddress.type != Type::Ptr)
    throw IRError("gep base must be ptr");
  for (const Value &index : indices) {
    if (index.type != Type::I32)
      throw IRError("gep index must be i32");
  }
  Instruction i;
  i.opcode = Opcode::GetElementPtr;
  i.type = sourceType;
  i.result = temporary(Type::Ptr);
  i.operands.reserve(1 + indices.size());
  i.operands.push_back(std::move(baseAddress));
  for (Value &index : indices)
    i.operands.push_back(std::move(index));
  return append(std::move(i));
}
// 新建基本块，返回块索引
std::size_t IRBuilder::createBlock() {
  const auto index = function().blocks.size();
  function().blocks.push_back({"bb" + std::to_string(++nextBlock_), {}});
  return index;
}

void IRBuilder::setInsertPoint(std::size_t b) {
  if (b >= function().blocks.size())
    throw IRError("invalid insertion block");
  block_ = b;
}
// 创造一个栈槽
Value IRBuilder::stackSlot(Type t) {
  if (t == Type::Void)
    throw IRError("cannot allocate void");
  Instruction i;
  i.opcode = Opcode::Alloca;
  i.type = t;
  i.result = temporary(Type::Ptr);
  Value result = i.result;
  // alloca全部放在开头，避免循环内重复分配
  auto &entry = function().blocks.front().instructions;
  auto pos = std::find_if(entry.begin(), entry.end(), [](const Instruction &x) {
    return x.opcode != Opcode::Alloca;
  });
  entry.insert(pos, std::move(i));
  return result;
}

Value IRBuilder::load(Type t, Value address) {
  if (t == Type::Void || address.type != Type::Ptr)
    throw IRError("invalid load");
  Instruction i;
  i.opcode = Opcode::Load;
  i.type = t;
  i.operands = {std::move(address)};
  i.result = temporary(t);
  return append(std::move(i));
}

void IRBuilder::store(Value value, Value address) {
  if (value.isVoid() || address.type != Type::Ptr)
    throw IRError("invalid store");
  Instruction i;
  i.opcode = Opcode::Store;
  i.type = value.type;
  i.operands = {std::move(value), std::move(address)};
  append(std::move(i));
}

// 生成二元指令，返回SSA值
Value IRBuilder::binary(Opcode op, Value left, Value right) {
  if (op < Opcode::Add || op > Opcode::LShr || !isInteger(left.type) ||
      left.type != right.type)
    throw IRError("invalid binary instruction");
  Instruction i;
  i.opcode = op;
  i.type = left.type;
  i.result = temporary(left.type);
  i.operands = {std::move(left), std::move(right)};
  return append(std::move(i));
}

Value IRBuilder::compare(Predicate pred, Value left, Value right) {
  if (!isInteger(left.type) || left.type != right.type)
    throw IRError("invalid comparison");
  Instruction i;
  i.opcode = Opcode::ICmp;
  i.predicate = pred;
  i.type = left.type;
  i.result = temporary(Type::I1);
  i.operands = {std::move(left), std::move(right)};
  return append(std::move(i));
}
// 零扩展
Value IRBuilder::zeroExtend(Value value, Type target) {
  if (!isInteger(value.type) || !isInteger(target) ||
      bitWidth(value.type) >= bitWidth(target))
    throw IRError("invalid zero extension");
  Instruction i;
  i.opcode = Opcode::ZExt;
  i.type = target;
  i.result = temporary(target);
  i.operands = {std::move(value)};
  return append(std::move(i));
}

Value IRBuilder::call(const std::string &callee, std::vector<Value> args) {
  const auto *f = module_.findFunction(callee);
  if (!f)
    throw IRError("unknown IR callee: " + callee);
  if (args.size() < f->parameters.size() ||
      (!f->variadic && args.size() != f->parameters.size()))
    throw IRError("wrong argument count for " + callee);
  for (std::size_t n = 0; n < f->parameters.size(); ++n)
    if (args[n].type != f->parameters[n].type)
      throw IRError("argument type mismatch for " + callee);
  Instruction i;
  i.opcode = Opcode::Call;
  i.type = f->returnType;
  i.callee = callee;
  i.operands = std::move(args);
  if (i.type != Type::Void)
    i.result = temporary(i.type);
  return append(std::move(i));
}

void IRBuilder::branch(std::size_t target) {
  Instruction i;
  i.opcode = Opcode::Branch;
  i.targets = {function().blocks.at(target).name};
  append(std::move(i));
}

void IRBuilder::condBranch(Value condition, std::size_t yes, std::size_t no) {
  if (condition.type != Type::I1)
    throw IRError("branch condition must be i1");
  Instruction i;
  i.opcode = Opcode::CondBranch;
  i.operands = {std::move(condition)};
  i.targets = {function().blocks.at(yes).name, function().blocks.at(no).name};
  append(std::move(i));
}

void IRBuilder::ret(Value value) {
  if (value.type != function().returnType)
    throw IRError("return type mismatch in " + function().name);
  Instruction i;
  i.opcode = Opcode::Return;
  if (!value.isVoid())
    i.operands.push_back(std::move(value));
  append(std::move(i));
}

void IRBuilder::unreachable() {
  Instruction i;
  i.opcode = Opcode::Unreachable;
  append(std::move(i));
}
} // namespace rx::ir
