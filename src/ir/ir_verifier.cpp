#include "ir/ir_verifier.h"
#include "ir/ir_builder.h"
#include <algorithm>
#include <cctype>
#include <unordered_map>
#include <unordered_set>

namespace rx::ir {
namespace {
void require(bool condition, const std::string &message) {
  if (!condition)
    throw IRError(message);
}

bool identifier(const std::string &s) {
  if (s.empty())
    return false;
  auto head = [](unsigned char c) {
    return std::isalpha(c) || c == '_' || c == '.' || c == '$';
  };
  if (!head(s[0]))
    return false;
  for (unsigned char c : s)
    if (!head(c) && !std::isdigit(c) && c != '-')
      return false;
  return true;
}

bool validType(const Module &m, Type t) {
  if (!m.types.valid(t))
    return false;
  if (t.kind == TypeKind::Array) {
    const TypeInfo &info = m.types.info(t);
    if (info.element == Type::Void)
      return false;
    return validType(m, info.element);
  }
  if (t.kind == TypeKind::Struct) {
    const TypeInfo &info = m.types.info(t);
    for (Type field : info.fields) {
      if (field == Type::Void)
        return false;
      if (!validType(m, field))
        return false;
    }
  }
  return true;
}

bool noValue(const Value &v) {
  return v.type == Type::Void && v.kind == ValueKind::None && v.name.empty() &&
         v.bits == 0;
}

struct Definition {
  Type type;
  std::size_t block;
  std::size_t instruction;
  bool parameter;
};

void verifyFunction(const Module &m, const Function &f,
                    const std::unordered_set<std::string> &globals) {
  require(validType(m, f.returnType), "invalid return type");
  require(!f.external || (f.blocks.empty() && !f.internal),
          "invalid external declaration");
  std::unordered_set<std::string> names;
  std::unordered_map<std::string, Definition> defs;
  for (const auto &p : f.parameters) {
    require(validType(m, p.type) && !p.isVoid() && p.kind == ValueKind::Local &&
                identifier(p.name),
            "invalid parameter");
    require(names.insert(p.name).second, "duplicate parameter name");
    defs.emplace(p.name, Definition{p.type, 0, 0, true});
  }
  if (f.external)
    return;
  require(!f.blocks.empty(), "function has no entry block");
  const auto count = f.blocks.size();
  std::unordered_map<std::string, std::size_t> labels;
  for (std::size_t b = 0; b < count; ++b) {
    const auto &block = f.blocks[b];
    require(identifier(block.name) && names.insert(block.name).second,
            "invalid or duplicate block name");
    labels.emplace(block.name, b);
    require(block.terminated(), "unterminated block " + block.name);
    for (std::size_t n = 0; n < block.instructions.size(); ++n) {
      const auto &i = block.instructions[n];
      require(!i.isTerminator() || n + 1 == block.instructions.size(),
              "instruction follows terminator");
      require(validType(m, i.type), "invalid instruction type");
      if (!i.result.isVoid()) {
        require(validType(m, i.result.type) &&
                    i.result.kind == ValueKind::Local &&
                    identifier(i.result.name),
                "invalid instruction result");
        require(names.insert(i.result.name).second,
                "duplicate local name: " + i.result.name);
        defs.emplace(i.result.name, Definition{i.result.type, b, n, false});
      } else
        require(noValue(i.result), "malformed void result");
    }
  }
  // Labels share LLVM's local identifier namespace with parameters/results.
  require(names.size() == defs.size() + labels.size(),
          "colliding local identifiers");
  std::vector<std::vector<std::size_t>> predecessors(count), successors(count);
  for (std::size_t b = 0; b < count; ++b) {
    const auto &block = f.blocks[b];
    for (const auto &i : block.instructions) {
      const auto op = i.opcode;
      auto arity = [&](std::size_t operands, std::size_t targets) {
        require(i.operands.size() == operands && i.targets.size() == targets,
                "wrong instruction arity in " + block.name);
      };
      auto resultType = [&](Type t) {
        require(i.result.type == t, "incorrect result type in " + block.name);
      };
      if (op != Opcode::Call)
        require(i.callee.empty(), "callee on non-call instruction");
      if (op != Opcode::Branch && op != Opcode::CondBranch)
        require(i.targets.empty(), "targets on non-branch instruction");
      for (const auto &v : i.operands) {
        require(validType(m, v.type) && !v.isVoid(), "void or invalid operand");
        if (v.kind == ValueKind::Local) {
          auto d = defs.find(v.name);
          require(d != defs.end() && d->second.type == v.type,
                  "undefined or mistyped local: " + v.name);
        } else if (v.kind == ValueKind::Global) {
          require(v.type == Type::Ptr && globals.count(v.name),
                  "undefined global: " + v.name);
        } else if (v.kind == ValueKind::Integer) {
          require(isInteger(v.type) &&
                      (bitWidth(v.type) == 32 ||
                       v.bits < (1u << bitWidth(v.type))) &&
                      v.name.empty(),
                  "invalid integer constant");
        } else
          throw IRError("invalid value operand");
      }
      switch (op) {
      case Opcode::Alloca:
        arity(0, 0);
        require(b == 0 && i.type != Type::Void,
                "alloca must be in entry with a storage type");
        resultType(Type::Ptr);
        break;
      case Opcode::Load:
        arity(1, 0);
        require(i.type != Type::Void && i.operands[0].type == Type::Ptr,
                "invalid load");
        resultType(i.type);
        break;
      case Opcode::Store:
        arity(2, 0);
        require(i.operands[0].type == i.type && i.operands[1].type == Type::Ptr,
                "invalid store");
        resultType(Type::Void);
        break;
      case Opcode::ICmp:
        arity(2, 0);
        require(isInteger(i.type) && i.operands[0].type == i.type &&
                    i.operands[1].type == i.type,
                "invalid comparison operands");
        require(i.predicate >= Predicate::Eq && i.predicate <= Predicate::UGe,
                "invalid comparison predicate");
        resultType(Type::I1);
        break;
      case Opcode::ZExt:
        arity(1, 0);
        require(isInteger(i.type) && isInteger(i.operands[0].type) &&
                    bitWidth(i.type) > bitWidth(i.operands[0].type),
                "invalid extension");
        resultType(i.type);
        break;
      case Opcode::Call: {
        require(i.targets.empty(), "call has targets");
        const auto *callee = m.findFunction(i.callee);
        require(callee && callee->returnType == i.type,
                "unknown or mistyped callee");
        require(i.operands.size() >= callee->parameters.size() &&
                    (callee->variadic ||
                     i.operands.size() == callee->parameters.size()),
                "call argument count mismatch");
        for (std::size_t n = 0; n < callee->parameters.size(); ++n)
          require(i.operands[n].type == callee->parameters[n].type,
                  "call argument type mismatch");
        resultType(i.type);
        break;
      }
      case Opcode::Branch:
        arity(0, 1);
        resultType(Type::Void);
        break;
      case Opcode::CondBranch:
        arity(1, 2);
        require(i.operands[0].type == Type::I1, "branch condition is not i1");
        resultType(Type::Void);
        break;
      case Opcode::Return:
        arity(f.returnType == Type::Void ? 0 : 1, 0);
        if (!i.operands.empty())
          require(i.operands[0].type == f.returnType, "return type mismatch");
        resultType(Type::Void);
        break;
      case Opcode::Unreachable:
        arity(0, 0);
        resultType(Type::Void);
        break;
      case Opcode::GetElementPtr: {
        require(i.operands.size() >= 2,
                "gep requires base and index");
        require(i.operands[0].type == Type::Ptr,
                "gep base must be ptr");
        require(validType(m, i.type),
                "invalid gep source type");
        require(i.type != Type::Void && i.type != Type::Unit,
                "invalid gep source type");
        resultType(Type::Ptr);

        Type current = i.type;

        for (std::size_t n = 1; n < i.operands.size(); ++n) {
          const Value &index = i.operands[n];

          require(index.type == Type::I32,
                  "gep index must be i32");

          if (n == 1)
            continue;

          if (current.kind == TypeKind::Array) {
            const TypeInfo &info = m.types.info(current);
            current = info.element;
            continue;
          }

          if (current.kind == TypeKind::Struct) {
            require(index.kind == ValueKind::Integer,
                    "struct gep index must be constant");

            const TypeInfo &info = m.types.info(current);

            require(index.bits < info.fields.size(),
                    "struct gep index out of range");

            current = info.fields[index.bits];
            continue;
          }

          throw IRError("gep index path through non-aggregate type");
        }

        break;
      }
      default:
        require(op >= Opcode::Add && op <= Opcode::LShr, "unknown opcode");
        arity(2, 0);
        require(isInteger(i.type) && i.operands[0].type == i.type &&
                    i.operands[1].type == i.type,
                "invalid binary operands");
        resultType(i.type);
        break;
      }
      for (const auto &target : i.targets) {
        auto t = labels.find(target);
        require(t != labels.end(), "unknown branch label: " + target);
        require(t->second != 0, "entry block must not have predecessors");
        successors[b].push_back(t->second);
        predecessors[t->second].push_back(b);
      }
    }
  }
  std::vector<bool> reachable(count, false);
  std::vector<std::size_t> work{0};
  reachable[0] = true;
  for (std::size_t n = 0; n < work.size(); ++n)
    for (auto b : successors[work[n]])
      if (!reachable[b]) {
        reachable[b] = true;
        work.push_back(b);
      }
  std::vector<std::vector<bool>> dom(count, reachable);
  dom[0].assign(count, false);
  dom[0][0] = true;
  bool changed;
  do {
    changed = false;
    for (std::size_t b = 1; b < count; ++b)
      if (reachable[b]) {
        auto next = reachable;
        for (auto p : predecessors[b])
          if (reachable[p])
            for (std::size_t k = 0; k < count; ++k)
              next[k] = next[k] && dom[p][k];
        next[b] = true;
        if (next != dom[b]) {
          dom[b] = std::move(next);
          changed = true;
        }
      }
  } while (changed);
  for (std::size_t b = 0; b < count; ++b)
    for (std::size_t n = 0; n < f.blocks[b].instructions.size(); ++n)
      for (const auto &v : f.blocks[b].instructions[n].operands)
        if (v.kind == ValueKind::Local) {
          const auto &d = defs.at(v.name);
          if (d.parameter)
            continue;
          if (d.block == b)
            require(d.instruction < n, "use before definition: " + v.name);
          else if (reachable[b])
            require(reachable[d.block] && dom[b][d.block],
                    "definition does not dominate use: " + v.name);
        }
}
} // namespace

bool verifyModule(const Module &module, std::string &error) {
  error.clear();
  try {
    require(module.targetTriple == "riscv32-unknown-none-elf",
            "incorrect target triple");
    require(module.dataLayout == "e-m:e-p:32:32-i64:64-n32-S128",
            "incorrect RV32 data layout");
    std::unordered_set<std::string> names, globals;
    for (const auto &g : module.strings) {
      require(identifier(g.name) && names.insert(g.name).second,
              "invalid or duplicate global name");
      require(!g.bytes.empty() && g.bytes.back() == '\0',
              "global string lacks terminator");
      globals.insert(g.name);
    }
    for (const auto &f : module.functions)
      require(identifier(f.name) && names.insert(f.name).second,
              "invalid or duplicate function name");
    for (const auto &f : module.functions) {
      try {
        verifyFunction(module, f, globals);
      } catch (const IRError &e) {
        throw IRError("function " + f.name + ": " + e.what());
      }
    }
    return true;
  } catch (const IRError &e) {
    error = e.what();
    return false;
  }
}
} // namespace rx::ir
