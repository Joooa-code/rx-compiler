#include "ir/control_flow_irgen.h"
#include "ast.h"
#include "ir/expression_irgen.h"
#include "ir/irgen_context.h"

namespace rx::ir {
namespace {
const ast::ExprNode &expression(const ast::NodePtr &node) {
  const auto *expr = dynamic_cast<const ast::ExprNode *>(node.get());
  return *expr;
}
} // namespace

Value emitIf(IRgenContext &ctx, const ast::IfExprNode &expr) {
  auto &b = ctx.builder;
  Value condition = emitValue(ctx, expression(expr.condition));
  if (b.terminated())
    return {};
  Type type = ctx.typeOf(expr);
  semantic::TypePtr resultType = ctx.checker.expressionType(expr);
  Value slot = type == Type::Void ? Value{} : b.stackSlot(type);
  auto yes = b.createBlock(), no = b.createBlock(), merge = b.createBlock();
  b.condBranch(condition, yes, no);
  b.setInsertPoint(yes);
  const ast::ExprNode &thenExpr = expression(expr.ifBlock);
  Value thenValue = emitValue(ctx, thenExpr);
  const bool thenReturns = b.terminated();
  if (!thenReturns) {
    if (type != Type::Void) {
      thenValue = emitCoercion(ctx, thenValue,
                               ctx.checker.expressionType(thenExpr),
                               resultType);
      b.store(thenValue, slot);
    }
    b.branch(merge);
  }
  b.setInsertPoint(no);
  const ast::ExprNode *elseExpr =
      expr.elseBlock ? &expression(expr.elseBlock) : nullptr;
  Value elseValue = elseExpr ? emitValue(ctx, *elseExpr) : Value{};
  const bool elseReturns = b.terminated();
  if (!elseReturns) {
    if (type != Type::Void) {
      elseValue = emitCoercion(ctx, elseValue,
                               elseExpr ? ctx.checker.expressionType(*elseExpr)
                                        : nullptr,
                               resultType);
      b.store(elseValue, slot);
    }
    b.branch(merge);
  }
  b.setInsertPoint(merge);
  if (thenReturns && elseReturns) {
    b.unreachable();
    return {};
  }
  return type == Type::Void ? Value{} : b.load(type, slot);
}

// 实现逻辑运算符 && 和 || 的短路求值
Value emitShortCircuit(IRgenContext &ctx, Value left,
                       const ast::ExprNode &right, const std::string &op) {
  auto &b = ctx.builder;
  Value slot = b.stackSlot(Type::I1);
  b.store(left, slot);
  auto rhs = b.createBlock(), merge = b.createBlock();
  if (op == "&&")
    b.condBranch(left, rhs, merge);
  else
    b.condBranch(left, merge, rhs);
  b.setInsertPoint(rhs);
  Value value = emitValue(ctx, right);
  if (!b.terminated()) {
    b.store(value, slot);
    b.branch(merge);
  }
  b.setInsertPoint(merge);
  return b.load(Type::I1, slot);
}

Value emitLoop(IRgenContext &ctx, const ast::ExprNode &expr) {
  auto &b = ctx.builder;
  const bool isWhile = expr.kind == ast::ASTNodeType::WhileExpr;
  const ast::ExprNode *condition = nullptr;
  const ast::ExprNode *body;
  if (isWhile) {
    const auto &w = static_cast<const ast::WhileExprNode &>(expr);
    condition = &expression(w.condition);
    body = &expression(w.body);
  } else {
    body = &expression(static_cast<const ast::LoopExprNode &>(expr).body);
  }
  Type type = ctx.typeOf(expr);
  Value slot = type == Type::Void ? Value{} : b.stackSlot(type);
  auto head = b.createBlock();
  auto loopBody = b.createBlock();
  auto after = b.createBlock();
  b.branch(head);
  b.setInsertPoint(head);

  if (condition) {
    Value test = emitValue(ctx, *condition);
    if (b.terminated()) {
      b.setInsertPoint(loopBody);
      b.unreachable();
      b.setInsertPoint(after);
      b.unreachable();
      return {};
    }
    b.condBranch(test, loopBody, after);
  } else {
    b.branch(loopBody);
  }

  const auto loopIndex = ctx.loops.size();
  ctx.loops.push_back({after, head, type, slot, false,
                       ctx.checker.expressionType(expr)});
  b.setInsertPoint(loopBody);
  emitValue(ctx, *body);
  if (!b.terminated())
    b.branch(head);
  const bool hasBreak = ctx.loops.at(loopIndex).hasBreak;
  ctx.loops.pop_back();
  b.setInsertPoint(after);
  if (!isWhile && !hasBreak) {
    b.unreachable();
    return {};
  }
  return type == Type::Void ? Value{} : b.load(type, slot);
}
} // namespace rx::ir
