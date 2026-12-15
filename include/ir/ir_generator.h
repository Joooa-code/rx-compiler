#pragma once
#include "ir/ir_module.h"
#include <ostream>

namespace rx::ast {
class CrateNode;
}

namespace rx::semantic {
class SemanticChecker;
}

namespace rx::ir {
class IRGenerator {
  const ast::CrateNode &crate_;
  const semantic::SemanticChecker &checker_;
  mutable std::string error_;

public:
  IRGenerator(const ast::CrateNode &crate,
              const semantic::SemanticChecker &checker);
  bool build(Module &module) const;
  bool emit(std::ostream &out) const;
  const std::string &error() const { return error_; }
};
} // namespace rx::ir
