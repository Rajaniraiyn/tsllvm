#include "tsllvm/Dialect/Dyn/DynDialect.h"
#include "tsllvm/Dialect/Dyn/DynOps.h"
#include "tsllvm/Dialect/Dyn/DynTypes.h"
#include "tsllvm/Dialect/Dyn/Transforms/Passes.h"

#include "mlir/Analysis/CallGraph.h"
#include "mlir/Dialect/ControlFlow/IR/ControlFlowOps.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/SymbolTable.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/SCCIterator.h"

using namespace mlir;

namespace tsllvm {
#define GEN_PASS_DEF_INSERTSTACKGUARDS
#include "tsllvm/Dialect/Dyn/Transforms/Passes.h.inc"

namespace {

// Functions the program can reach again before they return: members of a
// direct call cycle, and entries whose symbol escapes to closures, the
// runtime or another module. Every unbounded recursion passes through one of
// them. A private function whose callers are all known and which is in no
// cycle runs at most once per caller frame, so it keeps a narrowable result.
llvm::DenseSet<Operation *> reentrantFunctions(ModuleOp module) {
  llvm::DenseSet<Operation *> reentrant;
  CallGraph graph(module);
  for (auto scc = llvm::scc_begin<const CallGraph *>(&graph); !scc.isAtEnd();
       ++scc) {
    if (!scc.hasCycle())
      continue;
    for (CallGraphNode *node : *scc)
      if (!node->isExternal())
        reentrant.insert(node->getCallableRegion()->getParentOp());
  }

  auto closed = dyn::DynDialect::ClosedAttrHelper::getNameStr();
  for (auto fn : module.getOps<func::FuncOp>())
    if (!fn.isPrivate() && !fn->hasAttr(closed))
      reentrant.insert(fn);
  if (auto uses = SymbolTable::getSymbolUses(&module->getRegion(0))) {
    SymbolTable symbols(module);
    for (const auto &use : *uses) {
      auto fn =
          symbols.lookup<func::FuncOp>(use.getSymbolRef().getRootReference());
      auto call = dyn_cast<func::CallOp>(use.getUser());
      if (fn && !(call && call.getCalleeAttr() == use.getSymbolRef()))
        reentrant.insert(fn);
    }
  }
  return reentrant;
}

// Check the limit before the body runs. The entry keeps its local slots so
// they still lower to static allocas.
void insertGuard(func::FuncOp fn) {
  Block &entry = fn.front();
  auto firstOther = llvm::find_if(
      entry, [](Operation &op) { return !isa<dyn::LocalOp>(op); });
  for (Operation &op : llvm::make_early_inc_range(
           llvm::make_range(std::next(firstOther), entry.end())))
    if (isa<dyn::LocalOp>(op))
      op.moveBefore(&*firstOther);

  Location loc = fn.getLoc();
  OpBuilder builder(fn.getContext());
  builder.setInsertionPoint(&*firstOther);
  auto guard = dyn::StackGuardOp::create(builder, loc,
                                         dyn::ValueType::get(fn.getContext()));
  auto exhausted = dyn::IsExceptionOp::create(builder, loc, builder.getI1Type(),
                                              guard.getResult());
  Block *body = entry.splitBlock(&*firstOther);
  Block *overflow = builder.createBlock(&fn.getBody(), fn.getBody().end());
  dyn::ReturnExceptionOp::create(builder, loc);
  builder.setInsertionPointToEnd(&entry);
  cf::CondBranchOp::create(builder, loc, exhausted, overflow, body);
}

struct InsertStackGuardsPass
    : tsllvm::impl::InsertStackGuardsBase<InsertStackGuardsPass> {
  void runOnOperation() override {
    ModuleOp module = getOperation();
    auto reentrant = reentrantFunctions(module);
    auto resumable = dyn::DynDialect::ResumableEntryAttrHelper::getNameStr();
    for (auto fn : module.getOps<func::FuncOp>()) {
      // Only the boxed sentinel ABI can report the RangeError. A resume entry
      // starts from the runtime with its frame claimed, so the runtime entry
      // that resumes it does the check.
      if (fn.isExternal() || fn.getResultTypes().size() != 1 ||
          !isa<dyn::ValueType>(fn.getResultTypes().front()) ||
          fn->hasAttr(resumable) || !reentrant.contains(fn))
        continue;
      insertGuard(fn);
    }
  }
};

} // namespace
} // namespace tsllvm
