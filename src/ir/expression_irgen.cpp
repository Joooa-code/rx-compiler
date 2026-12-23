#include "ir/expression_irgen.h"
#include "ast.h"
#include "ir/control_flow_irgen.h"
#include "ir/heap_irgen.h"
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

Value temporaryAddress(IRgenContext &ctx, Value value) {
  Value slot = ctx.builder.stackSlot(value.type);
  ctx.builder.store(value, slot);
  return slot;
}

// 逐层解引用
Value emitBaseAddress(IRgenContext &ctx, const ast::ExprNode &expr,
                      semantic::TypePtr &type) {
  type = ctx.checker.expressionType(expr);
  Value address = borrow(ctx, expr);
  if (ctx.builder.terminated())
    return {};
  // Reference 和 Box 都使用指针表示，需要逐层解引用到实际值地址。
  while (type && (type->isReference() || type->isBox())) {
    address = ctx.builder.load(Type::Ptr, address);
    if (ctx.builder.terminated())
      return {};
    type = type->elementType();
  }
  return address;
}

// 剥去count层引用
semantic::TypePtr peelDeref(semantic::TypePtr type, std::size_t count) {
  while (count > 0) {
    if (!type || (!type->isReference() && !type->isBox()))
      return nullptr;
    type = type->elementType();
    --count;
  }
  return type;
}

// 找到receiver最终值地址
Value receiverBaseAddress(IRgenContext &ctx, const ast::ExprNode &receiver,
                          semantic::TypePtr receiverType,
                          std::size_t derefCount) {
  auto &b = ctx.builder;
  // receiver是place，返回地址，receiver是临时值，求值存入临时栈槽
  Value address = borrow(ctx, receiver);
  if (b.terminated())
    return {};
  semantic::TypePtr type = receiverType;
  for (std::size_t i = 0; i < derefCount; ++i) {
    if (!type || (!type->isReference() && !type->isBox()))
      throw IRError("invalid method receiver dereference");
    address = b.load(Type::Ptr, address);
    if (b.terminated())
      return {};
    type = type->elementType();
  }
  return address;
}

// 为内建方法找到容器本身的地址
Value builtinContainerAddress(IRgenContext &ctx, const ast::ExprNode &receiver,
                              semantic::TypePtr receiverType,
                              semantic::TypePtr baseType,
                              std::size_t derefCount,
                              semantic::AutoBorrow borrowKind) {
  Value address = receiverBaseAddress(ctx, receiver, receiverType, derefCount);
  if (ctx.builder.terminated())
    return {};
  if (borrowKind == semantic::AutoBorrow::None && baseType &&
      (baseType->isReference() || baseType->isBox()))
    address = ctx.builder.load(Type::Ptr, address);
  return address;
}

// 判断是否是聚合相等
bool aggregateEquality(semantic::TypePtr type) {
  while (type && type->isReference())
    type = type->elementType();
  return type && (type->isStruct() || type->isArray() || type->isBox() ||
                  type->isVec());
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
    return ctx.slots.at(static_cast<const semantic::VariableSymbol *>(s));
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
    const auto *symbol = receiverType->structSymbol();
    std::size_t fieldIndex = 0;
    // 查询字段序号
    symbol->lookupFieldIndex(field.name, fieldIndex);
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
    // 求出下标值
    Value indexValue = emitValue(ctx, *index);
    if (ctx.builder.terminated())
      return {};
    if (baseType->isVec()) {
      Type elementType =
          lowerType(baseType->elementType(), ctx.builder.types());
      return emitVecIndexAddress(ctx, baseAddress, indexValue, elementType);
    }
    Type arrayType = lowerType(baseType, ctx.builder.types());
    Value zero = Value::integer(Type::I32, 0);
    return ctx.builder.gep(arrayType, baseAddress, {zero, indexValue});
  }
  throw IRError("place lowering is not implemented for AST kind " +
                std::to_string(static_cast<int>(expr.kind)));
}

