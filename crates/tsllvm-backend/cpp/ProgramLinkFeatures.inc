// Included by Backend.cpp. Prove the feature bits for the closed program
// before converting dyn operations into calls that may have generic C bodies.

static bool isConsoleIntrinsic(uint64_t id) {
  switch (id) {
#define CONSOLE(name, formatter, args, effects, specialization)                \
  case INTR_##name:                                                            \
    return true;
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define GLOBAL_METHOD(owner, name, arity, handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#include "tsllvm_intrinsics.def"
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef GLOBAL_METHOD
#undef CONSTRUCTOR
#undef CONSOLE
  default:
    return false;
  }
}

static unsigned programLinkFeatures(mlir::ModuleOp module) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  unsigned features = 0;
  // Walk every function, including callbacks and statically compiled dynamic
  // source. A new operation is conservative until it has a transfer rule.
  auto result = module.walk([&](Operation *op) {
    if (isa<BigIntOp>(op)) {
      features |= TSLLVM_LINK_BIGINT;
      return WalkResult::advance();
    }
    if (auto call = dyn_cast<IntrinsicCallOp>(op))
      return isConsoleIntrinsic(call.getId()) ? WalkResult::advance()
                                              : WalkResult::interrupt();
    if (auto function = dyn_cast<func::FuncOp>(op))
      return function.isExternal() ? WalkResult::interrupt()
                                   : WalkResult::advance();
    // These operations only pass through values from the same program,
    // compute primitives, or publish exceptions to the uncaught path.
    if (isa<ModuleOp, func::CallOp, func::ReturnOp, cf::BranchOp,
            cf::CondBranchOp, UndefinedOp, NullOp, HoleOp, BoolOp, NumberOp,
            StringOp, BinaryOp, UnaryOp, TypeHintOp, TruthyOp, IsNullishOp,
            CheckInitOp, IsExceptionOp, ReturnExceptionOp, ReportExceptionOp,
            LocalOp, GlobalOp, GlobalRefOp, LoadOp, StoreOp, NumberPairOp,
            NumberSubOp, PrintOp, ConsoleStatusOp, ThrowErrorOp, RaiseOp>(op))
      return WalkResult::advance();
    return WalkResult::interrupt();
  });
  return result.wasInterrupted() ? TSLLVM_LINK_ALL : features;
}

static void specializeLinkFeatureLoads(llvm::Module &module,
                                       llvm::GlobalVariable &flag,
                                       unsigned features) {
  if (!llvm::all_of(flag.users(), [](llvm::User *user) {
        return llvm::isa<llvm::LoadInst>(user);
      }))
    return;

  llvm::SmallSetVector<llvm::Function *, 32> changed;
  while (!flag.use_empty()) {
    auto *load = llvm::cast<llvm::LoadInst>(*flag.user_begin());
    changed.insert(load->getFunction());
    load->replaceAllUsesWith(llvm::ConstantInt::get(load->getType(), features));
    load->eraseFromParent();
  }
  flag.eraseFromParent();

  // Remove folded edges before the inliner builds its call graph. The same
  // cleanup at -O0 lets GlobalDCE drop unreferenced runtime handlers.
  llvm::FunctionAnalysisManager fam;
  llvm::PassBuilder pb;
  pb.registerFunctionAnalyses(fam);
  llvm::FunctionPassManager fpm;
  fpm.addPass(llvm::SCCPPass());
  fpm.addPass(llvm::InstSimplifyPass());
  fpm.addPass(llvm::SimplifyCFGPass());
  for (auto *fn : changed)
    fpm.run(*fn, fam);

  if (features != TSLLVM_LINK_ALL) {
    llvm::ModuleAnalysisManager mam;
    pb.registerModuleAnalyses(mam);
    llvm::GlobalDCEPass().run(module, mam);
  }
}
