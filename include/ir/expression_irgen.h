#pragma once
#include "ast.h"
#include "ir/irgen_context.h"
#include "ir/type_lowering.h"
#include "semantic/semantic_checker.h"
#include "ir/control_flow_irgen.h"
#include <ostream>
#include <string>

namespace rx::ast {
class ExprNode;
class CallExprNode;
class IntLitExprNode;
} // namespace rx::ast

namespace rx::semantic {
class SemanticChecker;
}

namespace rx::ir {
struct IRgenContext;
std::string integerLiteralText(const ast::IntLitExprNode &literal);
bool emitPlace(IRgenContext &ctx, const ast::ExprNode &expr,
               std::string &place);
bool emitValue(IRgenContext &ctx, const ast::ExprNode &expr,
               std::string &value);
bool emitCall(IRgenContext &ctx, const ast::CallExprNode &call,
              std::string &value);

} // namespace rx::ir