Value emitCall(IRgenContext &ctx, const ast::CallExprNode &call) {
  auto &b = ctx.builder;
  // Box::<T>::new / Vec::<T>::new
  const auto *resolved = ctx.checker.resolvedCall(call);
  if (resolved && resolved->builtin == semantic::BuiltinKind::BoxNew) {
    const ast::ExprNode &argument = expression(call.args.front());
    Value value = emitValue(ctx, argument);
    if (b.terminated())
      return {};
    value = emitCoercion(ctx, value, ctx.checker.expressionType(argument),
                         resolved->parameters.at(0));
    return emitBoxNew(ctx, value);
  }
  if (resolved && resolved->builtin == semantic::BuiltinKind::VecNew) {
    return emitVecNew(ctx);
  }
  // 显式内建调用
  if (resolved && resolved->builtin != semantic::BuiltinKind::None) {
    const ast::ExprNode &receiverArgument = expression(call.args.front());
    Value receiver = emitValue(ctx, receiverArgument);
    if (b.terminated())
      return {};
    receiver = emitCoercion(ctx, receiver,
                            ctx.checker.expressionType(receiverArgument),
                            resolved->receiver);
    switch (resolved->builtin) {
    case semantic::BuiltinKind::ArrayLen: {
      semantic::TypePtr arrayType = resolved->receiver;
      while (arrayType && (arrayType->isReference() || arrayType->isBox()))
        arrayType = arrayType->elementType();
      return Value::integer(Type::I32, arrayType->arrayLength());
    }
    case semantic::BuiltinKind::VecLen:
      return emitVecLen(ctx, receiver);
    case semantic::BuiltinKind::VecIsEmpty:
      return emitVecIsEmpty(ctx, receiver);
    case semantic::BuiltinKind::VecPush: {
      const ast::ExprNode &elementArgument = expression(call.args[1]);
      Value element = emitValue(ctx, elementArgument);
      if (b.terminated())
        return {};
      element = emitCoercion(ctx, element,
                             ctx.checker.expressionType(elementArgument),
                             resolved->parameters.at(0));
      emitVecPush(ctx, receiver, element);
      return {};
    }
    case semantic::BuiltinKind::VecRemove: {
      const ast::ExprNode &indexArgument = expression(call.args[1]);
      Value index = emitValue(ctx, indexArgument);
      if (b.terminated())
        return {};
      index =
          emitCoercion(ctx, index, ctx.checker.expressionType(indexArgument),
                       resolved->parameters.at(0));
      semantic::TypePtr vecType = resolved->receiver;
      while (vecType && (vecType->isReference() || vecType->isBox()))
        vecType = vecType->elementType();
      return emitVecRemove(ctx, receiver, index,
                           lowerType(vecType->elementType(), b.types()));
    }
    case semantic::BuiltinKind::Clone:
      return emitClone(ctx, resolved->result, receiver);
    case semantic::BuiltinKind::BoxNew:
    case semantic::BuiltinKind::VecNew:
    case semantic::BuiltinKind::None:
      break;
    }
    throw IRError("unsupported builtin call");
  }
  const auto *target = ctx.checker.callTarget(call);
  std::string name;
  if (target->declaration) {
    const auto *info = ctx.functions.find(*target);
    name = b.module().functions.at(info->index).name;
  } else {
    if (target->name != "get_i32" && target->name != "print_i32" &&
        target->name != "println_i32")
      throw IRError("unsupported builtin: " + target->name);
    name = target->name;
  }
  std::vector<semantic::TypePtr> parameters;
  if (target->isMethod()) {
    semantic::TypePtr receiver =
        semantic::Type::makeStruct(target->ownerStruct);
    if (target->receiverKind == semantic::ReceiverKind::SharedReference ||
        target->receiverKind == semantic::ReceiverKind::MutableReference)
      receiver = semantic::Type::makeReference(
          receiver,
          target->receiverKind == semantic::ReceiverKind::MutableReference);
    parameters.push_back(std::move(receiver));
  }
  for (const auto &parameter : target->parameters)
    parameters.push_back(parameter.type);
  std::vector<Value> arguments;
  for (std::size_t i = 0; i < call.args.size(); ++i) {
    const ast::ExprNode &argument = expression(call.args[i]);
    Value value = emitValue(ctx, argument);
    if (b.terminated())
      return {};
    if (i < parameters.size())
      value = emitCoercion(ctx, value, ctx.checker.expressionType(argument),
                           parameters[i]);
    if (!value.isVoid())
      arguments.push_back(value);
  }
  return b.call(name, std::move(arguments));
}

