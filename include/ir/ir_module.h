#pragma once
#include "ir/ir_instruction.h"

namespace rx::ir {
struct BasicBlock {
  std::string name;
  std::vector<Instruction> instructions;
  bool terminated() const;
};

struct Function {
  std::string name;
  Type returnType = Type::Void;
  std::vector<Value> parameters;
  bool external = false;
  bool variadic = false;
  bool internal = false;
  std::vector<BasicBlock> blocks;
};

struct GlobalString {
  std::string name;
  std::string bytes;
};

struct Module {
  std::string targetTriple = "riscv32-unknown-none-elf";
  std::string dataLayout = "e-m:e-p:32:32-i64:64-n32-S128";
  TypeTable types;
  std::vector<GlobalString> strings;
  std::vector<Function> functions;
  const Function *findFunction(const std::string &name) const;
};
} // namespace rx::ir
