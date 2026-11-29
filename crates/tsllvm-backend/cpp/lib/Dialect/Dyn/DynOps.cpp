#include "tsllvm/Dialect/Dyn/DynOps.h"

#include "mlir/IR/Builders.h"
#include "mlir/IR/OpImplementation.h"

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

OpFoldResult BoolOp::fold(FoldAdaptor) { return getValueAttr(); }

OpFoldResult NumberOp::fold(FoldAdaptor) { return getValueAttr(); }

OpFoldResult StringOp::fold(FoldAdaptor) { return getValueAttr(); }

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