Value emitMethodCall(IRgenContext &ctx, const ast::MethodCallExprNode &call) {
  auto &b = ctx.builder;
  const auto *resolved = ctx.checker.resolvedCall(call);
  const ast::ExprNode &receiver = expression(call.receiver);
  semantic::TypePtr receiverType = ctx.checker.expressionType(receiver);
  semantic::TypePtr baseType = peelDeref(receiverType, resolved->derefCount);
  if (resolved->builtin != semantic::BuiltinKind::None) {
    // 内建方法分发
    switch (resolved->builtin) {
    case semantic::BuiltinKind::ArrayLen: {
      Value address =
          builtinContainerAddress(ctx, receiver, receiverType, baseType,
                                  resolved->derefCount, resolved->borrow);
      if (b.terminated())
        return {};
      semantic::TypePtr arrayType = baseType;
      while (arrayType && (arrayType->isReference() || arrayType->isBox()))
        arrayType = arrayType->elementType();
      return Value::integer(Type::I32, arrayType->arrayLength());
    }
    case semantic::BuiltinKind::VecLen: {
      Value address =
          builtinContainerAddress(ctx, receiver, receiverType, baseType,
                                  resolved->derefCount, resolved->borrow);
      if (b.terminated())
        return {};
      return emitVecLen(ctx, address);
    }
    case semantic::BuiltinKind::VecIsEmpty: {
      Value address =
          builtinContainerAddress(ctx, receiver, receiverType, baseType,
                                  resolved->derefCount, resolved->borrow);
      if (b.terminated())
        return {};
      return emitVecIsEmpty(ctx, address);
    }
    case semantic::BuiltinKind::VecPush: {
      // 取得vec地址
      Value address =
          builtinContainerAddress(ctx, receiver, receiverType, baseType,
                                  resolved->derefCount, resolved->borrow);
      if (b.terminated())
        return {};
      // 参数求值
      const ast::ExprNode &argument = expression(call.args.at(0));
      Value element = emitValue(ctx, argument);
      if (b.terminated())
        return {};
      // 参数类型转换
      element = emitCoercion(ctx, element, ctx.checker.expressionType(argument),
                             resolved->parameters.at(0));
      emitVecPush(ctx, address, element);
      return {};
    }
    case semantic::BuiltinKind::VecRemove: {
      Value address =
          builtinContainerAddress(ctx, receiver, receiverType, baseType,
                                  resolved->derefCount, resolved->borrow);
      if (b.terminated())
        return {};
      const ast::ExprNode &argument = expression(call.args.at(0));
      Value index = emitValue(ctx, argument);
      if (b.terminated())
        return {};
      index = emitCoercion(ctx, index, ctx.checker.expressionType(argument),
                           resolved->parameters.at(0));
      semantic::TypePtr vecType = baseType;
      while (vecType && (vecType->isReference() || vecType->isBox()))
        vecType = vecType->elementType();
      Type elementType = lowerType(vecType->elementType(), b.types());
      return emitVecRemove(ctx, address, index, elementType);
    }
    case semantic::BuiltinKind::Clone: {
      Value source =
          builtinContainerAddress(ctx, receiver, receiverType, baseType,
                                  resolved->derefCount, resolved->borrow);
      if (b.terminated())
        return {};
      return emitClone(ctx, resolved->result, source);
    }
    case semantic::BuiltinKind::BoxNew:
    case semantic::BuiltinKind::VecNew:
    case semantic::BuiltinKind::None:
      break;
    }
    throw IRError("unsupported builtin method");
  }
  // 如果不是内建方法
  const auto *function = resolved->function;
  // 找到已注册function
  const auto *info = ctx.functions.find(*function);
  const std::string name = b.module().functions.at(info->index).name;
  std::vector<Value> arguments;
  Value baseAddress =
      receiverBaseAddress(ctx, receiver, receiverType, resolved->derefCount);
  if (b.terminated())
    return {};
  // &mut self / &self
  if (resolved->borrow != semantic::AutoBorrow::None) {
    // 传地址
    arguments.push_back(baseAddress);
  } else {
    // self / mut self
    Type type = lowerType(baseType, b.types());
    if (type != Type::Void)
      // 传值
      arguments.push_back(b.load(type, baseAddress));
  }
  for (std::size_t i = 0; i < call.args.size(); ++i) {
    const ast::ExprNode &argument = expression(call.args[i]);
    Value value = emitValue(ctx, argument);
    if (b.terminated())
      return {};
    if (i < resolved->parameters.size())
      value = emitCoercion(ctx, value, ctx.checker.expressionType(argument),
                           resolved->parameters[i]);
    if (!value.isVoid())
      arguments.push_back(value);
  }
  return b.call(name, std::move(arguments));
}

