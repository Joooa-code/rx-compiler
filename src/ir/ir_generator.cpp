#include "ir/ir_generator.h"
#include "ast.h"
#include "ir/function_codegen.h"

namespace rx::ir {
IRGenerator::IRGenerator(const ast::CrateNode &crate,
                         const semantic::SemanticChecker &checker)
    : crate_(crate), checker_(checker) {}

bool emitFunctionBody(IRgenContext &ctx, const FunctionInfo &info) {
  const auto *body =
      dynamic_cast<const ast::BlockExprNode *>(info.node->body.get());
  if (body == nullptr)
    return false;
  ctx.currentReturnType = info.returnType;
  ctx.terminated = false;
  for (std::size_t i = 0; i < info.parameterNames.size(); ++i) {
    ctx.bindings[(*info.bindings)[i]] = {info.parameterNames[i], false};
  }
  ctx.out << "define " << info.returnType << " @" << info.irName << "(";
  for (std::size_t i = 0; i < info.parameterTypes.size(); ++i) {
    if (i != 0)
      ctx.out << ", ";
    ctx.out << info.parameterTypes[i] << " " << info.parameterNames[i];
  }
  ctx.out << ") {\n";
  ctx.out << "entry:\n";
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

bool IRGenerator::emit(std::ostream &out) const {
  std::vector<const ast::FnItemNode *> functions;
  FunctionRegistry registry;
  for (const auto &item : crate_.items) {
    if (!item || item->kind != ast::ASTNodeType::FnItem)
      continue;
    const auto *fn = dynamic_cast<const ast::FnItemNode *>(item.get());
    if (fn == nullptr)
      continue;
    const auto *symbol = checker_.functionSymbol(*fn);
    if (symbol == nullptr || symbol->declaration != fn)
      continue;

    FunctionInfo info;
    info.node = fn;
    info.symbol = symbol;
    if (symbol->name == "main")
      info.irName = "__rx_main";
    else
      info.irName = "__rx_" + symbol->name;
    info.returnType = lowerType(symbol->returnType);
    if (info.returnType.empty())
      return false;
    for (const auto &parameter : symbol->parameters) {
      const std::string type = lowerType(parameter.type);
      if (type.empty())
        return false;
      info.parameterTypes.push_back(type);
      info.parameterNames.push_back("%arg." + parameter.name);
    }
    info.bindings = checker_.parameterBindings(*fn);
    if (info.bindings == nullptr ||
        info.bindings->size() != symbol->parameters.size())
      return false;
    if (!registry.add(std::move(info)))
      return false;
  }

  out << "target triple = \"riscv32-unknown-none-elf\"\n\n";
  emitRuntimeDeclarations(out);
  for (const auto &info : registry.all()) {
    IRgenContext ctx{out, checker_, registry};
    if (!emitFunctionBody(ctx, info))
      return false;
  }
  out << "define i32 @main() {\n";
  out << "entry:\n";
  out << "  call void @__rx_main()\n";
  out << "  ret i32 0\n";
  out << "}\n";

  return true;
}

} // namespace rx::ir