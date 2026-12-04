#include "ir/expression_irgen.h"
#include "ir/type_lowering.h"

namespace rx::ir {
std::string integerLiteralText(const ast::IntLitExprNode &literal) {
  return literal.rawValue;
}

// 返回变量的地址
bool emitPlace(IRgenContext &ctx, const ast::ExprNode &expr,
               std::string &place) {
  if (expr.kind != ast::ASTNodeType::PathExpr)
    return false;
  const auto &path = static_cast<const ast::PathExprNode &>(expr);
  const auto *symbol = ctx.checker.pathSymbol(path);
  if (symbol == nullptr || symbol->kind != semantic::SymbolKind::Variable)
    return false;
  const auto *variable = static_cast<const semantic::VariableSymbol *>(symbol);
  auto binding = ctx.bindings.find(variable);
  if (binding == ctx.bindings.end())
    return false;

  if (!binding->second.isPointer) {
    const std::string type = lowerType(variable->type);
    if (type.empty())
      return false;
    const std::string slot = ctx.freshName(variable->name);
    ctx.out << "  " << slot << " = alloca " << type << "\n";
    ctx.out << "  store " << type << " " << binding->second.name << ", ptr "
            << slot << "\n";
    binding->second.name = slot;
    binding->second.isPointer = true;
  }
  place = binding->second.name;
  return true;
}

bool emitValue(IRgenContext &ctx, const ast::ExprNode &expr,
               std::string &value) {
  if (expr.kind == ast::ASTNodeType::IntLitExpr) {
    value = integerLiteralText(static_cast<const ast::IntLitExprNode &>(expr));
    return true;
  }
  if (expr.kind == ast::ASTNodeType::PathExpr) {
    const auto &path = static_cast<const ast::PathExprNode &>(expr);
    const auto *symbol = ctx.checker.pathSymbol(path);
    if (symbol == nullptr || symbol->kind != semantic::SymbolKind::Variable)
      return false;
    const auto *variable =
        static_cast<const semantic::VariableSymbol *>(symbol);
    auto binding = ctx.bindings.find(variable);
    if (binding == ctx.bindings.end())
      return false;
    if (!binding->second.isPointer) {
      value = binding->second.name;
      return true;
    }
    const std::string type = lowerType(variable->type);
    const std::string temp = ctx.freshName("t");
    ctx.out << "  " << temp << " = load " << type << ", ptr "
            << binding->second.name << "\n";
    value = temp;
    return true;
  }
  if (expr.kind == ast::ASTNodeType::BinaryExpr) {
    const auto &binary = static_cast<const ast::BinaryExprNode &>(expr);
    if (binary.operands.empty() ||
        binary.operators.size() + 1 != binary.operands.size())
      return false;
    const auto *first =
        dynamic_cast<const ast::ExprNode *>(binary.operands[0].get());
    if (first == nullptr)
      return false;
    std::string currentValue;
    if (!emitValue(ctx, *first, currentValue))
      return false;
    for (std::size_t i = 0; i < binary.operators.size(); ++i) {
      const auto *right =
          dynamic_cast<const ast::ExprNode *>(binary.operands[i + 1].get());
      if (right == nullptr)
        return false;
      std::string rightValue;
      if (!emitValue(ctx, *right, rightValue))
        return false;
      const std::string &op = binary.operators[i];
      const auto *leftExpr =
          dynamic_cast<const ast::ExprNode *>(binary.operands[i].get());
      const auto operandTypePtr = ctx.checker.expressionType(*leftExpr);
      const std::string operandType = lowerType(operandTypePtr);
      const std::string resultType =
          lowerType(ctx.checker.expressionType(expr));
      if (operandType.empty() || resultType.empty())
        return false;
      const bool unsignedOperand =
          operandTypePtr != nullptr && operandTypePtr->isUnsignedInteger();

      std::string instruction;
      if (op == "+")
        instruction = "add";
      else if (op == "-")
        instruction = "sub";
      else if (op == "*")
        instruction = "mul";
      else if (op == "/")
        instruction = unsignedOperand ? "udiv" : "sdiv";
      else if (op == "%")
        instruction = unsignedOperand ? "urem" : "srem";
      else if (op == "&")
        instruction = "and";
      else if (op == "|")
        instruction = "or";
      else if (op == "^")
        instruction = "xor";
      else if (op == "<<")
        instruction = "shl";
      else if (op == ">>")
        instruction = unsignedOperand ? "lshr" : "ashr";
      else if (op == "==" || op == "!=" || op == "<" || op == "<=" ||
               op == ">" || op == ">=") {
        std::string predicate;
        if (op == "==")
          predicate = "eq";
        else if (op == "!=")
          predicate = "ne";
        else if (op == "<")
          predicate = unsignedOperand ? "ult" : "slt";
        else if (op == "<=")
          predicate = unsignedOperand ? "ule" : "sle";
        else if (op == ">")
          predicate = unsignedOperand ? "ugt" : "sgt";
        else
          predicate = unsignedOperand ? "uge" : "sge";
        const std::string temp = ctx.freshName("t");
        ctx.out << "  " << temp << " = icmp " << predicate << " " << operandType
                << " " << currentValue << ", " << rightValue << "\n";
        currentValue = temp;
        continue;
      } else {
        return false;
      }
      const std::string temp = ctx.freshName("t");
      ctx.out << "  " << temp << " = " << instruction << " " << resultType
              << " " << currentValue << ", " << rightValue << "\n";
      currentValue = temp;
    }
    value = currentValue;
    return true;
  }
  if (expr.kind == ast::ASTNodeType::CallExpr) {
    return emitCall(ctx, static_cast<const ast::CallExprNode &>(expr), value);
  }
  if (expr.kind == ast::ASTNodeType::IfExpr) {
    return emitIf(ctx, static_cast<const ast::IfExprNode &>(expr), value);
  }
  if (expr.kind == ast::ASTNodeType::AssignExpr) {
    const auto &assign = static_cast<const ast::AssignExprNode &>(expr);
    if (assign.op != "=")
      return false;
    const auto *left = dynamic_cast<const ast::ExprNode *>(assign.left.get());
    const auto *right = dynamic_cast<const ast::ExprNode *>(assign.right.get());
    std::string rightValue;
    if (!emitValue(ctx, *right, rightValue))
      return false;
    std::string place;
    if (!emitPlace(ctx, *left, place))
      return false;
    const std::string type = lowerType(ctx.checker.expressionType(*right));
    if (type.empty())
      return false;
    ctx.out << "  store " << type << " " << rightValue << ", ptr " << place
            << "\n";
    value.clear();
    return true;
  }
  if (expr.kind == ast::ASTNodeType::ReturnExpr) {
    const auto &ret = static_cast<const ast::ReturnExprNode &>(expr);
    if (ret.expr != nullptr) {
      const auto *valueExpr =
          dynamic_cast<const ast::ExprNode *>(ret.expr.get());
      std::string value;
      if (valueExpr == nullptr || !emitValue(ctx, *valueExpr, value))
        return false;
      ctx.out << "  ret " << ctx.currentReturnType << " " << value << "\n";
    } else {
      ctx.out << "  ret void\n";
    }
    ctx.terminated = true;
    value.clear();
    return true;
  }

  return false;
}

bool emitCall(IRgenContext &ctx, const ast::CallExprNode &call,
              std::string &value) {
  const auto *callee = ctx.checker.callTarget(call);
  if (callee == nullptr)
    return false;
  std::string functionName;
  std::string returnType;
  std::vector<std::string> parameterTypes;
  if (callee->declaration == nullptr) {
    functionName = callee->name;
    returnType = lowerType(callee->returnType);
    if (returnType.empty())
      return false;
    for (const auto &parameter : callee->parameters) {
      const std::string type = lowerType(parameter.type);
      if (type.empty())
        return false;
      parameterTypes.push_back(type);
    }
  } else {
    const FunctionInfo *info = ctx.functions.find(*callee);
    if (info == nullptr)
      return false;
    functionName = info->irName;
    returnType = info->returnType;
    parameterTypes = info->parameterTypes;
  }

  if (call.args.size() != parameterTypes.size())
    return false;
  std::vector<std::string> argumentValues;
  argumentValues.reserve(call.args.size());
  for (std::size_t i = 0; i < call.args.size(); ++i) {
    const auto *arg = dynamic_cast<const ast::ExprNode *>(call.args[i].get());
    if (arg == nullptr)
      return false;
    std::string argumentValue;
    if (!emitValue(ctx, *arg, argumentValue))
      return false;
    argumentValues.push_back(std::move(argumentValue));
  }

  std::string resultTemp;
  if (returnType == "void") {
    ctx.out << "  call void @" << functionName << "(";
  } else {
    resultTemp = ctx.freshName("t");
    ctx.out << "  " << resultTemp << " = call " << returnType << " @"
            << functionName << "(";
  }
  for (std::size_t i = 0; i < argumentValues.size(); ++i) {
    if (i != 0)
      ctx.out << ", ";
    ctx.out << parameterTypes[i] << " " << argumentValues[i];
  }
  ctx.out << ")\n";
  if (returnType == "void")
    value.clear();
  else
    value = resultTemp;
  return true;
}
} // namespace rx::ir