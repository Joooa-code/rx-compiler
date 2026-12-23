#pragma once
#include "ir/ir_instruction.h"
#include "semantic/type.h"
#include <string>
#include <unordered_map>

namespace rx::ir {
struct IRgenContext;
struct Module;
// clone辅助函数缓存
class HeapHelpers {
  Module &module_;
  std::unordered_map<std::string, std::string> cloneNames_;
  std::unordered_map<std::string, std::string> equalityNames_;
  unsigned nextHelper_ = 0;

public:
  explicit HeapHelpers(Module &module);
  std::string cloneHelper(IRgenContext &ctx, const semantic::TypePtr &type);
  std::string equalityHelper(IRgenContext &ctx, const semantic::TypePtr &type);
};
 
Value emitAlloc(IRgenContext &ctx, Type type);
Value emitBoxNew(IRgenContext &ctx, Value value);
Value emitVecNew(IRgenContext &ctx);
Value emitVecLen(IRgenContext &ctx, Value vecAddress);
Value emitVecIsEmpty(IRgenContext &ctx, Value vecAddress);
Value emitVecIndexAddress(IRgenContext &ctx, Value vecAddress, Value index,
                          Type elementType);
void emitVecPush(IRgenContext &ctx, Value vecAddress, Value element);
Value emitVecRemove(IRgenContext &ctx, Value vecAddress, Value index,
                    Type elementType);
Value emitClone(IRgenContext &ctx, const semantic::TypePtr &type,
                Value sourceAddress);
Value emitEquality(IRgenContext &ctx, const semantic::TypePtr &type, Value left,
                   Value right);

} // namespace rx::ir