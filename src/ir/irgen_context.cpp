#include "ir/irgen_context.h"
#include "ir/type_lowering.h"
namespace rx::ir {
IRgenContext::IRgenContext(IRBuilder &b, const semantic::SemanticChecker &c,
                           const FunctionRegistry &f)
    : builder(b), checker(c), functions(f) {}
Type IRgenContext::typeOf(const ast::ExprNode &expr) const {
  return lowerType(checker.expressionType(expr), builder.types());
}
} // namespace rx::ir
