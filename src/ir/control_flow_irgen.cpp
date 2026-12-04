#include "ir/control_flow_irgen.h"
#include "ast.h"
#include "ir/expression_irgen.h"
#include "ir/function_irgen.h"
#include "ir/irgen_context.h"

namespace rx::ir {
bool emitIf(IRgenContext &ctx, const ast::IfExprNode &ifExpr,
            std::string &value) {
  const auto *condition =
      dynamic_cast<const ast::ExprNode *>(ifExpr.condition.get());
  if (condition == nullptr)
    return false;
  std::string conditionValue;
  if (!emitValue(ctx, *condition, conditionValue))
    return false;
  const auto *thenBlock =
      dynamic_cast<const ast::BlockExprNode *>(ifExpr.ifBlock.get());
  if (thenBlock == nullptr)
    return false;
  const std::string thenLabel = ctx.freshLabel("then");
  const std::string afterLabel = ctx.freshLabel("after");
  if (ifExpr.elseBlock == nullptr) {
    ctx.out << "  br i1 " << conditionValue << ", label %" << thenLabel
            << ", label %" << afterLabel << "\n";
    ctx.out << thenLabel << ":\n";
    ctx.terminated = false;
    if (!emitBlockStatements(ctx, *thenBlock))
      return false;
    if (!ctx.terminated)
      ctx.out << "  br label %" << afterLabel << "\n";
    ctx.out << afterLabel << ":\n";
    ctx.terminated = false;
    value.clear();
    return true;
  }
  const auto *elseBlock =
      dynamic_cast<const ast::BlockExprNode *>(ifExpr.elseBlock.get());
  if (elseBlock == nullptr)
    return false;
  const std::string elseLabel = ctx.freshLabel("else");
  const std::string mergeLabel = ctx.freshLabel("merge");
  ctx.out << "  br i1 " << conditionValue << ", label %" << thenLabel
          << ", label %" << elseLabel << "\n";
  ctx.out << thenLabel << ":\n";
  ctx.terminated = false;
  if (!emitBlockStatements(ctx, *thenBlock))
    return false;
  const bool thenTerminated = ctx.terminated;
  if (!thenTerminated)
    ctx.out << "  br label %" << mergeLabel << "\n";
  ctx.out << elseLabel << ":\n";
  ctx.terminated = false;
  if (!emitBlockStatements(ctx, *elseBlock))
    return false;
  const bool elseTerminated = ctx.terminated;
  if (!elseTerminated)
    ctx.out << "  br label %" << mergeLabel << "\n";
  if (thenTerminated && elseTerminated) {
    ctx.terminated = true;
    value.clear();
    return true;
  }

  ctx.out << mergeLabel << ":\n";
  ctx.terminated = false;
  value.clear();
  return true;
}
} // namespace rx::ir