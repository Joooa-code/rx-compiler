#pragma once
#include "ir/function_codegen.h"
#include "semantic/symbol.h"
#include <ostream>
#include <string>
#include <unordered_map>

namespace rx::semantic {
class SemanticChecker;
class VariableSymbol;
class FunctionSymbol;
} // namespace rx::semantic

namespace rx::ir {
struct VariableBinding {
  std::string name;
  bool isPointer = false;
};

struct IRgenContext {
  std::ostream &out;
  const semantic::SemanticChecker &checker;
  const FunctionRegistry &functions;
  std::string currentReturnType;
  bool terminated = false;
  std::unordered_map<const semantic::VariableSymbol *, VariableBinding>
      bindings;
  std::unordered_map<std::string, unsigned> names;

  std::string freshName(const std::string &base) {
    unsigned &count = names[base];
    ++count;
    return "%" + base + std::to_string(count);
  }

  std::string functionName(const semantic::FunctionSymbol &function) const {
    if (function.declaration == nullptr)
      return function.name;
    return "__rx_" + function.name;
  }
};
} // namespace rx::ir