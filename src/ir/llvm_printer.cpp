#include "ir/llvm_printer.h"
#include "ir/ir_type.h"
#include <iomanip>
#include <sstream>

namespace rx::ir {
namespace {
// 类型打印辅助函数
std::string typeName(Type t, const TypeTable &types) {
  switch (t.kind) {
  case TypeKind::Void:
    return "void";
  case TypeKind::Unit:
    return "{}";
  case TypeKind::I1:
    return "i1";
  case TypeKind::I8:
    return "i8";
  case TypeKind::I32:
    return "i32";
  case TypeKind::Ptr:
    return "ptr";
  case TypeKind::Array: {
    const TypeInfo &info = types.info(t);
    return "[" + std::to_string(info.length) + " x " +
           typeName(info.element, types) + "]";
  }
  case TypeKind::Struct:
    return "%" + types.info(t).name;
  }
}

std::string valueText(const Value &v) {
  if (v.kind == ValueKind::Local)
    return "%" + v.name;
  if (v.kind == ValueKind::Global)
    return "@" + v.name;
  if (v.kind == ValueKind::Integer)
    return std::to_string(v.bits);
  if (v.kind == ValueKind::Null)
    return "null";
  return {};
}

const char *opcodeName(Opcode op) {
  switch (op) {
  case Opcode::Add:
    return "add";
  case Opcode::Sub:
    return "sub";
  case Opcode::Mul:
    return "mul";
  case Opcode::SDiv:
    return "sdiv";
  case Opcode::UDiv:
    return "udiv";
  case Opcode::SRem:
    return "srem";
  case Opcode::URem:
    return "urem";
  case Opcode::And:
    return "and";
  case Opcode::Or:
    return "or";
  case Opcode::Xor:
    return "xor";
  case Opcode::Shl:
    return "shl";
  case Opcode::AShr:
    return "ashr";
  case Opcode::LShr:
    return "lshr";
  default:
    return "<invalid-opcode>";
  }
}

const char *predicateName(Predicate p) {
  switch (p) {
  case Predicate::Eq:
    return "eq";
  case Predicate::Ne:
    return "ne";
  case Predicate::SLt:
    return "slt";
  case Predicate::SLe:
    return "sle";
  case Predicate::SGt:
    return "sgt";
  case Predicate::SGe:
    return "sge";
  case Predicate::ULt:
    return "ult";
  case Predicate::ULe:
    return "ule";
  case Predicate::UGt:
    return "ugt";
  case Predicate::UGe:
    return "uge";
  }
}
// 打印函数签名
void signature(const Function &f, const TypeTable &types, std::ostream &out,
               bool names) {
  out << typeName(f.returnType, types) << " @" << f.name << '(';
  for (std::size_t n = 0; n < f.parameters.size(); ++n) {
    if (n)
      out << ", ";
    out << typeName(f.parameters[n].type, types);
    // define -> names == true
    // declare -> names == false
    if (names)
      out << ' ' << valueText(f.parameters[n]);
  }
  if (f.variadic) {
    if (!f.parameters.empty())
      out << ", ";
    out << "...";
  }
  out << ')';
}

void instruction(const Instruction &i, const Module &m, std::ostream &out) {
  out << "  ";
  if (!i.result.isVoid())
    out << valueText(i.result) << " = ";
  switch (i.opcode) {
  case Opcode::Alloca:
    out << "alloca " << typeName(i.type, m.types);
    break;
  case Opcode::Load:
    out << "load " << typeName(i.type, m.types) << ", ptr "
        << valueText(i.operands[0]);
    break;
  case Opcode::Store:
    out << "store " << typeName(i.type, m.types) << ' '
        << valueText(i.operands[0]) << ", ptr " << valueText(i.operands[1]);
    break;
  case Opcode::ICmp:
    out << "icmp " << predicateName(i.predicate) << ' '
        << typeName(i.type, m.types) << ' ' << valueText(i.operands[0]) << ", "
        << valueText(i.operands[1]);
    break;
  case Opcode::ZExt:
    out << "zext " << typeName(i.operands[0].type, m.types) << ' '
        << valueText(i.operands[0]) << " to " << typeName(i.type, m.types);
    break;
  case Opcode::Call: {
    const auto *callee = m.findFunction(i.callee);
    out << "call " << typeName(i.type, m.types);
    if (callee->variadic) {
      out << " (";
      for (std::size_t n = 0; n < callee->parameters.size(); ++n) {
        if (n)
          out << ", ";
        out << typeName(callee->parameters[n].type, m.types);
      }
      if (!callee->parameters.empty())
        out << ", ";
      out << "...)";
    }
    out << " @" << i.callee << '(';
    for (std::size_t n = 0; n < i.operands.size(); ++n) {
      if (n)
        out << ", ";
      out << typeName(i.operands[n].type, m.types) << ' '
          << valueText(i.operands[n]);
    }
    out << ')';
    break;
  }
  case Opcode::Branch:
    out << "br label %" << i.targets[0];
    break;
  case Opcode::CondBranch:
    out << "br i1 " << valueText(i.operands[0]) << ", label %" << i.targets[0]
        << ", label %" << i.targets[1];
    break;
  case Opcode::Return:
    out << "ret ";
    if (i.operands.empty())
      out << "void";
    else
      out << typeName(i.operands[0].type, m.types) << ' '
          << valueText(i.operands[0]);
    break;
  case Opcode::GetElementPtr:
    out << "getelementptr " << typeName(i.type, m.types) << ", ptr "
        << valueText(i.operands[0]);
    for (std::size_t n = 1; n < i.operands.size(); ++n) {
      out << ", " << typeName(i.operands[n].type, m.types) << ' '
          << valueText(i.operands[n]);
    }
    break;
  case Opcode::Unreachable:
    out << "unreachable";
    break;
  default:
    out << opcodeName(i.opcode) << ' ' << typeName(i.type, m.types) << ' '
        << valueText(i.operands[0]) << ", " << valueText(i.operands[1]);
    break;
  }
  out << '\n';
}
} // namespace

void printLLVM(const Module &m, std::ostream &out) {
  out << "target datalayout = \"" << m.dataLayout << "\"\n";
  out << "target triple = \"" << m.targetTriple << "\"\n\n";
  for (const auto &info : m.types.all()) {
    if (info.kind != TypeKind::Struct)
      continue;
    out << "%" << info.name << " = type { ";
    for (std::size_t i = 0; i < info.fields.size(); ++i) {
      if (i != 0)
        out << ", ";
      out << typeName(info.fields[i], m.types);
    }
    out << " }\n";
  }
  for (const auto &g : m.strings) {
    out << '@' << g.name << " = private unnamed_addr constant ["
        << g.bytes.size() << " x i8] c\"";
    // Encode every byte: quotes, slashes and controls need no special cases.
    std::ostringstream bytes;
    for (unsigned char c : g.bytes)
      bytes << '\\' << std::hex << std::uppercase << std::setw(2)
            << std::setfill('0') << unsigned(c);
    out << bytes.str() << "\", align 1\n";
  }
  out << '\n';

  for (const auto &f : m.functions) {
    if (f.external) {
      out << "declare ";
      signature(f, m.types, out, false);
      out << "\n\n";
      continue;
    }
    out << "define ";
    if (f.internal)
      out << "internal ";
    signature(f, m.types, out, true);
    out << " {\n";
    for (const auto &b : f.blocks) {
      out << b.name << ":\n";
      for (const auto &i : b.instructions)
        instruction(i, m, out);
    }
    out << "}\n\n";
  }
}
} // namespace rx::ir
