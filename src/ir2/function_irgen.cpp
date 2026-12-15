#include "ir/function_irgen.h"
#include "ast.h"
#include "ir/expression_irgen.h"
#include "ir/ir_generator.h"
#include "ir/irgen_context.h"
#include "semantic/symbol.h"
namespace rx::ir {

bool IRGenerator::emitLet(IRgenContext &ctx, const ast::LetStmtNode &let) {
  const auto *init = dynamic_cast<const ast::ExprNode *>(let.expr.get());
  if (init == nullptr)
    return false;
  std::string value;
  if (!emitValue(ctx, *init, value))
    return false;
  const auto *variable = ctx.checker.letVariable(let);
  if (variable == nullptr)
    return false;
  const std::string type = lowerType(variable->type);
  if (type.empty() || type == "void")
    return false;
  if (!let.isMutable && init->kind == ast::ASTNodeType::CallExpr &&
      !value.empty()) {
    ctx.bindings[variable] = {value, false};
    return true;
  }
  const std::string slot = ctx.freshName(variable->name);
  ctx.out << "  " << slot << " = alloca " << type << "\n";
  ctx.out << "  store " << type << " " << value << ", ptr " << slot << "\n";
  ctx.bindings[variable] = {slot, true};
  return true;
}

bool emitBlockStatements(IRgenContext &ctx, const ast::BlockExprNode &block) {
  for (const auto &stmtNode : block.statements) {
    if (ctx.terminated)
      break;
    if (stmtNode->kind == ast::ASTNodeType::LetStmt) {
      const auto *let = static_cast<const ast::LetStmtNode *>(stmtNode.get());
      if (!emitLet(ctx, *let))
        return false;
      continue;
    }
    if (stmtNode->kind == ast::ASTNodeType::ExprStmt) {
      const auto *stmt = static_cast<const ast::ExprStmtNode *>(stmtNode.get());
      const auto *expr = dynamic_cast<const ast::ExprNode *>(stmt->expr.get());
      if (expr == nullptr)
        return false;
      std::string value;
      if (!emitValue(ctx, *expr, value))
        return false;
      continue;
    }
    return false;
  }
  return true;
}

bool emitFunctionBody(IRgenContext &ctx, const FunctionInfo &info) {
  const auto *body =
      dynamic_cast<const ast::BlockExprNode *>(info.node->body.get());
  if (body == nullptr)
    return false;
  ctx.currentReturnType = info.returnType;
  ctx.terminated = false;
  std::vector<std::string> parameterTypes = info.parameterTypes;
  std::vector<std::string> parameterNames = info.parameterNames;
  if (info.symbol->isMethod()) {
    const auto *self = (*info.bindings)[0];
    const std::string selfType = lowerType(self->type);
    if (selfType.empty())
      return false;
    parameterTypes.insert(parameterTypes.begin(), selfType);
    parameterNames.insert(parameterNames.begin(), "%arg.self");
  }
  ctx.out << "define " << info.returnType << " @" << info.irName << "(";
  for (std::size_t i = 0; i < info.parameterTypes.size(); ++i) {
    if (i != 0)
      ctx.out << ", ";
    ctx.out << parameterTypes[i] << " " << parameterNames[i];
  }
  ctx.out << ") {\n";
  ctx.out << "entry:\n";
  for (std::size_t i = 0; i < info.parameterNames.size(); ++i) {
    const auto *variable = (*info.bindings)[i];
    const std::string slot = ctx.freshName(variable->name);
    ctx.out << "  " << slot << " = alloca " << info.parameterTypes[i] << "\n";
    ctx.out << "  store " << info.parameterTypes[i] << " "
            << info.parameterNames[i] << ", ptr " << slot << "\n";
    ctx.bindings[variable] = {slot, true};
  }
  for (const auto &stmtNode : body->statements) {
    if (ctx.terminated)
      break;
    if (stmtNode->kind == ast::ASTNodeType::LetStmt) {
      const auto *let = static_cast<const ast::LetStmtNode *>(stmtNode.get());
      if (!IRGenerator::emitLet(ctx, *let))
        return false;
      continue;
    }
    if (stmtNode->kind == ast::ASTNodeType::ExprStmt) {
      const auto *stmt = static_cast<const ast::ExprStmtNode *>(stmtNode.get());
      const auto *expr = dynamic_cast<const ast::ExprNode *>(stmt->expr.get());
      if (expr == nullptr)
        return false;
      std::string value;
      if (!emitValue(ctx, *expr, value))
        return false;
      continue;
    }
    return false;
  }
  if (!ctx.terminated) {
    if (body->tailExpr != nullptr) {
      const auto *tail =
          dynamic_cast<const ast::ExprNode *>(body->tailExpr.get());
      if (tail == nullptr)
        return false;
      std::string value;
      if (!emitValue(ctx, *tail, value))
        return false;
      if (info.returnType == "void")
        ctx.out << "  ret void\n";
      else
        ctx.out << "  ret " << info.returnType << " " << value << "\n";
    } else {
      if (info.returnType != "void")
        return false;
      ctx.out << "  ret void\n";
    }
  }
  ctx.out << "}\n\n";
  return true;
}

bool FunctionRegistry::add(FunctionInfo info) {
  if (info.symbol == nullptr)
    return false;
  auto inserted = index_.emplace(info.symbol, functions_.size());
  if (!inserted.second)
    return false;
  functions_.push_back(std::move(info));
  return true;
}

const FunctionInfo *
FunctionRegistry::find(const semantic::FunctionSymbol &symbol) const {
  auto it = index_.find(&symbol);
  if (it == index_.end())
    return nullptr;
  return &functions_[it->second];
}

const std::vector<FunctionInfo> &FunctionRegistry::all() const {
  return functions_;
}

bool FunctionRegistry::empty() const { return functions_.empty(); }

std::size_t FunctionRegistry::size() const { return functions_.size(); }
} // namespace rx::ir