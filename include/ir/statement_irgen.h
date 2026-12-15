#pragma once
#include "ir/ir_instruction.h"
namespace rx::ast {
class LetStmtNode;
class BlockExprNode;
} // namespace rx::ast
namespace rx::ir {
struct IRgenContext;
void emitLet(IRgenContext &ctx, const ast::LetStmtNode &stmt);
// Includes the tail expression and returns its value, or unit.
Value emitBlock(IRgenContext &ctx, const ast::BlockExprNode &block);
} // namespace rx::ir
