// Ordinary objects cannot manufacture a Proxy. The only sources of its
// constructor are the intrinsic registry and the realm global object.
static bool mayAccessProxy(mlir::ModuleOp module) {
  using namespace tsllvm::dyn;
  return module
      .walk([](mlir::Operation *op) {
        if (llvm::isa<RealmGlobalOp, SloppyReceiverOp>(op) ||
            llvm::isa<mlir::LLVM::LLVMDialect>(op->getDialect()))
          return mlir::WalkResult::interrupt();
        if (auto get = llvm::dyn_cast<RealmGetOp>(op);
            get && (get.getName() == "Proxy" || get.getName() == "globalThis" ||
                    get.getName() == "global"))
          return mlir::WalkResult::interrupt();
        auto usesProxy = [](uint64_t id) {
          return id == INTR_Proxy || id == INTR_Proxy_revocable;
        };
        if (auto call = llvm::dyn_cast<IntrinsicCallOp>(op);
            call && usesProxy(call.getId()))
          return mlir::WalkResult::interrupt();
        if (auto value = llvm::dyn_cast<IntrinsicValueOp>(op);
            value && usesProxy(value.getId()))
          return mlir::WalkResult::interrupt();
        if (auto pristine = llvm::dyn_cast<IntrinsicPristineOp>(op);
            pristine && usesProxy(pristine.getId()))
          return mlir::WalkResult::interrupt();
        return mlir::WalkResult::advance();
      })
      .wasInterrupted();
}

static void specializeProxy(llvm::Module &module, bool enabled) {
  auto *flag = module.getNamedGlobal("tsllvm_rt_proxy_enabled");
  if (!flag || !llvm::all_of(flag->users(), [](llvm::User *user) {
        return llvm::isa<llvm::LoadInst>(user);
      }))
    return;

  llvm::SmallSetVector<llvm::Function *, 32> changed;
  while (!flag->use_empty()) {
    auto *load = llvm::cast<llvm::LoadInst>(*flag->user_begin());
    changed.insert(load->getFunction());
    load->replaceAllUsesWith(llvm::ConstantInt::get(load->getType(), enabled));
    load->eraseFromParent();
  }
  flag->eraseFromParent();

  // Remove folded edges before the inliner builds its call graph. The same
  // cleanup at -O0 lets GlobalDCE drop the now unreferenced trap handlers.
  llvm::FunctionAnalysisManager fam;
  llvm::PassBuilder pb;
  pb.registerFunctionAnalyses(fam);
  llvm::FunctionPassManager fpm;
  fpm.addPass(llvm::SCCPPass());
  fpm.addPass(llvm::InstSimplifyPass());
  fpm.addPass(llvm::SimplifyCFGPass());
  for (auto *fn : changed)
    fpm.run(*fn, fam);

  if (!enabled) {
    llvm::ModuleAnalysisManager mam;
    pb.registerModuleAnalyses(mam);
    llvm::GlobalDCEPass().run(module, mam);
  }
}