// 隐式转换
Value emitCoercion(IRgenContext &ctx, Value value, semantic::TypePtr source,
                   semantic::TypePtr target) {
  auto &b = ctx.builder;
  if (value.isVoid() || value.kind == ValueKind::None)
    return value;
  if (target->isReference()) {
    if (source->isReference() || source->isBox()) {
      semantic::TypePtr current = source->elementType();
      Value address = value;
      // 逐层剥引用/Box
      while (current && (current->isReference() || current->isBox()) &&
             !semantic::sameType(current, target->elementType())) {
        address = b.load(Type::Ptr, address);
        current = current->elementType();
      }
      if (current && semantic::sameType(current, target->elementType()))
        return address;
    }
    throw IRError("unsupported reference coercion");
  }

  Type lowered = lowerType(target, b.types());
  if (value.type == lowered)
    return value;

  throw IRError("unsupported coercion");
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
    const auto &first = expression(binary.operands.front());
    Value current = emitValue(ctx, first);
    auto currentType = ctx.checker.expressionType(first);
    for (std::size_t i = 0; i < binary.operators.size(); ++i) {
      if (b.terminated())
        return {};
      const auto &right = expression(binary.operands[i + 1]);
      const auto &op = binary.operators[i];
      semantic::TypePtr rightType = ctx.checker.expressionType(right);
      if (op == "&&" || op == "||")
        current = emitShortCircuit(ctx, current, right, op);

      else if ((op == "==" || op == "!=") && (aggregateEquality(currentType) ||
                                              aggregateEquality(rightType))) {
        // 为左右元素分配临时地址
        Value leftAddress = temporaryAddress(ctx, current);
        Value rightValue = emitValue(ctx, right);
        if (b.terminated())
          return {};
        Value rightAddress = temporaryAddress(ctx, rightValue);
        Value equal = emitEquality(ctx, currentType, leftAddress, rightAddress);
        if (op == "==")
          current = equal;
        else
          // 对结果取反
          current = b.binary(Opcode::Xor, equal, Value::integer(Type::I1, 1));
        currentType = semantic::Type::makeBool();
        continue;
      } else {
        Value rightValue = emitValue(ctx, right);
        if (b.terminated())
          return {};
        current = operation(ctx, op, current, rightValue, currentType,
                            ctx.checker.expressionType(right));
      }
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
    if (a.op == "=")
      rhs = emitCoercion(ctx, rhs, ctx.checker.expressionType(right),
                         ctx.checker.expressionType(left));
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
  case ast::ASTNodeType::MethodCallExpr:
    return emitMethodCall(ctx,
                          static_cast<const ast::MethodCallExprNode &>(expr));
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
    if (!b.terminated()) {
      if (r.expr && ctx.function)
        value = emitCoercion(ctx, value,
                             ctx.checker.expressionType(expression(r.expr)),
                             ctx.function->returnType);
      b.ret(value);
    }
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
    if (loop.resultType != Type::Void) {
      if (br.expr)
        value = emitCoercion(ctx, value,
                             ctx.checker.expressionType(expression(br.expr)),
                             loop.resultSemanticType);
      b.store(value, loop.resultSlot);
    }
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
    const auto *symbol = valueType->structSymbol();
    // semantic -> IR，登记到当前模块的类型表
    Type structType = lowerType(valueType, ctx.builder.types());
    Value temporary = ctx.builder.stackSlot(structType);
    Value zero = Value::integer(Type::I32, 0);
    for (const auto &field : structure.fields) {
      const auto *fieldExpr =
          dynamic_cast<const ast::ExprNode *>(field.expr.get());
      Value value = emitValue(ctx, *fieldExpr);
      if (ctx.builder.terminated())
        return {};
      // 查字段序号
      std::size_t fieldIndex = 0;
      symbol->lookupFieldIndex(field.name, fieldIndex);
      const auto *fieldInfo = symbol->lookupField(field.name);
      value = emitCoercion(ctx, value, ctx.checker.expressionType(*fieldExpr),
                           fieldInfo->type);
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
    Type arrayType = lowerType(valueType, ctx.builder.types());
    Value temporary = ctx.builder.stackSlot(arrayType);
    Value zero = Value::integer(Type::I32, 0);
    for (std::size_t i = 0; i < array.elements.size(); ++i) {
      const auto *element =
          dynamic_cast<const ast::ExprNode *>(array.elements[i].get());
      Value value = emitValue(ctx, *element);
      if (ctx.builder.terminated())
        return {};
      value = emitCoercion(ctx, value, ctx.checker.expressionType(*element),
                           valueType->elementType());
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
    semantic::TypePtr valueType = ctx.checker.expressionType(expr);
    Type arrayType = lowerType(valueType, ctx.builder.types());
    Value temporary = ctx.builder.stackSlot(arrayType);
    Value value = emitValue(ctx, *element);
    if (ctx.builder.terminated())
      return {};
    value = emitCoercion(ctx, value, ctx.checker.expressionType(*element),
                         valueType->elementType());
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
