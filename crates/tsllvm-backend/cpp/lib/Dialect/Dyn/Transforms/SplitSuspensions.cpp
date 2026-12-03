#include "tsllvm/Dialect/Dyn/DynDialect.h"
#include "tsllvm/Dialect/Dyn/DynOps.h"
#include "tsllvm/Dialect/Dyn/DynTypes.h"
#include "tsllvm/Dialect/Dyn/Transforms/Passes.h"

#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/ControlFlow/IR/ControlFlow.h"
#include "mlir/Dialect/ControlFlow/IR/ControlFlowOps.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/Dominance.h"
#include "llvm/ADT/MapVector.h"
#include "llvm/ADT/STLExtras.h"

using namespace mlir;

namespace tsllvm {
#define GEN_PASS_DEF_SPLITSUSPENSIONS
#include "tsllvm/Dialect/Dyn/Transforms/Passes.h.inc"

namespace {

/// Split the stackless body from the callable entry.
/// Cutting each suspend edge creates additional CFG entry points. An SSA use
/// that loses its dominating definition crosses one of those entries.
static LogicalResult splitActivation(Operation *start, Block *body,
                                     Value generatorFunction = {}) {
  const bool asyncGenerator = isa<dyn::AsyncGeneratorStartOp>(start);
  auto factory = start->getParentOfType<func::FuncOp>();
  if (!factory)
    return start->emitOpError("expected an enclosing suspendable function");
  Location loc = start->getLoc();
  OpBuilder builder(factory);
  auto *context = factory.getContext();
  Type valueType = dyn::ValueType::get(context);
  Type refType = dyn::RefType::get(context);
  Type controlType = builder.getI64Type();
  auto resumeType = builder.getFunctionType(
      {refType, controlType, controlType, valueType}, {valueType});
  std::string resumeName = (factory.getSymName() + ".resume").str();
  auto resume = func::FuncOp::create(builder, loc, resumeName, resumeType);
  resume.setPrivate();
  if (!generatorFunction)
    resume->setAttr(dyn::DynDialect::AwaitResumeAttrHelper::getNameStr(),
                    builder.getUnitAttr());

  Block *entry = resume.addEntryBlock();
  Value frame = entry->getArgument(0);
  Value state = entry->getArgument(1);
  if (body->getParent() != &factory.getBody() || body->getNumArguments())
    return start->emitOpError(
        "expected a suspension body without block arguments");

  resume.getBody().getBlocks().splice(
      resume.getBody().end(), factory.getBody().getBlocks(),
      body->getIterator(), factory.getBody().end());

  SmallVector<Operation *> suspensions;
  resume.walk([&](Operation *op) {
    if (isa<dyn::SuspendOp, dyn::AwaitOp>(op))
      suspensions.push_back(op);
  });
  SmallVector<Block *> continuations{body};
  for (Operation *suspend : suspensions) {
    auto yield = dyn_cast<dyn::SuspendOp>(suspend);
    if (yield && (!generatorFunction || yield.getTransfer() > 1))
      return suspend->emitOpError("invalid generator suspension");
    if (!yield && generatorFunction && !asyncGenerator)
      return suspend->emitOpError("await requires an async activation");
    Block *continuation = suspend->getSuccessor(0);
    if (continuation->getParent() != &resume.getBody() ||
        continuation->getNumArguments() != 2 ||
        continuation->getArgument(0).getType() != controlType ||
        continuation->getArgument(1).getType() != valueType)
      return suspend->emitOpError(
          "expected an i64 completion kind and boxed payload");
    continuations.push_back(continuation);
  }
  builder.setInsertionPointToEnd(entry);
  for (auto [index, continuation] : llvm::enumerate(continuations)) {
    ValueRange arguments =
        index ? ValueRange(entry->getArguments().drop_front(2)) : ValueRange{};
    if (index + 1 == continuations.size()) {
      cf::BranchOp::create(builder, loc, continuation, arguments);
      break;
    }
    Value expected = arith::ConstantIntOp::create(builder, loc, index, 64);
    Value matches = arith::CmpIOp::create(
        builder, loc, arith::CmpIPredicate::eq, state, expected);
    Block *other = new Block();
    resume.getBody().getBlocks().insert(body->getIterator(), other);
    cf::CondBranchOp::create(builder, loc, matches, continuation, arguments,
                             other, ValueRange{});
    builder.setInsertionPointToEnd(other);
  }
  for (auto [index, suspend] : llvm::enumerate(suspensions)) {
    builder.setInsertionPoint(suspend);
    Location site = suspend->getLoc();
    auto nextState = builder.getI64IntegerAttr(index + 1);
    Value result;
    if (auto yield = dyn_cast<dyn::SuspendOp>(suspend))
      result = dyn::FrameSuspendOp::create(builder, site, valueType, frame,
                                           yield.getValue(), nextState,
                                           yield.getTransferAttr());
    else
      result = dyn::AsyncParkOp::create(builder, site, valueType, frame,
                                        cast<dyn::AwaitOp>(suspend).getValue(),
                                        nextState,
                                        builder.getBoolAttr(asyncGenerator));
    func::ReturnOp::create(builder, site, result);
    suspend->erase();
  }

  DominanceInfo dominance(resume);
  llvm::MapVector<Value, SmallVector<OpOperand *>> spills;
  resume.walk([&](Operation *op) {
    for (auto &use : op->getOpOperands()) {
      Value value = use.get();
      if (value.getParentRegion() != &resume.getBody() ||
          !dominance.dominates(value, op))
        spills[value].push_back(&use);
    }
  });

  SmallVector<Attribute> layout;
  for (auto &[value, uses] : spills) {
    Type type = value.getType();
    auto integer = dyn_cast<IntegerType>(type);
    if (type != refType && type != valueType && !type.isF64() &&
        !(isa<dyn::ArgsType>(type) && !generatorFunction &&
          value.getParentRegion() == &factory.getBody()) &&
        (!integer || integer.getWidth() > 64))
      return start->emitOpError("unsupported value live across suspension: ")
             << type;
    layout.push_back(TypeAttr::get(type));
  }

  builder.setInsertionPoint(start);
  auto entrySymbol = FlatSymbolRefAttr::get(context, resumeName);
  auto slots = builder.getArrayAttr(layout);
  Value owner;
  Value factoryFrame;
  if (generatorFunction) {
    if (asyncGenerator)
      owner = dyn::AsyncGeneratorCreateOp::create(
          builder, loc, valueType, generatorFunction, entrySymbol, slots);
    else
      owner = dyn::FrameCreateOp::create(builder, loc, valueType,
                                         generatorFunction, entrySymbol, slots);
    if (asyncGenerator)
      factoryFrame =
          dyn::AsyncGeneratorFrameRefOp::create(builder, loc, refType, owner);
    else
      factoryFrame = dyn::FrameRefOp::create(builder, loc, refType, owner);
  } else {
    factoryFrame =
        dyn::AsyncFrameOp::create(builder, loc, refType, entrySymbol, slots);
  }

  for (auto [index, spill] : llvm::enumerate(spills)) {
    Value value = spill.first;
    // An address that crosses a resume edge must outlive the native stack.
    if (auto local = value.getDefiningOp<dyn::LocalOp>()) {
      builder.setInsertionPoint(local);
      Value hole = dyn::HoleOp::create(builder, loc, valueType);
      Value cell = dyn::CellOp::create(builder, loc, refType, hole);
      value.replaceAllUsesWith(cell);
      local.erase();
      value = cell;
    }

    auto slot = builder.getI64IntegerAttr(index);
    if (value.getParentRegion() == &factory.getBody()) {
      builder.setInsertionPoint(start);
      dyn::FrameSaveOp::create(builder, loc, factoryFrame, value, slot,
                               entrySymbol);
    } else {
      if (auto *definition = value.getDefiningOp())
        builder.setInsertionPointAfter(definition);
      else
        builder.setInsertionPointToStart(cast<BlockArgument>(value).getOwner());
      dyn::FrameSaveOp::create(builder, loc, frame, value, slot, entrySymbol);
    }

    for (auto *use : spill.second) {
      Operation *owner = use->getOwner();
      builder.setInsertionPoint(owner);
      use->set(dyn::FrameRestoreOp::create(
          builder, owner->getLoc(), value.getType(), frame, slot, entrySymbol));
    }
  }

  builder.setInsertionPoint(start);
  if (!generatorFunction)
    owner = dyn::AsyncRunOp::create(builder, loc, valueType, factoryFrame);
  func::ReturnOp::create(builder, loc, owner);
  start->erase();
  return success();
}

static LogicalResult splitSuspensions(ModuleOp module) {
  SmallVector<dyn::GeneratorStartOp> generators;
  SmallVector<dyn::AsyncStartOp> asyncFunctions;
  SmallVector<dyn::AsyncGeneratorStartOp> asyncGenerators;
  Operation *firstSuspension = nullptr;
  auto isSuspension = [](Operation *op) {
    return isa<dyn::SuspendOp, dyn::AwaitOp>(op);
  };
  module.walk([&](Operation *op) {
    if (auto generator = dyn_cast<dyn::GeneratorStartOp>(op))
      generators.push_back(generator);
    else if (auto asyncFunction = dyn_cast<dyn::AsyncStartOp>(op))
      asyncFunctions.push_back(asyncFunction);
    else if (auto asyncGenerator = dyn_cast<dyn::AsyncGeneratorStartOp>(op))
      asyncGenerators.push_back(asyncGenerator);
    else if (!firstSuspension && isSuspension(op))
      firstSuspension = op;
  });
  const bool hasActivations = !generators.empty() || !asyncFunctions.empty() ||
                              !asyncGenerators.empty();
  for (auto start : generators)
    if (failed(splitActivation(start, start.getBody(), start.getFunction())))
      return failure();
  for (auto start : asyncFunctions)
    if (failed(splitActivation(start, start.getBody())))
      return failure();
  for (auto start : asyncGenerators)
    if (failed(splitActivation(start, start.getBody(), start.getFunction())))
      return failure();

  if (hasActivations) {
    firstSuspension = nullptr;
    module.walk([&](Operation *op) {
      if (!isSuspension(op))
        return WalkResult::advance();
      firstSuspension = op;
      return WalkResult::interrupt();
    });
  }
  if (firstSuspension)
    return firstSuspension->emitOpError(
        "expected an owning suspendable activation");
  return success();
}

struct SplitSuspensionsPass
    : tsllvm::impl::SplitSuspensionsBase<SplitSuspensionsPass> {
  void runOnOperation() override {
    if (failed(splitSuspensions(getOperation())))
      signalPassFailure();
  }
};

} // namespace
} // namespace tsllvm
