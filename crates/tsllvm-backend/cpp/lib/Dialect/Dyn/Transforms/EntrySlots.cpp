#include "tsllvm/Dialect/Dyn/DynOps.h"
#include "tsllvm/Dialect/Dyn/DynTypes.h"
#include "tsllvm/Dialect/Dyn/Transforms/Passes.h"

#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/SymbolTable.h"
#include "llvm/ADT/MapVector.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SetVector.h"

using namespace mlir;

namespace tsllvm {
#define GEN_PASS_DEF_LOCALIZEENTRYSLOTS
#include "tsllvm/Dialect/Dyn/Transforms/Passes.h.inc"

namespace {

// The runtime invokes tsjs_main once as the process entry. Bindings used
// solely through loads and stores in that activation can enter mem2reg.
struct LocalizeEntrySlotsPass
    : tsllvm::impl::LocalizeEntrySlotsBase<LocalizeEntrySlotsPass> {
  void runOnOperation() override {
    ModuleOp module = getOperation();
    auto entry = module.lookupSymbol<func::FuncOp>("tsjs_main");
    if (!entry || entry.isExternal() || entry.getNumArguments() ||
        entry.getFunctionType().getNumResults())
      return;

    struct Candidate {
      dyn::GlobalOp global;
      llvm::SmallSetVector<Operation *, 4> refs;
      bool escapes = false;
    };
    llvm::MapVector<StringAttr, Candidate> candidates;
    for (auto global : module.getOps<dyn::GlobalOp>())
      if (global.getLexical())
        candidates.insert({global.getSymNameAttr(), {global, {}}});
    if (candidates.empty())
      return;

    // A walk rooted at the symbol table operation stops at its boundary.
    auto uses = SymbolTable::getSymbolUses(&module->getRegion(0));
    if (!uses)
      return;
    for (const auto &use : *uses) {
      StringAttr name = use.getSymbolRef().getRootReference();
      if (name == entry.getSymNameAttr())
        return;
      auto candidate = candidates.find(name);
      if (candidate == candidates.end() || candidate->second.escapes)
        continue;
      auto ref = dyn_cast<dyn::GlobalRefOp>(use.getUser());
      if (ref && use.getSymbolRef() == ref.getNameAttr() &&
          ref->getParentOp() == entry.getOperation() &&
          llvm::all_of(ref->getUsers(), [&](Operation *user) {
            return user->getParentOp() == entry.getOperation() &&
                   isa<dyn::LoadOp, dyn::StoreOp>(user);
          }))
        candidate->second.refs.insert(ref.getOperation());
      else
        candidate->second.escapes = true;
    }

    OpBuilder builder = OpBuilder::atBlockBegin(&entry.getBody().front());
    for (auto &item : candidates) {
      auto &candidate = item.second;
      if (candidate.escapes || candidate.refs.empty())
        continue;
      Location loc = candidate.global.getLoc();
      auto slot =
          dyn::LocalOp::create(builder, loc, dyn::RefType::get(&getContext()));
      auto hole =
          dyn::HoleOp::create(builder, loc, dyn::ValueType::get(&getContext()));
      dyn::StoreOp::create(builder, loc, hole.getResult(), slot.getRef(),
                           dyn::HintAttr{});
      for (Operation *op : candidate.refs) {
        auto ref = cast<dyn::GlobalRefOp>(op);
        ref.getRef().replaceAllUsesWith(slot.getRef());
        ref.erase();
      }
      candidate.global.erase();
    }
  }
};

} // namespace
} // namespace tsllvm
