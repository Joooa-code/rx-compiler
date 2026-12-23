#include "ir/heap_irgen.h"
#include "ir/data_layout.h"
#include "ir/ir_builder.h"
#include "ir/ir_module.h"
#include "ir/irgen_context.h"
#include "ir/type_lowering.h"

namespace rx::ir {
namespace {
// 计算结构体字段地址
Value fieldAddress(IRgenContext &ctx, Value address, Type type,
                   std::uint32_t field) {
  Value zero = Value::integer(Type::I32, 0);
  Value index = Value::integer(Type::I32, field);
  return ctx.builder.gep(type, address, {zero, index});
}

// 获取内建Vec结构体类型
Type vecType(IRgenContext &ctx) { return ctx.builder.types().vec(); }

// 计算Vec元素大小
Value elementSize(IRgenContext &ctx, Type elementType) {
  Layout layout = layoutOf(elementType, ctx.builder.types());
  return Value::integer(Type::I32, layout.size);
}
} // namespace

Value emitAlloc(IRgenContext &ctx, Type type) {
  Layout layout = layoutOf(type, ctx.builder.types());
  const std::uint32_t size = layout.size == 0 ? 1 : layout.size;
  return ctx.builder.call("malloc", {Value::integer(Type::I32, size)});
}

// Box在IR中就是ptr
Value emitBoxNew(IRgenContext &ctx, Value value) {
  Value address = emitAlloc(ctx, value.type);
  ctx.builder.store(value, address);
  return address;
}

/*
  %slot = alloca %rx.builtin.Vec
  %data_addr = getelementptr %rx.builtin.Vec, ptr %slot, i32 0, i32 0
  store ptr null, ptr %data_addr
  %len_addr = getelementptr %rx.builtin.Vec, ptr %slot, i32 0, i32 1
  store i32 0, ptr %len_addr
  %cap_addr = getelementptr %rx.builtin.Vec, ptr %slot, i32 0, i32 2
  store i32 0, ptr %cap_addr
  %vec = load %rx.builtin.Vec, ptr %slot
*/
// 初始化Vec的三个字段
Value emitVecNew(IRgenContext &ctx) {
  Type type = vecType(ctx);
  Value slot = ctx.builder.stackSlot(type);
  ctx.builder.store(Value::nullPtr(), fieldAddress(ctx, slot, type, 0));
  ctx.builder.store(Value::integer(Type::I32, 0),
                    fieldAddress(ctx, slot, type, 1));
  ctx.builder.store(Value::integer(Type::I32, 0),
                    fieldAddress(ctx, slot, type, 2));
  return ctx.builder.load(type, slot);
}

// 读取Vec的len字段
Value emitVecLen(IRgenContext &ctx, Value vecAddress) {
  Type type = vecType(ctx);
  Value address = fieldAddress(ctx, vecAddress, type, 1);
  return ctx.builder.load(Type::I32, address);
}

// 判断Vec是否为空
Value emitVecIsEmpty(IRgenContext &ctx, Value vecAddress) {
  Value length = emitVecLen(ctx, vecAddress);
  return ctx.builder.compare(Predicate::Eq, length,
                             Value::integer(Type::I32, 0));
}

// 计算元素地址
Value emitVecIndexAddress(IRgenContext &ctx, Value vecAddress, Value index,
                          Type elementType) {
  Type type = vecType(ctx);
  Value dataAddress = fieldAddress(ctx, vecAddress, type, 0);
  Value data = ctx.builder.load(Type::Ptr, dataAddress);
  return ctx.builder.gep(elementType, data, {std::move(index)});
}

// push
void emitVecPush(IRgenContext &ctx, Value vecAddress, Value element) {
  auto &b = ctx.builder;
  Type type = vecType(ctx);
  Type elementType = element.type;
  Value dataAddress = fieldAddress(ctx, vecAddress, type, 0);
  Value lengthAddress = fieldAddress(ctx, vecAddress, type, 1);
  Value capacityAddress = fieldAddress(ctx, vecAddress, type, 2);
  // 获取地址后读取
  Value data = b.load(Type::Ptr, dataAddress);
  Value length = b.load(Type::I32, lengthAddress);
  Value capacity = b.load(Type::I32, capacityAddress);
  const std::size_t growBlock = b.createBlock();
  const std::size_t readyBlock = b.createBlock();
  // 判断是否有空间
  Value hasCapacity = b.compare(Predicate::SLt, length, capacity);
  b.condBranch(hasCapacity, readyBlock, growBlock);
  b.setInsertPoint(growBlock);
  // 首次容量为 4，之后按 2 倍增长
  Value capacitySlot = b.stackSlot(Type::I32);
  Value empty =
      b.compare(Predicate::Eq, capacity, Value::integer(Type::I32, 0));
  const std::size_t zeroBlock = b.createBlock();
  const std::size_t doubleBlock = b.createBlock();
  const std::size_t capacityDone = b.createBlock();
  b.condBranch(empty, zeroBlock, doubleBlock);
  // 容量为0
  b.setInsertPoint(zeroBlock);
  b.store(Value::integer(Type::I32, 4), capacitySlot);
  b.branch(capacityDone);
  // 容量 * 2
  b.setInsertPoint(doubleBlock);
  b.store(b.binary(Opcode::Mul, capacity, Value::integer(Type::I32, 2)),
          capacitySlot);
  b.branch(capacityDone);
  b.setInsertPoint(capacityDone);

  Value newCapacity = b.load(Type::I32, capacitySlot);
  Value size = elementSize(ctx, elementType);
  // 计算总字节数
  Value bytes = b.binary(Opcode::Mul, newCapacity, size);
  Value newData = b.call("malloc", {bytes});

  const std::size_t copyBlock = b.createBlock();
  const std::size_t growDone = b.createBlock();
  // 有无旧数据
  Value hasOld =
      b.compare(Predicate::SGt, length, Value::integer(Type::I32, 0));
  b.condBranch(hasOld, copyBlock, growDone);

  b.setInsertPoint(copyBlock);
  Value oldBytes = b.binary(Opcode::Mul, length, size);
  b.call("memcpy", {newData, data, oldBytes});
  b.branch(growDone);

  b.setInsertPoint(growDone);
  b.store(newData, dataAddress);
  b.store(newCapacity, capacityAddress);
  b.branch(readyBlock);

  b.setInsertPoint(readyBlock);
  data = b.load(Type::Ptr, dataAddress);
  // 计算新数据写入位置
  Value elementAddress = b.gep(elementType, data, {length});
  // 写入新数据
  b.store(element, elementAddress);
  Value newLength = b.binary(Opcode::Add, length, Value::integer(Type::I32, 1));
  b.store(newLength, lengthAddress);
}

// remove
Value emitVecRemove(IRgenContext &ctx, Value vecAddress, Value index,
                    Type elementType) {
  auto &b = ctx.builder;
  Type type = vecType(ctx);
  Value dataAddress = fieldAddress(ctx, vecAddress, type, 0);
  Value lengthAddress = fieldAddress(ctx, vecAddress, type, 1);
  Value data = b.load(Type::Ptr, dataAddress);
  Value length = b.load(Type::I32, lengthAddress);
  // 被删除的数据的地址
  Value elementAddress = b.gep(elementType, data, {index});
  Value removed = b.load(elementType, elementAddress);

  Value one = Value::integer(Type::I32, 1);
  // 判断是否需要移动后续元素
  Value remaining = b.binary(Opcode::Sub, length, index);
  remaining = b.binary(Opcode::Sub, remaining, one);

  const std::size_t moveBlock = b.createBlock();
  const std::size_t doneBlock = b.createBlock();
  Value hasRemaining =
      b.compare(Predicate::SGt, remaining, Value::integer(Type::I32, 0));
  b.condBranch(hasRemaining, moveBlock, doneBlock);
  // 移动后续元素
  b.setInsertPoint(moveBlock);
  Value next = b.binary(Opcode::Add, index, one);
  Value source = b.gep(elementType, data, {next});
  Value bytes = b.binary(Opcode::Mul, remaining, elementSize(ctx, elementType));
  b.call("memmove", {elementAddress, source, bytes});
  b.branch(doneBlock);

  b.setInsertPoint(doneBlock);
  Value newLength = b.binary(Opcode::Sub, length, one);
  b.store(newLength, lengthAddress);
  return removed;
}

namespace {
// 结构体逐字段clone
Value emitCloneInline(IRgenContext &ctx, const semantic::TypePtr &type,
                      Value sourceAddress);
// 结构体逐字段比较
Value emitEqualityInline(IRgenContext &ctx, const semantic::TypePtr &type,
                         Value left, Value right);

IRgenContext helperContext(IRgenContext &parent, IRBuilder &builder) {
  IRgenContext context(builder, parent.checker, parent.functions);
  context.helpers = parent.helpers;
  return context;
}
} // namespace

HeapHelpers::HeapHelpers(Module &module) : module_(module) {}

// 若某类型无对应克隆函数，创建并生成结构体，反之返回结构名
std::string HeapHelpers::cloneHelper(IRgenContext &ctx,
                                     const semantic::TypePtr &type) {
  const std::string key = semantic::typeToString(type);
  auto found = cloneNames_.find(key);
  if (found != cloneNames_.end())
    return found->second;

  Function helper;
  helper.name = "__rx_clone_" + std::to_string(++nextHelper_);
  helper.returnType = lowerType(type, module_.types);
  helper.internal = true;
  helper.parameters = {Value::local(Type::Ptr, "arg0")};
  const std::size_t index = module_.functions.size();
  module_.functions.push_back(std::move(helper));
  cloneNames_.emplace(key, module_.functions.at(index).name);

  IRBuilder builder(module_, index);
  IRgenContext helperCtx = helperContext(ctx, builder);
  // 取源对象地址
  Value source = builder.function().parameters.front();
  Value result = emitCloneInline(helperCtx, type, source);
  if (!builder.terminated())
    builder.ret(result);
  // 返回克隆辅助函数名字
  return module_.functions.at(index).name;
}

std::string HeapHelpers::equalityHelper(IRgenContext &ctx,
                                        const semantic::TypePtr &type) {
  const std::string key = semantic::typeToString(type);
  auto found = equalityNames_.find(key);
  if (found != equalityNames_.end())
    return found->second;

  Function helper;
  helper.name = "__rx_eq_" + std::to_string(++nextHelper_);
  helper.returnType = Type::I1;
  helper.internal = true;
  helper.parameters = {Value::local(Type::Ptr, "arg0"),
                       Value::local(Type::Ptr, "arg1")};
  const std::size_t index = module_.functions.size();
  module_.functions.push_back(std::move(helper));
  equalityNames_.emplace(key, module_.functions.at(index).name);

  IRBuilder builder(module_, index);
  IRgenContext helperCtx = helperContext(ctx, builder);
  Value left = builder.function().parameters.at(0);
  Value right = builder.function().parameters.at(1);
  Value result = emitEqualityInline(helperCtx, type, left, right);
  if (!builder.terminated())
    builder.ret(result);
  return module_.functions.at(index).name;
}

namespace {
// 特殊clone的具体逻辑
Value emitCloneInline(IRgenContext &ctx, const semantic::TypePtr &type,
                      Value sourceAddress) {
  auto &b = ctx.builder;
  if (type->isBox()) {
    Value source = b.load(Type::Ptr, sourceAddress);
    Value value = emitClone(ctx, type->elementType(), source);
    return emitBoxNew(ctx, value);
  }
  if (type->isArray()) {
    Type arrayType = lowerType(type, b.types());
    // 为数组结果分配栈槽
    Value slot = b.stackSlot(arrayType);
    Value zero = Value::integer(Type::I32, 0);
    for (std::uint32_t i = 0; i < type->arrayLength(); ++i) {
      Value index = Value::integer(Type::I32, i);
      Value source = b.gep(arrayType, sourceAddress, {zero, index});
      Value target = b.gep(arrayType, slot, {zero, index});
      // clone当前元素并写入目标位置
      b.store(emitClone(ctx, type->elementType(), source), target);
    }
    return b.load(arrayType, slot);
  }
  if (type->isStruct()) {
    Type structType = lowerType(type, b.types());
    Value slot = b.stackSlot(structType);
    Value zero = Value::integer(Type::I32, 0);
    const auto *symbol = type->structSymbol();
    for (std::size_t i = 0; i < symbol->fields.size(); ++i) {
      Value index = Value::integer(Type::I32, i);
      Value source = b.gep(structType, sourceAddress, {zero, index});
      Value target = b.gep(structType, slot, {zero, index});
      b.store(emitClone(ctx, symbol->fields[i].type, source), target);
    }
    return b.load(structType, slot);
  }
  if (type->isVec()) {
    Type vec = b.types().vec();
    // 创建空vec
    Value resultSlot = b.stackSlot(vec);
    b.store(emitVecNew(ctx), resultSlot);
    Value length = emitVecLen(ctx, sourceAddress);
    const std::size_t head = b.createBlock();
    const std::size_t body = b.createBlock();
    const std::size_t done = b.createBlock();
    // counter循环计数器
    Value counter = b.stackSlot(Type::I32);
    b.store(Value::integer(Type::I32, 0), counter);
    b.branch(head);
    b.setInsertPoint(head);
    Value current = b.load(Type::I32, counter);
    Value condition = b.compare(Predicate::SLt, current, length);
    b.condBranch(condition, body, done);
    b.setInsertPoint(body);
    Type elementType = lowerType(type->elementType(), b.types());
    // 计算原vec中第current个元素的地址
    Value source =
        emitVecIndexAddress(ctx, sourceAddress, current, elementType);
    // 递归clone
    Value value = emitClone(ctx, type->elementType(), source);
    emitVecPush(ctx, resultSlot, value);
    Value next = b.binary(Opcode::Add, current, Value::integer(Type::I32, 1));
    b.store(next, counter);
    b.branch(head);
    b.setInsertPoint(done);
    return b.load(vec, resultSlot);
  }
  throw IRError("clone is not implemented for this type");
}

Value emitEqualityInline(IRgenContext &ctx, const semantic::TypePtr &type,
                         Value left, Value right) {
  auto &b = ctx.builder;
  // Reference 和 Box 都比较其指向的值
  if (type->isReference() || type->isBox()) {
    Value leftTarget = b.load(Type::Ptr, left);
    Value rightTarget = b.load(Type::Ptr, right);
    return emitEquality(ctx, type->elementType(), leftTarget, rightTarget);
  }
  if (type->isArray()) {
    Type arrayType = lowerType(type, b.types());
    Value zero = Value::integer(Type::I32, 0);
    Value result = Value::integer(Type::I1, 1);
    for (std::uint32_t i = 0; i < type->arrayLength(); ++i) {
      Value index = Value::integer(Type::I32, i);
      Value leftElement = b.gep(arrayType, left, {zero, index});
      Value rightElement = b.gep(arrayType, right, {zero, index});
      Value equal =
          emitEquality(ctx, type->elementType(), leftElement, rightElement);
      result = b.binary(Opcode::And, result, equal);
    }
    return result;
  }
  if (type->isStruct()) {
    Type structType = lowerType(type, b.types());
    Value zero = Value::integer(Type::I32, 0);
    Value result = Value::integer(Type::I1, 1);
    const auto *symbol = type->structSymbol();
    for (std::size_t i = 0; i < symbol->fields.size(); ++i) {
      Value index = Value::integer(Type::I32, i);
      Value leftField = b.gep(structType, left, {zero, index});
      Value rightField = b.gep(structType, right, {zero, index});
      Value equal =
          emitEquality(ctx, symbol->fields[i].type, leftField, rightField);
      result = b.binary(Opcode::And, result, equal);
    }
    return result;
  }
  if (type->isVec()) {
    Type elementType = lowerType(type->elementType(), b.types());
    Value leftLength = emitVecLen(ctx, left);
    Value rightLength = emitVecLen(ctx, right);
    // 比较长度
    Value lengthsEqual = b.compare(Predicate::Eq, leftLength, rightLength);
    const std::size_t head = b.createBlock();
    const std::size_t body = b.createBlock();
    const std::size_t done = b.createBlock();
    // 循环计数器
    Value counter = b.stackSlot(Type::I32);
    Value resultSlot = b.stackSlot(Type::I1);
    b.store(Value::integer(Type::I32, 0), counter);
    b.store(Value::integer(Type::I1, 1), resultSlot);
    // 长度不同时直接结束，避免按左 Vec 的长度越界读取右 Vec。
    b.condBranch(lengthsEqual, head, done);
    b.setInsertPoint(head);
    Value current = b.load(Type::I32, counter);
    Value inRange = b.compare(Predicate::SLt, current, leftLength);
    b.condBranch(inRange, body, done);
    b.setInsertPoint(body);
    Value leftAddress = emitVecIndexAddress(ctx, left, current, elementType);
    Value rightAddress = emitVecIndexAddress(ctx, right, current, elementType);
    Value equal =
        emitEquality(ctx, type->elementType(), leftAddress, rightAddress);
    Value previous = b.load(Type::I1, resultSlot);
    b.store(b.binary(Opcode::And, previous, equal), resultSlot);
    Value next = b.binary(Opcode::Add, current, Value::integer(Type::I32, 1));
    b.store(next, counter);
    b.branch(head);
    b.setInsertPoint(done);
    Value result = b.load(Type::I1, resultSlot);
    return b.binary(Opcode::And, lengthsEqual, result);
  }
  throw IRError("equality is not implemented for this type");
}

} // namespace

// clone公共入口，负责分发
Value emitClone(IRgenContext &ctx, const semantic::TypePtr &type,
                Value sourceAddress) {
  if (type->isUnit())
    return {};
  if (type->isInteger() || type->isBool())
    return ctx.builder.load(lowerType(type, ctx.builder.types()),
                            sourceAddress);
  if (type->isReference())
    return ctx.builder.load(Type::Ptr, sourceAddress);
  if (!ctx.helpers)
    return emitCloneInline(ctx, type, sourceAddress);
  const std::string name = ctx.helpers->cloneHelper(ctx, type);
  return ctx.builder.call(name, {sourceAddress});
}

Value emitEquality(IRgenContext &ctx, const semantic::TypePtr &type, Value left,
                   Value right) {
  if (type->isUnit())
    return Value::integer(Type::I1, 1);
  if (type->isInteger() || type->isBool()) {
    Type scalar = lowerType(type, ctx.builder.types());
    return ctx.builder.compare(Predicate::Eq, ctx.builder.load(scalar, left),
                               ctx.builder.load(scalar, right));
  }
  if (type->isReference()) {
    Value leftTarget = ctx.builder.load(Type::Ptr, left);
    Value rightTarget = ctx.builder.load(Type::Ptr, right);
    return emitEquality(ctx, type->elementType(), leftTarget, rightTarget);
  }
  if (!ctx.helpers)
    return emitEqualityInline(ctx, type, left, right);
  const std::string name = ctx.helpers->equalityHelper(ctx, type);
  return ctx.builder.call(name, {left, right});
}

} // namespace rx::ir
