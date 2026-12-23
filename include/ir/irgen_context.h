#pragma once
#include "ir/function_irgen.h"
#include "ir/ir_builder.h"
#include "semantic/semantic_checker.h"

namespace rx::ir {
class HeapHelpers;

struct LoopTarget {
  std::size_t breakBlock;
  std::size_t continueBlock;
  Type resultType;  // loop表达式的值类型
  Value resultSlot;  // 合并break value的栈槽
  bool hasBreak = false;
  semantic::TypePtr resultSemanticType;  // break值需要的语义目标类型
};

struct IRgenContext {
  IRBuilder &builder;
  const semantic::SemanticChecker &checker;
  const FunctionRegistry &functions;
  std::unordered_map<const semantic::VariableSymbol *, Value> slots;
  std::vector<LoopTarget> loops;
  const semantic::FunctionSymbol *function = nullptr;  // 当前正在生成的函数
  HeapHelpers *helpers = nullptr;  // 递归clone/equality辅助函数缓存
  IRgenContext(IRBuilder &builder, const semantic::SemanticChecker &checker,
               const FunctionRegistry &functions);
  Type typeOf(const ast::ExprNode &expr) const;
};
} // namespace rx::ir
