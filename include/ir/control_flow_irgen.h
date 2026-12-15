#pragma once
#include "ir/ir_instruction.h"

namespace rx::ast {
class IfExprNode;
class ExprNode;
} // namespace rx::ast

namespace rx::ir {
struct IRgenContext;
Value emitIf(IRgenContext &ctx, const ast::IfExprNode &expr);
Value emitLoop(IRgenContext &ctx, const ast::ExprNode &expr);
Value emitShortCircuit(IRgenContext &ctx, Value left,
                       const ast::ExprNode &right, const std::string &op);
} // namespace rx::ir
