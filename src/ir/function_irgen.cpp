#include "ir/function_irgen.h"
#include "ast.h"
#include "ir/expression_irgen.h"
#include "ir/irgen_context.h"
#include "ir/statement_irgen.h"
#include "ir/type_lowering.h"
namespace rx::ir {
void FunctionRegistry::add(FunctionInfo info) {
  if (!info.symbol || !index_.emplace(info.symbol, functions_.size()).second)
    throw IRError("duplicate or missing function symbol");
  functions_.push_back(info);
}
const FunctionInfo *
FunctionRegistry::find(const semantic::FunctionSymbol &s) const {
  auto it = index_.find(&s);
  return it == index_.end() ? nullptr : &functions_[it->second];
}
namespace {
void registerItem(const ast::ASTNode &item,
                  const semantic::SemanticChecker &checker, Module &module,
                  FunctionRegistry &registry) {
  if (item.kind == ast::ASTNodeType::ImplItem) {
    for (const auto &child :
         static_cast<const ast::ImplItemNode &>(item).associatedItems)
      if (child)
        registerItem(*child, checker, module, registry);
    return;
  }
  if (item.kind != ast::ASTNodeType::FnItem)
    return;
  const auto &fn = static_cast<const ast::FnItemNode &>(item);
  const auto *symbol = checker.functionSymbol(fn);
  const auto *bindings = checker.parameterBindings(fn);
  if (!symbol || symbol->declaration != &fn || !bindings ||
      bindings->size() !=
          symbol->parameters.size() + (symbol->isMethod() ? 1 : 0))
    throw IRError("missing semantic function metadata: " + fn.name);
  Function f;
  // Reserved prefix plus ordinal prevents source/runtime/main collisions.
  f.name = "__rx_fn_" + std::to_string(registry.all().size());
  f.internal = true;
  f.returnType = lowerType(symbol->returnType, module.types);
  for (std::size_t i = 0; i < bindings->size(); ++i) {
    Type type = lowerType((*bindings)[i]->type, module.types);
    if (type != Type::Void)
      f.parameters.push_back(Value::local(type, "arg" + std::to_string(i)));
  }
  registry.add({&fn, symbol, module.functions.size()});
  module.functions.push_back(std::move(f));
}
} // namespace
void registerFunctions(const ast::CrateNode &crate,
                       const semantic::SemanticChecker &checker, Module &module,
                       FunctionRegistry &registry) {
  for (const auto &item : crate.items)
    if (item)
      registerItem(*item, checker, module, registry);
}
void emitFunctionBody(IRgenContext &ctx, const FunctionInfo &info) {
  auto &b = ctx.builder;
  ctx.function = info.symbol;
  const auto *body =
      dynamic_cast<const ast::BlockExprNode *>(info.node->body.get());
  const auto *bindings = ctx.checker.parameterBindings(*info.node);
  if (!body || !bindings)
    throw IRError("missing function body or parameter bindings");
  std::size_t parameter = 0;
  for (const auto *variable : *bindings) {
    Type type = lowerType(variable->type, ctx.builder.types());
    if (type == Type::Void) {
      ctx.slots[variable] = {};
      continue;
    }
    Value slot = b.stackSlot(type);
    b.store(b.function().parameters.at(parameter++), slot);
    ctx.slots[variable] = slot;
  }
  Value result = emitBlock(ctx, *body);
  if (!b.terminated()) {
    result = emitCoercion(ctx, result, ctx.checker.expressionType(*body),
                          info.symbol->returnType);
    b.ret(result);
  }
}
} // namespace rx::ir
