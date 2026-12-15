#pragma once
#include "ast.h"
#include <cstddef>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace rx::ast {
class FnItemNode;
class BlockExprNode;
class LetStmtNode;
} // namespace rx::ast

namespace rx::semantic {
class FunctionSymbol;
class VariableSymbol;
} // namespace rx::semantic

namespace rx::ir {
struct FunctionInfo {
  const ast::FnItemNode *node = nullptr;
  const semantic::FunctionSymbol *symbol = nullptr;
  std::string irName;
  std::string returnType;
  std::vector<std::string> parameterTypes;
  std::vector<std::string> parameterNames;
  const std::vector<semantic::VariableSymbol *> *bindings = nullptr;
};

struct IRgenContext;
bool emitLet(IRgenContext &ctx, const ast::LetStmtNode &let);
bool emitBlockStatements(IRgenContext &ctx, const ast::BlockExprNode &block);
bool emitFunctionBody(IRgenContext &ctx, const FunctionInfo &info);

class FunctionRegistry {
private:
  std::vector<FunctionInfo> functions_;
  std::unordered_map<const semantic::FunctionSymbol *, std::size_t> index_;

public:
  bool add(FunctionInfo info);
  const FunctionInfo *find(const semantic::FunctionSymbol &symbol) const;
  const std::vector<FunctionInfo> &all() const;
  bool empty() const;
  std::size_t size() const;
};

} // namespace rx::ir