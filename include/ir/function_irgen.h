#pragma once
#include "ir/ir_module.h"
#include <cstddef>
#include <unordered_map>

namespace rx::ast {
class FnItemNode;
class CrateNode;
} // namespace rx::ast

namespace rx::semantic {
class FunctionSymbol;
class SemanticChecker;
} // namespace rx::semantic

namespace rx::ir {
struct IRgenContext;
struct FunctionInfo {
  const ast::FnItemNode *node = nullptr;
  const semantic::FunctionSymbol *symbol = nullptr;
  std::size_t index = 0;
};

class FunctionRegistry {
  std::vector<FunctionInfo> functions_;
  std::unordered_map<const semantic::FunctionSymbol *, std::size_t> index_;

public:
  void add(FunctionInfo info);
  const FunctionInfo *find(const semantic::FunctionSymbol &symbol) const;
  const std::vector<FunctionInfo> &all() const { return functions_; }
};
void registerFunctions(const ast::CrateNode &crate,
                       const semantic::SemanticChecker &checker, Module &module,
                       FunctionRegistry &registry);
void emitFunctionBody(IRgenContext &ctx, const FunctionInfo &info);
} // namespace rx::ir
