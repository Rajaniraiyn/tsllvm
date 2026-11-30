#include "tsllvm/Dialect/Dyn/DynOps.h"
#include "tsllvm/Dialect/Dyn/PrimitiveConstant.h"
#include "tsllvm_intrinsic_ids.h"
#include "tsllvm_math.h"

#include <cstdlib>

#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/OpImplementation.h"
#include "mlir/IR/PatternMatch.h"
#include "mlir/Interfaces/ControlFlowInterfaces.h"

using namespace mlir;
using namespace tsllvm::dyn;

namespace tsllvm::dyn {

struct BindingResource : SideEffects::Resource::Base<BindingResource> {
  StringRef getName() const override { return "dyn.binding"; }
};

struct IOResource : SideEffects::Resource::Base<IOResource> {
  StringRef getName() const override { return "dyn.io"; }
  bool isAddressable() const override { return false; }
};

} // namespace tsllvm::dyn

#define GET_OP_CLASSES
#include "tsllvm/Dialect/Dyn/DynOps.cpp.inc"

OpFoldResult UndefinedOp::fold(FoldAdaptor) {
  return SentinelKindAttr::get(getContext(), SentinelKind::Undefined);
}

OpFoldResult NullOp::fold(FoldAdaptor) {
  return SentinelKindAttr::get(getContext(), SentinelKind::Null);
}

OpFoldResult HoleOp::fold(FoldAdaptor) {
  return SentinelKindAttr::get(getContext(), SentinelKind::Hole);
}

LogicalResult HoleOp::verify() {
  for (OpOperand &use : getResult().getUses()) {
    Operation *user = use.getOwner();
    if (isa<StoreOp, CellOp, CheckInitOp, ClassParentOp, FrameSaveOp>(user))
      continue;
    if (auto create = dyn_cast<ClassCreateOp>(user);
        create && use.getOperandNumber() == 3)
      continue;
    // Promotion forwards reaching definitions through successor operands.
    if (auto branch = dyn_cast<BranchOpInterface>(user);
        branch && branch.getSuccessorBlockArgument(use.getOperandNumber()))
      continue;
    return emitOpError("binding hole used outside an internal storage or "
                       "heritage operation by ")
           << user->getName();
  }
  return success();
}

LogicalResult ReturnExceptionOp::verify() {
  auto function = dyn_cast_or_null<func::FuncOp>((*this)->getParentOp());
  if (!function || function.getResultTypes().size() != 1 ||
      !isa<ValueType>(function.getResultTypes().front()))
    return emitOpError("requires a func.func returning a single !dyn.value");
  return success();
}

OpFoldResult BoolOp::fold(FoldAdaptor) { return getValueAttr(); }

OpFoldResult NumberOp::fold(FoldAdaptor) { return getValueAttr(); }

OpFoldResult StringOp::fold(FoldAdaptor) { return getValueAttr(); }

static Attribute foldPrimitive(MLIRContext *ctx, StringRef op, ts_constant lhs,
                               ts_constant rhs = {}) {
  if (lhs.kind == TS_CONSTANT_INVALID)
    return {};
  ts_constant result = tsllvm_const_eval(op.data(), lhs, rhs);
  switch (result.kind) {
  case TS_CONSTANT_STRING: {
    auto str = StringAttr::get(ctx, StringRef(result.bytes, result.len));
    std::free(const_cast<char *>(result.bytes));
    return str;
  }
  case TS_CONSTANT_NUMBER:
    return FloatAttr::get(Float64Type::get(ctx), result.number);
  case TS_CONSTANT_BOOLEAN:
    return BoolAttr::get(ctx, result.number != 0);
  case TS_CONSTANT_UNDEFINED:
    return SentinelKindAttr::get(ctx, SentinelKind::Undefined);
  case TS_CONSTANT_NULL:
    return SentinelKindAttr::get(ctx, SentinelKind::Null);
  default:
    return {};
  }
}

OpFoldResult BinaryOp::fold(FoldAdaptor adaptor) {
  ts_constant rhs = primitiveConstant(adaptor.getRhs());
  if (rhs.kind == TS_CONSTANT_INVALID)
    return {};
  return foldPrimitive(getContext(), stringifyBinaryKind(getKind()),
                       primitiveConstant(adaptor.getLhs()), rhs);
}

