#pragma once
#include "ir/irgen_context.h"
#include <string>
namespace rx::ast {
class IfExprNode;
}

namespace rx::ir {
struct IRgenContext;
bool emitIf(IRgenContext &ctx, const ast::IfExprNode &ifExpr,
            std::string &value);
} // namespace rx::ir