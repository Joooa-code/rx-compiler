#include "ir/runtime.h"
#include "ir/ir_builder.h"
namespace rx::ir {
void addRuntime(Module &module) {
  module.strings.push_back({".rx.fmt", std::string("%d\0", 3)});
  module.strings.push_back({".rx.fmtln", std::string("%d\n\0", 4)});
  Function printfFn;
  printfFn.name = "printf";
  printfFn.returnType = Type::I32;
  printfFn.external = true;
  printfFn.variadic = true;
  printfFn.parameters = {Value::local(Type::Ptr, "arg0")};
  module.functions.push_back(printfFn);
  printfFn.name = "scanf";
  module.functions.push_back(printfFn);

  Function mallocFn;
  mallocFn.name = "malloc";
  mallocFn.returnType = Type::Ptr;
  mallocFn.external = true;
  mallocFn.parameters = {Value::local(Type::I32, "size")};
  module.functions.push_back(mallocFn);

  for (const std::string name : {"memcpy", "memmove"}) {
    Function f;
    f.name = name;
    f.returnType = Type::Ptr;
    f.external = true;
    f.parameters = {Value::local(Type::Ptr, "dst"),
                    Value::local(Type::Ptr, "src"),
                    Value::local(Type::I32, "size")};
    module.functions.push_back(std::move(f));
  }

  for (const std::string name : {"get_i32", "print_i32", "println_i32"}) {
    Function f;
    f.name = name;
    f.returnType = name == "get_i32" ? Type::I32 : Type::Void;
    // Keep the builtin names and C-compatible signatures specified by Rx.
    if (name != "get_i32")
      f.parameters = {Value::local(Type::I32, "arg0")};
    const auto index = module.functions.size();
    module.functions.push_back(std::move(f));
    IRBuilder b(module, index);
    if (name == "get_i32") {
      Value slot = b.stackSlot(Type::I32);
      b.store(Value::integer(Type::I32, 0), slot);
      b.call("scanf", {Value::global(".rx.fmt"), slot});
      b.ret(b.load(Type::I32, slot));
    } else {
      b.call("printf",
             {Value::global(name == "print_i32" ? ".rx.fmt" : ".rx.fmtln"),
              Value::local(Type::I32, "arg0")});
      b.ret();
    }
  }
}
} // namespace rx::ir
