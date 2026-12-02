#pragma once
#include "ast.h"
#include "ir/expression_codegen.h"
#include "ir/function_codegen.h"
#include "ir/irgen_context.h"
#include "ir/runtime.h"
#include "ir/type_lowering.h"
#include "semantic/semantic_checker.h"
#include <ostream>

namespace rx::ast {
class CrateNode;
}

namespace rx::semantic {
class SemanticChecker;
}

namespace rx::ir {
bool emitFunctionBody(IRgenContext &ctx, const FunctionInfo &info);

class IRGenerator {
private:
  const ast::CrateNode &crate_;
  const semantic::SemanticChecker &checker_;

public:
  IRGenerator(const ast::CrateNode &crate,
              const semantic::SemanticChecker &checker);
  bool emit(std::ostream &out) const;
  static bool emitLet(IRgenContext &ctx, const ast::LetStmtNode &let);
};

} // namespace rx::ir