OpFoldResult NumberSubOp::fold(FoldAdaptor adaptor) {
  ts_constant lhs = primitiveConstant(adaptor.getLhs());
  ts_constant rhs = primitiveConstant(adaptor.getRhs());
  if (lhs.kind != TS_CONSTANT_NUMBER || rhs.kind != TS_CONSTANT_NUMBER)
    return {};
  return foldPrimitive(getContext(), "sub", lhs, rhs);
}

OpFoldResult UnaryOp::fold(FoldAdaptor adaptor) {
  return foldPrimitive(getContext(), stringifyUnaryKind(getKind()),
                       primitiveConstant(adaptor.getOperand()));
}

#include "IntrinsicVerification.inc"
#include "MathFolding.inc"

OpFoldResult TruthyOp::fold(FoldAdaptor adaptor) {
  Attribute value = adaptor.getValue();
  if (auto boolean = dyn_cast_or_null<BoolAttr>(value))
    return boolean;
  if (auto number = dyn_cast_or_null<FloatAttr>(value)) {
    const auto &d = number.getValue();
    return BoolAttr::get(getContext(), !d.isZero() && !d.isNaN());
  }
  if (auto string = dyn_cast_or_null<StringAttr>(value))
    return BoolAttr::get(getContext(), !string.getValue().empty());
  if (isa_and_nonnull<SentinelKindAttr>(value))
    return BoolAttr::get(getContext(), false);
  return {};
}

OpFoldResult IsNullishOp::fold(FoldAdaptor adaptor) {
  Attribute value = adaptor.getValue();
  if (auto sentinel = dyn_cast_or_null<SentinelKindAttr>(value))
    return BoolAttr::get(getContext(),
                         sentinel.getValue() == SentinelKind::Null ||
                             sentinel.getValue() == SentinelKind::Undefined);
  if (isa_and_nonnull<BoolAttr, FloatAttr, StringAttr>(value))
    return BoolAttr::get(getContext(), false);
  return {};
}

LogicalResult GlobalRefOp::verifySymbolUses(SymbolTableCollection &symbols) {
  if (!symbols.lookupNearestSymbolFrom<GlobalOp>(*this, getNameAttr()))
    return emitOpError("expected a dyn.global binding for ") << getNameAttr();
  return success();
}

SmallVector<MemorySlot> LocalOp::getPromotableSlots() {
  if (!getOperation()->getBlock()->isEntryBlock())
    return {};
  return {{getRef(), ValueType::get(getContext())}};
}

Value LocalOp::getDefaultValue(const MemorySlot &slot, OpBuilder &builder) {
  return UndefinedOp::create(builder, getLoc(), slot.elemType);
}

void LocalOp::handleBlockArgument(const MemorySlot &, BlockArgument,
                                  OpBuilder &) {}

std::optional<PromotableAllocationOpInterface>
LocalOp::handlePromotionComplete(const MemorySlot &, Value defaultValue,
                                 OpBuilder &) {
  if (defaultValue && defaultValue.use_empty())
    defaultValue.getDefiningOp()->erase();
  erase();
  return std::nullopt;
}

bool LoadOp::loadsFrom(const MemorySlot &slot) { return getRef() == slot.ptr; }

bool LoadOp::storesTo(const MemorySlot &) { return false; }

Value LoadOp::getStored(const MemorySlot &, OpBuilder &, Value,
                        const DataLayout &) {
  return {};
}

bool LoadOp::canUsesBeRemoved(const MemorySlot &slot,
                              const SmallPtrSetImpl<OpOperand *> &blockingUses,
                              SmallVectorImpl<OpOperand *> &,
                              const DataLayout &) {
  return blockingUses.size() == 1 && loadsFrom(slot);
}

DeletionKind LoadOp::removeBlockingUses(const MemorySlot &,
                                        const SmallPtrSetImpl<OpOperand *> &,
                                        OpBuilder &, Value reachingDefinition,
                                        const DataLayout &) {
  getResult().replaceAllUsesWith(reachingDefinition);
  return DeletionKind::Delete;
}

bool StoreOp::loadsFrom(const MemorySlot &) { return false; }

bool StoreOp::storesTo(const MemorySlot &slot) { return getRef() == slot.ptr; }

