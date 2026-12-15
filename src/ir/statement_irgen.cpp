#include "ir/statement_irgen.h"
#include "ast.h"
#include "ir/expression_irgen.h"
#include "ir/irgen_context.h"
#include "ir/type_lowering.h"
namespace rx::ir {
void emitLet(IRgenContext &ctx, const ast::LetStmtNode &stmt) {
  const auto *init = dynamic_cast<const ast::ExprNode *>(stmt.expr.get());
  const auto *variable = ctx.checker.letVariable(stmt);
  if (!init || !variable)
    throw IRError("missing let initializer or symbol");
  // Evaluate before installing this binding; shadowing uses Symbol identity.
  Value value = emitValue(ctx, *init);
  if (ctx.builder.terminated())
    return;
  Type type = lowerType(variable->type, ctx.builder.types());
  if (type == Type::Void) {
    ctx.slots[variable] = {};
    return;
  }
  if (value.type != type)
    throw IRError("let initializer type mismatch");
  Value slot = ctx.builder.stackSlot(type);
  ctx.builder.store(value, slot);
  ctx.slots[variable] = slot;
}
Value emitBlock(IRgenContext &ctx, const ast::BlockExprNode &block) {
  for (std::size_t index = 0; index < block.statements.size(); ++index) {
    const auto &node = block.statements[index];
    if (ctx.builder.terminated())
      return {};
    if (!node)
      throw IRError("null statement");
    if (node->kind == ast::ASTNodeType::LetStmt) {
      emitLet(ctx, static_cast<const ast::LetStmtNode &>(*node));
    } else if (node->kind == ast::ASTNodeType::ExprStmt) {
      const auto *expr = dynamic_cast<const ast::ExprNode *>(
          static_cast<const ast::ExprStmtNode &>(*node).expr.get());
      if (!expr)
        throw IRError("missing statement expression");
      Value value = emitValue(ctx, *expr);
      // AST stores a final semicolon-free if/loop/block as an ExprStmt.
      // Match SemanticChecker's treatment of that statement as the tail.
      const auto &stmt = static_cast<const ast::ExprStmtNode &>(*node);
      if (!block.tailExpr && index + 1 == block.statements.size() &&
          !stmt.hasSemicolon)
        return value;
    } else
      throw IRError("unsupported statement in IR lowering");
  }
  if (!ctx.builder.terminated() && block.tailExpr) {
    const auto *tail =
        dynamic_cast<const ast::ExprNode *>(block.tailExpr.get());
    if (!tail)
      throw IRError("invalid block tail");
    return emitValue(ctx, *tail);
  }
  return {};
}
} // namespace rx::ir
