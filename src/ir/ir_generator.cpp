#include "ir/ir_generator.h"
#include "ir/function_irgen.h"
#include "ir/ir_verifier.h"
#include "ir/irgen_context.h"
#include "ir/llvm_printer.h"
#include "ir/runtime.h"
#include <sstream>
namespace rx::ir {
IRGenerator::IRGenerator(const ast::CrateNode &crate,
                         const semantic::SemanticChecker &checker)
    : crate_(crate), checker_(checker) {}
    
bool IRGenerator::build(Module &module) const {
  error_.clear();
  try {
    if (checker_.hasError())
      throw IRError("cannot generate IR after semantic errors");
    Module result;
    addRuntime(result);
    FunctionRegistry registry;
    registerFunctions(crate_, checker_, result, registry);
    const FunctionInfo *entry = nullptr;
    // All signatures exist before any body is lowered (forward
    // calls/recursion).
    for (const auto &info : registry.all()) {
      if (info.symbol->isFreeFunction() && info.symbol->name == "main")
        entry = &info;
      IRBuilder builder(result, info.index);
      IRgenContext ctx(builder, checker_, registry);
      emitFunctionBody(ctx, info);
    }
    if (!entry)
      throw IRError("missing source main");
    const std::string sourceMain = result.functions.at(entry->index).name;
    Function wrapper;
    wrapper.name = "main";
    wrapper.returnType = Type::I32;
    const auto index = result.functions.size();
    result.functions.push_back(std::move(wrapper));
    IRBuilder builder(result, index);
    builder.call(sourceMain, {});
    builder.ret(Value::integer(Type::I32, 0));
    if (!verifyModule(result, error_))
      return false;
    module = std::move(result);
    return true;
  } catch (const IRError &e) {
    error_ = e.what();
    return false;
  }
}

bool IRGenerator::emit(std::ostream &out) const {
  Module module;
  if (!build(module))
    return false;
  std::ostringstream buffer;
  printLLVM(module, buffer);
  out << buffer.str();
  if (!out) {
    error_ = "cannot write LLVM IR";
    return false;
  }
  return true;
}
} // namespace rx::ir
