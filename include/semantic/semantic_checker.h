#pragma once
#include "context.h"
#include "symbol.h"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace rx::ast {
class ASTNode;
class CrateNode;
class ItemNode;
class FnItemNode;
class StructItemNode;
class ConstItemNode;
class ImplItemNode;
class StmtNode;
class LetStmtNode;
class ExprStmtNode;
class ExprNode;
class TypeNode;
class PathExprNode;
class CallExprNode;
struct PathSegment;
} // namespace rx::ast

namespace rx::semantic {
// 内建容器/数组操作，供 IR 阶段分发。
enum class BuiltinKind {
  None,
  BoxNew,
  VecNew,
  VecLen,
  VecIsEmpty,
  VecPush,
  VecRemove,
  ArrayLen,
  Clone
};

// 方法调用为 receiver 自动插入的借用类别。
enum class AutoBorrow { None, Shared, Mutable };

// 语义阶段保存的方法/关联函数/内建调用解析结果。
struct ResolvedCall {
  FunctionSymbol *function = nullptr;
  BuiltinKind builtin = BuiltinKind::None;
  TypePtr receiver;                 // 选中的 receiver 类型（可能带自动借用）
  std::vector<TypePtr> parameters;  // 不含 receiver 的显式参数
  TypePtr result;
  std::size_t derefCount = 0;       // receiver 上自动解引用的层数
  AutoBorrow borrow = AutoBorrow::None;
};

class SemanticChecker {
private:
  SemanticContext context_;
  // AST expression -> Semantic type
  std::unordered_map<const ast::ExprNode *, TypePtr> expressionTypes_;
  std::unordered_map<const ast::ExprNode *, bool> expressionDiverges_;
  std::unordered_map<const ast::PathExprNode *, Symbol *> pathSymbols_;
  std::unordered_map<const ast::LetStmtNode *, VariableSymbol *> letVariables_;
  std::unordered_map<const ast::FnItemNode *, FunctionSymbol *>
      functionSymbols_;
  std::unordered_map<const ast::FnItemNode *, std::vector<VariableSymbol *>>
      parameterBindings_;
  std::unordered_map<const ast::CallExprNode *, FunctionSymbol *> callTargets_;
  std::unordered_map<const ConstSymbol *, int> constantStates_;
  struct Operation {
    TypePtr receiver;
    std::vector<TypePtr> parameters;
    TypePtr result;
    FunctionSymbol *function = nullptr;
    BuiltinKind builtin = BuiltinKind::None;
  };
  Operation operationFor(TypePtr, const std::string &);
  std::unordered_map<const ast::ExprNode *, ResolvedCall> resolvedCalls_;
  TypePtr resolvePathHead(const ast::PathSegment &);
  TypePtr checkExprImpl(const ast::ExprNode &, TypePtr);
  bool divergesNode(const ast::ASTNode *) const;
  bool computeDivergence(const ast::ExprNode &, const TypePtr &) const;
  bool validateConstant(ConstSymbol &);
  bool constantForm(const ast::ASTNode &, bool magnitude = false);
  std::optional<std::int64_t> constantValue(const ast::ASTNode &,
                                            StructSymbol *);
  std::optional<std::uint32_t> constantLength(const ast::ASTNode &);
  bool hasTrait(const TypePtr &, const std::string &) const;
  void validateStructs(const ast::CrateNode &);

  Scope *currentScope_ = nullptr;
  FunctionSymbol *currentFunction_ = nullptr;
  StructSymbol *currentStruct_ = nullptr;
  enum class LoopKind {
    Loop,
    While,
  };

  struct LoopContext {
    LoopKind kind = LoopKind::Loop;
    // Expected type of the loop expression
    TypePtr expectedType;
    // Common type when no expected type exists.
    TypePtr breakType;
    bool sawBreak = false;
    bool hasNonDivergingBreakOperand = false;
  };

  std::vector<LoopContext> loopStack_;
  // While-condition barrier
  std::vector<std::size_t> loopTargetBarriers_;
  std::vector<std::string> errors_;

public:
  struct PlaceInfo {
    TypePtr type;
    bool place = false;
    bool mutableAccess = false;
    bool shared = false;
  };

  SemanticChecker() = default;
  bool check(const ast::CrateNode &crate);
  PlaceInfo placeInfo(const ast::ExprNode &expr) const;
  bool hasError() const noexcept { return !errors_.empty(); }
  const std::vector<std::string> &errors() const noexcept { return errors_; }
  SemanticContext &context() noexcept { return context_; }
  const SemanticContext &context() const noexcept { return context_; }
  TypePtr expressionType(const ast::ExprNode &expr) const noexcept;
  bool expressionDiverges(const ast::ExprNode &expr) const noexcept;
  // 查询 PathExpr 绑定到的符号；未记录时返回 nullptr
  Symbol *pathSymbol(const ast::PathExprNode &path) const noexcept;
  // 查询 let 语句创建的变量符号；未记录时返回 nullptr
  VariableSymbol *letVariable(const ast::LetStmtNode &stmt) const noexcept;
  // 查询函数声明对应的 FunctionSymbol；未记录时返回 nullptr
  FunctionSymbol *functionSymbol(const ast::FnItemNode &fn) const noexcept;
  // 查询函数体内的参数绑定，self 在第一个；未记录时返回 nullptr
  const std::vector<VariableSymbol *> *
  parameterBindings(const ast::FnItemNode &fn) const noexcept;
  FunctionSymbol *callTarget(const ast::CallExprNode &call) const noexcept;
  // 查询调用点保存的解析结果；未记录时返回 nullptr
  const ResolvedCall *resolvedCall(const ast::ExprNode &expr) const noexcept;

private:
  // establish declarations
  void collectGlobalDeclarations(const ast::CrateNode &crate);
  // get associated items in impl
  void collectImplDeclarations(const ast::CrateNode &crate);
  void checkItems(const ast::CrateNode &crate);
  // Item checking
  void checkItem(const ast::ItemNode &item);
  void checkFunction(const ast::FnItemNode &function);
  void checkStruct(const ast::StructItemNode &structure);
  void checkConst(const ast::ConstItemNode &constant);
  void checkImpl(const ast::ImplItemNode &implementation);
  // Statement checking
  void checkStmt(const ast::StmtNode &stmt);
  void checkLetStmt(const ast::LetStmtNode &stmt);
  void checkExprStmt(const ast::ExprStmtNode &stmt);
  // Expression checking
  TypePtr checkExpr(const ast::ExprNode &expr, TypePtr expected = nullptr);
  PlaceInfo dereferencePlace(PlaceInfo) const;
  bool mutablePlace(const ast::ExprNode &, bool allowTemporary = false) const;
  // Type resolution
  TypePtr resolveType(const ast::TypeNode &type);
  // Name resolution helpers
  Symbol *resolveValue(const std::string &name);
  StructSymbol *resolveStruct(const std::string &name);
  // Symbol creation helpers
  StructSymbol *declareStruct(const ast::StructItemNode &structure);
  FunctionSymbol *declareFunction(const ast::FnItemNode &function,
                                  StructSymbol *owner = nullptr);
  // Loop checking
  LoopContext *currentLoopTarget();
  TypePtr mergeLoopBreakTypes(const TypePtr &lhs, const TypePtr &rhs);
  // Scope management
  void enterScope();
  void leaveScope();
  // Error reporting
  void error(const std::string &message);
};

} // namespace rx::semantic