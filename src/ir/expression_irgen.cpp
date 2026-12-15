#include "ir/expression_irgen.h"
#include "ast.h"
#include "ir/control_flow_irgen.h"
#include "ir/irgen_context.h"
#include "ir/statement_irgen.h"
#include "ir/type_lowering.h"
#include <limits>

namespace rx::ir {
namespace {
const ast::ExprNode &expression(const ast::NodePtr &node) {
  auto *expr = dynamic_cast<const ast::ExprNode *>(node.get());
  if (!expr)
    throw IRError("missing expression operand");
  return *expr;
}

Value scalarValue(IRgenContext &ctx, Value value, semantic::TypePtr &type,
                  bool recursive) {
  while (type && type->isReference()) {
    type = type->elementType();
    value = ctx.builder.load(lowerType(type, ctx.builder.types()), value);
    if (!recursive)
      break;
  }
  return value;
}

Value operation(IRgenContext &ctx, const std::string &op, Value left,
                Value right, semantic::TypePtr leftType,
                semantic::TypePtr rightType) {
  auto &b = ctx.builder;
  const bool comparison = op == "==" || op == "!=" || op == "<" || op == "<=" ||
                          op == ">" || op == ">=";
  if ((op == "==" || op == "!=") && leftType && rightType &&
      leftType->isUnit() && rightType->isUnit())
    return Value::integer(Type::I1, op == "==");
  left = scalarValue(ctx, left, leftType, comparison);
  right = scalarValue(ctx, right, rightType, comparison);
  const bool uns =
      leftType && (leftType->isUnsignedInteger() || leftType->isBool());
  if (comparison) {
    Predicate p = Predicate::Eq;
    if (op == "!=")
      p = Predicate::Ne;
    else if (op == "<")
      p = uns ? Predicate::ULt : Predicate::SLt;
    else if (op == "<=")
      p = uns ? Predicate::ULe : Predicate::SLe;
    else if (op == ">")
      p = uns ? Predicate::UGt : Predicate::SGt;
    else if (op == ">=")
      p = uns ? Predicate::UGe : Predicate::SGe;
    return b.compare(p, left, right);
  }
  Opcode code;
  if (op == "+")
    code = Opcode::Add;
  else if (op == "-")
    code = Opcode::Sub;
  else if (op == "*")
    code = Opcode::Mul;
  else if (op == "/")
    code = uns ? Opcode::UDiv : Opcode::SDiv;
  else if (op == "%")
    code = uns ? Opcode::URem : Opcode::SRem;
  else if (op == "&")
    code = Opcode::And;
  else if (op == "|")
    code = Opcode::Or;
  else if (op == "^")
    code = Opcode::Xor;
  else if (op == "<<")
    code = Opcode::Shl;
  else if (op == ">>")
    code = uns ? Opcode::LShr : Opcode::AShr;
  else
    throw IRError("unsupported binary operator: " + op);
  if (op == "<<" || op == ">>")
    right = b.binary(Opcode::And, right, Value::integer(Type::I32, 31));
  return b.binary(code, left, right);
}

// 如果表达式本身是 place，直接返回原地址
// 否则求值一次，把结果保存到临时栈槽，返回临时地址
Value borrow(IRgenContext &ctx, const ast::ExprNode &expr) {
  if (ctx.checker.placeInfo(expr).place)
    return emitPlace(ctx, expr);
  Value value = emitValue(ctx, expr);
  if (ctx.builder.terminated())
    return {};
  if (value.isVoid())
    throw IRError("borrowing unit temporaries is not implemented");
  Value slot = ctx.builder.stackSlot(value.type);
  ctx.builder.store(value, slot);
  return slot;
}

// 逐层解引用
Value emitBaseAddress(IRgenContext &ctx, const ast::ExprNode &expr,
                      semantic::TypePtr &type) {
  type = ctx.checker.expressionType(expr);
  if (type && type->isReference()) {
    Value address = emitValue(ctx, expr);
    if (ctx.builder.terminated())
      return {};
    while (type && type->isReference()) {
      type = type->elementType();
      if (type && type->isReference())
        address = ctx.builder.load(Type::Ptr, address);
    }
    return address;
  }
  return borrow(ctx, expr);
}
} // namespace

Value integerLiteral(const ast::IntLitExprNode &literal) {
  std::string raw;
  for (char c : literal.rawValue)
    if (c != '_')
      raw += c;
  for (const std::string suffix : {"isize", "usize", "i32", "u32"}) {
    if (raw.size() >= suffix.size() &&
        raw.compare(raw.size() - suffix.size(), suffix.size(), suffix) == 0) {
      raw.resize(raw.size() - suffix.size());
      break;
    }
  }
  unsigned base = 10;
  std::size_t index = 0;
  if (raw.size() > 2 && raw[0] == '0') {
    if (raw[1] == 'x') {
      base = 16;
      index = 2;
    } else if (raw[1] == 'b') {
      base = 2;
      index = 2;
    } else if (raw[1] == 'o') {
      base = 8;
      index = 2;
    }
  }
  if (index == raw.size())
    throw IRError("empty integer literal");
  std::uint64_t magnitude = 0;
  for (; index < raw.size(); ++index) {
    char c = raw[index];
    unsigned digit = c >= '0' && c <= '9'   ? c - '0'
                     : c >= 'a' && c <= 'f' ? c - 'a' + 10
                     : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                            : 99;
    if (digit >= base ||
        magnitude > (std::numeric_limits<std::uint32_t>::max() - digit) / base)
      throw IRError("invalid or overflowing integer literal: " +
                    literal.rawValue);
    magnitude = magnitude * base + digit;
  }
  return Value::integer(Type::I32, static_cast<std::uint32_t>(magnitude));
}
// 返回一个可读写的地址
Value emitPlace(IRgenContext &ctx, const ast::ExprNode &expr) {
  if (expr.kind == ast::ASTNodeType::PathExpr) {
    const auto *s =
        ctx.checker.pathSymbol(static_cast<const ast::PathExprNode &>(expr));
    if (!s || s->kind != semantic::SymbolKind::Variable)
      throw IRError("path is not a variable place");
    auto it = ctx.slots.find(static_cast<const semantic::VariableSymbol *>(s));
    if (it == ctx.slots.end() || it->second.isVoid())
      throw IRError("missing variable storage");
    return it->second;
  }
  if (expr.kind == ast::ASTNodeType::UnaryExpr) {
    const auto &u = static_cast<const ast::UnaryExprNode &>(expr);
    if (u.op == "*")
      return emitValue(ctx, expression(u.expr));
  }
  if (expr.kind == ast::ASTNodeType::FieldExpr) {
    const auto &field = static_cast<const ast::FieldExprNode &>(expr);
    const auto *receiver =
        dynamic_cast<const ast::ExprNode *>(field.receiver.get());
    semantic::TypePtr receiverType;
    Value receiverAddress = emitBaseAddress(ctx, *receiver, receiverType);
    if (ctx.builder.terminated())
      return {};
    if (!receiverType || !receiverType->isStruct() ||
        receiverType->structSymbol() == nullptr)
      throw IRError("field access on non-struct type");
    const auto *symbol = receiverType->structSymbol();
    std::size_t fieldIndex = 0;
    // 查询字段序号
    if (!symbol->lookupFieldIndex(field.name, fieldIndex))
      throw IRError("unknown field: " + field.name);
    Type structType = lowerType(receiverType, ctx.builder.types());
    Value zero = Value::integer(Type::I32, 0);
    Value index = Value::integer(Type::I32, (std::uint32_t)fieldIndex);
    return ctx.builder.gep(structType, receiverAddress, {zero, index});
  }
  if (expr.kind == ast::ASTNodeType::IndexExpr) {
    const auto &indexExpr = static_cast<const ast::IndexExprNode &>(expr);
    const auto *base = dynamic_cast<const ast::ExprNode *>(
        indexExpr.base.get()); // 被下标的表达式
    const auto *index =
        dynamic_cast<const ast::ExprNode *>(indexExpr.index.get());
    semantic::TypePtr baseType;
    Value baseAddress = emitBaseAddress(ctx, *base, baseType);
    if (ctx.builder.terminated())
      return {};
    if (!baseType || !baseType->isArray())
      throw IRError("index on non-array type");
    // 求出下标值
    Value indexValue = emitValue(ctx, *index);
    if (ctx.builder.terminated())
      return {};
    Type arrayType = lowerType(baseType, ctx.builder.types());
    Value zero = Value::integer(Type::I32, 0);
    return ctx.builder.gep(arrayType, baseAddress, {zero, indexValue});
  }
  throw IRError("place lowering is not implemented for AST kind " +
                std::to_string(static_cast<int>(expr.kind)));
}

Value emitCall(IRgenContext &ctx, const ast::CallExprNode &call) {
  auto &b = ctx.builder;
  const auto *target = ctx.checker.callTarget(call);
  if (!target)
    throw IRError("missing resolved call target (container builtins are not "
                  "implemented)");
  std::string name;
  if (target->declaration) {
    const auto *info = ctx.functions.find(*target);
    if (!info)
      throw IRError("unregistered function");
    name = b.module().functions.at(info->index).name;
  } else {
    if (target->name != "get_i32" && target->name != "print_i32" &&
        target->name != "println_i32")
      throw IRError("unsupported builtin: " + target->name);
    name = target->name;
  }
  std::vector<Value> arguments;
  for (const auto &node : call.args) {
    Value value = emitValue(ctx, expression(node));
    if (b.terminated())
      return {};
    if (!value.isVoid())
      arguments.push_back(value);
  }
  return b.call(name, std::move(arguments));
}

Value emitValue(IRgenContext &ctx, const ast::ExprNode &expr) {
  auto &b = ctx.builder;
  if (b.terminated())
    return {};
  switch (expr.kind) {
  case ast::ASTNodeType::UnitLitExpr:
    return {};
  case ast::ASTNodeType::IntLitExpr:
    return integerLiteral(static_cast<const ast::IntLitExprNode &>(expr));
  case ast::ASTNodeType::BoolLitExpr:
    return Value::integer(
        Type::I1, static_cast<const ast::BoolLitExprNode &>(expr).value);
  case ast::ASTNodeType::PathExpr: {
    const auto *s =
        ctx.checker.pathSymbol(static_cast<const ast::PathExprNode &>(expr));
    if (!s)
      throw IRError("unresolved value path");
    if (s->kind == semantic::SymbolKind::Const) {
      const auto *decl =
          dynamic_cast<const ast::ConstItemNode *>(s->declaration);
      if (!decl)
        throw IRError("missing constant declaration");
      // The checker has already rejected constant dependency cycles.
      return emitValue(ctx, expression(decl->value));
    }
    if (s->kind != semantic::SymbolKind::Variable)
      throw IRError("function used as value");
    Type type = ctx.typeOf(expr);
    return type == Type::Void ? Value{} : b.load(type, emitPlace(ctx, expr));
  }
  case ast::ASTNodeType::UnaryExpr: {
    const auto &u = static_cast<const ast::UnaryExprNode &>(expr);
    const auto &operand = expression(u.expr);
    if (u.op == "&" || u.op == "&mut" || u.op == "&&" || u.op == "&&mut") {
      Value address = borrow(ctx, operand);
      if (b.terminated())
        return {};
      if (u.op == "&&" || u.op == "&&mut") {
        Value outer = b.stackSlot(Type::Ptr);
        b.store(address, outer);
        return outer;
      }
      return address;
    }
    Value value = emitValue(ctx, operand);
    if (b.terminated())
      return {};
    if (u.op == "*") {
      Type type = ctx.typeOf(expr);
      return type == Type::Void ? Value{} : b.load(type, value);
    }
    auto type = ctx.checker.expressionType(operand);
    value = scalarValue(ctx, value, type, false);
    if (u.op == "-")
      return b.binary(Opcode::Sub, Value::integer(value.type, 0), value);
    if (u.op == "!")
      return b.binary(
          Opcode::Xor, value,
          Value::integer(value.type, value.type == Type::I1 ? 1 : 0xffffffffu));
    throw IRError("unsupported unary operator: " + u.op);
  }
  case ast::ASTNodeType::BinaryExpr: {
    const auto &binary = static_cast<const ast::BinaryExprNode &>(expr);
    if (binary.operands.empty() ||
        binary.operands.size() != binary.operators.size() + 1)
      throw IRError("malformed binary expression");
    const auto &first = expression(binary.operands.front());
    Value current = emitValue(ctx, first);
    auto currentType = ctx.checker.expressionType(first);
    for (std::size_t i = 0; i < binary.operators.size(); ++i) {
      if (b.terminated())
        return {};
      const auto &right = expression(binary.operands[i + 1]);
      const auto &op = binary.operators[i];
      if (op == "&&" || op == "||")
        current = emitShortCircuit(ctx, current, right, op);
      else {
        Value rightValue = emitValue(ctx, right);
        if (b.terminated())
          return {};
        current = operation(ctx, op, current, rightValue, currentType,
                            ctx.checker.expressionType(right));
      }
      // A reference arithmetic operand becomes a scalar result after one op.
      if (current.type == Type::I1)
        currentType = semantic::Type::makeBool();
      else if (currentType && currentType->isReference())
        currentType = currentType->elementType();
    }
    return current;
  }
  case ast::ASTNodeType::AssignExpr: {
    const auto &a = static_cast<const ast::AssignExprNode &>(expr);
    const auto &left = expression(a.left), &right = expression(a.right);
    Value rhs = emitValue(ctx, right);
    if (b.terminated())
      return {};
    // Unit assignments have effects in RHS only; unit dereference addresses
    // must still be evaluated. No zero-sized data is read or written.
    if (ctx.typeOf(left) == Type::Void) {
      if (left.kind != ast::ASTNodeType::PathExpr)
        emitPlace(ctx, left);
      return {};
    }
    Value address = emitPlace(ctx, left);
    if (b.terminated())
      return {};
    if (a.op != "=") {
      Value old = b.load(ctx.typeOf(left), address);
      rhs = operation(ctx, a.op.substr(0, a.op.size() - 1), old, rhs,
                      ctx.checker.expressionType(left),
                      ctx.checker.expressionType(right));
    }
    b.store(rhs, address);
    return {};
  }
  case ast::ASTNodeType::CastExpr: {
    const auto &cast = static_cast<const ast::CastExprNode &>(expr);
    Value value = emitValue(ctx, expression(cast.expr));
    if (b.terminated())
      return {};
    Type target = ctx.typeOf(expr);
    if (value.type == target)
      return value; // all source integers are 32 bits
    if (value.type == Type::I1 && target == Type::I32)
      return b.zeroExtend(value, target);
    throw IRError("unsupported cast in IR lowering");
  }
  case ast::ASTNodeType::CallExpr:
    return emitCall(ctx, static_cast<const ast::CallExprNode &>(expr));
  case ast::ASTNodeType::BlockExpr:
    return emitBlock(ctx, static_cast<const ast::BlockExprNode &>(expr));
  case ast::ASTNodeType::IfExpr:
    return emitIf(ctx, static_cast<const ast::IfExprNode &>(expr));
  case ast::ASTNodeType::WhileExpr:
  case ast::ASTNodeType::LoopExpr:
    return emitLoop(ctx, expr);
  case ast::ASTNodeType::ReturnExpr: {
    const auto &r = static_cast<const ast::ReturnExprNode &>(expr);
    Value value = r.expr ? emitValue(ctx, expression(r.expr)) : Value{};
    if (!b.terminated())
      b.ret(value);
    return {};
  }
  case ast::ASTNodeType::BreakExpr: {
    if (ctx.loops.empty())
      throw IRError("break outside loop");
    const auto loopIndex = ctx.loops.size() - 1;
    const auto &br = static_cast<const ast::BreakExprNode &>(expr);
    Value value = br.expr ? emitValue(ctx, expression(br.expr)) : Value{};
    if (b.terminated())
      return {};
    auto &loop = ctx.loops.at(loopIndex);
    if (loop.resultType != Type::Void)
      b.store(value, loop.resultSlot);
    loop.hasBreak = true;
    b.branch(loop.breakBlock);
    return {};
  }
  case ast::ASTNodeType::ContinueExpr:
    if (ctx.loops.empty())
      throw IRError("continue outside loop");
    b.branch(ctx.loops.back().continueBlock);
    return {};
  case ast::ASTNodeType::FieldExpr:
  case ast::ASTNodeType::IndexExpr: {
    Value address = emitPlace(ctx, expr);
    if (ctx.builder.terminated())
      return {};
    return ctx.builder.load(ctx.typeOf(expr), address);
  }
  case ast::ASTNodeType::StructExpr: {
    const auto &structure = static_cast<const ast::StructExprNode &>(expr);
    semantic::TypePtr valueType = ctx.checker.expressionType(expr);
    if (!valueType || !valueType->isStruct() ||
        valueType->structSymbol() == nullptr)
      throw IRError("struct expression has no struct type");
    const auto *symbol = valueType->structSymbol();
    // semantic -> IR，登记到当前模块的类型表
    Type structType = lowerType(valueType, ctx.builder.types());
    Value temporary = ctx.builder.stackSlot(structType);
    Value zero = Value::integer(Type::I32, 0);
    for (const auto &field : structure.fields) {
      const auto *fieldExpr =
          dynamic_cast<const ast::ExprNode *>(field.expr.get());
      if (fieldExpr == nullptr)
        throw IRError("invalid struct field initializer");
      Value value = emitValue(ctx, *fieldExpr);
      if (ctx.builder.terminated())
        return {};
      // 查字段序号
      std::size_t fieldIndex = 0;
      if (!symbol->lookupFieldIndex(field.name, fieldIndex))
        throw IRError("unknown struct field: " + field.name);
      Value index =
          Value::integer(Type::I32, static_cast<std::uint32_t>(fieldIndex));
      // gep得字段地址
      Value address = ctx.builder.gep(structType, temporary, {zero, index});
      ctx.builder.store(value, address);
    }
    return ctx.builder.load(structType, temporary);
  }
  case ast::ASTNodeType::ArrayExpr: {
    const auto &array = static_cast<const ast::ArrayExprNode &>(expr);
    semantic::TypePtr valueType = ctx.checker.expressionType(expr);
    if (!valueType || !valueType->isArray())
      throw IRError("array expression has no array type");
    Type arrayType = lowerType(valueType, ctx.builder.types());
    Value temporary = ctx.builder.stackSlot(arrayType);
    Value zero = Value::integer(Type::I32, 0);
    for (std::size_t i = 0; i < array.elements.size(); ++i) {
      const auto *element =
          dynamic_cast<const ast::ExprNode *>(array.elements[i].get());
      if (element == nullptr)
        throw IRError("invalid array element");
      Value value = emitValue(ctx, *element);
      if (ctx.builder.terminated())
        return {};
      Value index = Value::integer(Type::I32, static_cast<std::uint32_t>(i));
      Value address = ctx.builder.gep(arrayType, temporary, {zero, index});
      ctx.builder.store(value, address);
    }
    return ctx.builder.load(arrayType, temporary);
  }
  case ast::ASTNodeType::ArrayRepeat: {
    const auto &repeat = static_cast<const ast::ArrayRepeatNode &>(expr);
    const auto *element =
        dynamic_cast<const ast::ExprNode *>(repeat.element.get());
    if (element == nullptr)
      throw IRError("invalid array repeat element");
    semantic::TypePtr valueType = ctx.checker.expressionType(expr);
    if (!valueType || !valueType->isArray())
      throw IRError("array repeat has no array type");
    Type arrayType = lowerType(valueType, ctx.builder.types());
    Value temporary = ctx.builder.stackSlot(arrayType);
    Value value = emitValue(ctx, *element);
    if (ctx.builder.terminated())
      return {};
    Value zero = Value::integer(Type::I32, 0);
    for (std::uint32_t i = 0; i < valueType->arrayLength(); ++i) {
      Value index = Value::integer(Type::I32, i);
      Value address = ctx.builder.gep(arrayType, temporary, {zero, index});
      ctx.builder.store(value, address);
    }
    return ctx.builder.load(arrayType, temporary);
  }

  default:
    throw IRError("expression lowering is not implemented for AST kind " +
                  std::to_string(static_cast<int>(expr.kind)));
  }
}
} // namespace rx::ir
