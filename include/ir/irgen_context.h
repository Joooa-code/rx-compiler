#pragma once
#include "ir/function_irgen.h"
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
  std::unordered_map<std::string, unsigned> labelNames;

  std::string freshName(const std::string &base) {
    unsigned &count = names[base];
    ++count;
    return "%" + base + std::to_string(count);
  }

  std::string freshLabel(const std::string &base) {
    unsigned &count = labelNames[base];
    ++count;
    return base + std::to_string(count);
  }
};
} // namespace rx::ir