Value StoreOp::getStored(const MemorySlot &slot, OpBuilder &, Value,
                         const DataLayout &) {
  return storesTo(slot) ? getValue() : Value{};
}

bool StoreOp::canUsesBeRemoved(const MemorySlot &slot,
                               const SmallPtrSetImpl<OpOperand *> &blockingUses,
                               SmallVectorImpl<OpOperand *> &,
                               const DataLayout &) {
  return blockingUses.size() == 1 && storesTo(slot);
}

DeletionKind StoreOp::removeBlockingUses(const MemorySlot &,
                                         const SmallPtrSetImpl<OpOperand *> &,
                                         OpBuilder &, Value,
                                         const DataLayout &) {
  return DeletionKind::Delete;
}

LogicalResult
NamespaceExportOp::verifySymbolUses(SymbolTableCollection &symbols) {
  auto reader =
      symbols.lookupNearestSymbolFrom<func::FuncOp>(*this, getReaderAttr());
  if (!reader || reader.isExternal() ||
      reader.getFunctionType().getNumInputs() != 0 ||
      reader.getFunctionType().getNumResults() != 1 ||
      !isa<ValueType>(reader.getFunctionType().getResult(0)))
    return emitOpError("expected a namespace reader of type () -> !dyn.value");
  return success();
}

LogicalResult ClosureOp::verifySymbolUses(SymbolTableCollection &symbols) {
  auto entry =
      symbols.lookupNearestSymbolFrom<func::FuncOp>(*this, getEntryAttr());
  if (!entry || entry.isExternal())
    return emitOpError("expected a defined func.func for ") << getEntryAttr();
  Type value = ValueType::get(getContext());
  Type args = ArgsType::get(getContext());
  Type count = IntegerType::get(getContext(), 64);
  FunctionType expected = FunctionType::get(
      getContext(), {value, value, args, count, value}, {value});
  if (entry.getFunctionType() != expected)
    return emitOpError("expected a closure entry of type ") << expected;
  if (getArityAttr().getInt() < 0)
    return emitOpError("arity must be nonnegative");
  for (Value capture : getCaptures()) {
    if (isa<RefType>(capture.getType()) && capture.getDefiningOp<LocalOp>())
      return emitOpError("cannot capture a stack slot; use dyn.cell");
  }
  return success();
}

LogicalResult CaptureOp::verify() {
  int64_t index = getIndexAttr().getInt();
  if (index < 0)
    return emitOpError("capture index must be nonnegative");
  if (auto closure = getFunction().getDefiningOp<ClosureOp>()) {
    if (getEnvironmentAttr() && getEnvironmentAttr() != closure.getEntryAttr())
      return emitOpError("environment must match the closure entry");
    if (static_cast<uint64_t>(index) >= closure.getCaptures().size())
      return emitOpError("capture index is outside the closure environment");
    if (getResult().getType() != closure.getCaptures()[index].getType())
      return emitOpError("result type must match the captured operand type");
  }
  return success();
}

LogicalResult ArgOp::verify() {
  if (getIndexAttr().getInt() < 0)
    return emitOpError("argument index must be nonnegative");
  return success();
}

LogicalResult ObjectGetOp::canonicalize(ObjectGetOp op,
                                        PatternRewriter &rewriter) {
  auto key = op.getRight().getDefiningOp<StringOp>();
  if (!key)
    return failure();

  // Follow a fresh literal whose only consumer is this own-property read.
  // Property initializers stay in their original evaluation order.
  SmallVector<ObjectDefineOp> definitions;
  Value object = op.getLeft();
  Value result;
  while (object.hasOneUse()) {
    auto define = object.getDefiningOp<ObjectDefineOp>();
    if (!define)
      break;
    auto name = define.getKey().getDefiningOp<StringOp>();
    if (!name || define.getMode() != 0)
      return failure();
    if (!result && name.getValue() == key.getValue())
      result = define.getValue();
    definitions.push_back(define);
    object = define.getObject();
  }
  auto allocation = object.getDefiningOp<ObjectNewOp>();
  if (!result || !allocation || !object.hasOneUse())
    return failure();
  rewriter.replaceOp(op, result);
  for (ObjectDefineOp define : definitions)
    rewriter.eraseOp(define);
  rewriter.eraseOp(allocation);
  return success();
}
