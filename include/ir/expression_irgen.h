#pragma once
#include "ir/ir_instruction.h"

namespace rx::ast {
class ExprNode;
class IntLitExprNode;
class CallExprNode;
class MethodCallExprNode;
} // namespace rx::ast

namespace rx::ir {
struct IRgenContext;
Value integerLiteral(const ast::IntLitExprNode &literal);
Value emitPlace(IRgenContext &ctx, const ast::ExprNode &expr);
Value emitValue(IRgenContext &ctx, const ast::ExprNode &expr);
Value emitCall(IRgenContext &ctx, const ast::CallExprNode &call);
Value emitMethodCall(IRgenContext &ctx, const ast::MethodCallExprNode &call);
Value emitCoercion(IRgenContext &ctx, Value value,
                   semantic::TypePtr source, semantic::TypePtr target);
} // namespace rx::ir
