#include "ir/function_codegen.h"
namespace rx::ir {
bool FunctionRegistry::add(FunctionInfo info) {
  if (info.symbol == nullptr)
    return false;
  auto inserted = index_.emplace(info.symbol, functions_.size());
  if (!inserted.second)
    return false;
  functions_.push_back(std::move(info));
  return true;
}

const FunctionInfo *FunctionRegistry::find(const semantic::FunctionSymbol &symbol) const {
  auto it = index_.find(&symbol);
  if (it == index_.end())
    return nullptr;
  return &functions_[it->second];
}

const std::vector<FunctionInfo> &FunctionRegistry::all() const { return functions_; }

bool FunctionRegistry::empty() const { return functions_.empty(); }

std::size_t FunctionRegistry::size() const { return functions_.size(); }
} // namespace rx::ir