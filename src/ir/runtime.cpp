#include "ir/runtime.h"

namespace rx::ir {
void emitRuntimeDeclarations(std::ostream &out) {
  out << "declare void @println_i32(i32)\n\n";
}
} // namespace rx::ir