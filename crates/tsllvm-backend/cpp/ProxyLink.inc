// Ordinary objects cannot manufacture a Proxy. The only sources of its
// constructor are the intrinsic registry and the realm global object.
static bool mayAccessProxy(mlir::ModuleOp module) {
  using namespace tsllvm::dyn;
  return module
      .walk([](mlir::Operation *op) {
        if (llvm::isa<RealmGlobalOp, SloppyReceiverOp>(op) ||
            llvm::isa<mlir::LLVM::LLVMDialect>(op->getDialect()))
          return mlir::WalkResult::interrupt();
        if (auto function = llvm::dyn_cast<mlir::func::FuncOp>(op);
            function && function.isExternal())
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
