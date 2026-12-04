#include "ir/ir_generator.h"

namespace rx::ir {
IRGenerator::IRGenerator(const ast::CrateNode &crate,
                         const semantic::SemanticChecker &checker)
    : crate_(crate), checker_(checker) {}
bool IRGenerator::emit(std::ostream &out) const {
  std::vector<const ast::FnItemNode *> functions;
  FunctionRegistry registry;
  for (const auto &item : crate_.items) {
    if (!item || item->kind != ast::ASTNodeType::FnItem)
      continue;
    const auto *fn = dynamic_cast<const ast::FnItemNode *>(item.get());
    if (fn == nullptr)
      continue;
    const auto *symbol = checker_.functionSymbol(*fn);
    if (symbol == nullptr || symbol->declaration != fn)
      continue;

    FunctionInfo info;
    info.node = fn;
    info.symbol = symbol;
    if (symbol->name == "main")
      info.irName = "__rx_main";
    else
      info.irName = symbol->name;
    info.returnType = lowerType(symbol->returnType);
    if (info.returnType.empty())
      return false;
    for (const auto &parameter : symbol->parameters) {
      const std::string type = lowerType(parameter.type);
      if (type.empty())
        return false;
      info.parameterTypes.push_back(type);
      info.parameterNames.push_back("%arg." + parameter.name);
    }
    info.bindings = checker_.parameterBindings(*fn);
    const auto expected =
        symbol->parameters.size() + (symbol->isMethod() ? 1 : 0);
    if (info.bindings == nullptr || info.bindings->size() != expected)
      return false;
    if (!registry.add(std::move(info)))
      return false;
  }

  out << "target triple = \"riscv32-unknown-none-elf\"\n\n";
  emitRuntimeDeclarations(out);
  for (const auto &info : registry.all()) {
    IRgenContext ctx{out, checker_, registry};
    if (!emitFunctionBody(ctx, info))
      return false;
  }
  out << "define i32 @main() {\n";
  out << "entry:\n";
  out << "  call void @__rx_main()\n";
  out << "  ret i32 0\n";
  out << "}\n";

  return true;
}

} // namespace rx::ir