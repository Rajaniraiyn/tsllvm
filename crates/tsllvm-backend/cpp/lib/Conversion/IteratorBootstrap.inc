// Only an application whose IR has no source of observable aggregate values or
// realm/prototype access can omit the Iterator helper state.
static bool mayObserveIteratorHelpers(ModuleOp module) {
  return module
      .walk([&](Operation *op) {
        if (auto call = llvm::dyn_cast<func::CallOp>(op)) {
          auto target = module.lookupSymbol<func::FuncOp>(call.getCallee());
          return target && !target.isExternal() ? WalkResult::advance()
                                                : WalkResult::interrupt();
        }
        if (auto call = llvm::dyn_cast<dyn::IntrinsicCallOp>(op);
            call && call.getId() <= INTR_countReset)
          return WalkResult::advance();
        if (llvm::isa<arith::ArithDialect>(op->getDialect()) ||
            isa<ModuleOp, func::FuncOp, func::ReturnOp, cf::BranchOp,
                cf::CondBranchOp, dyn::UndefinedOp, dyn::NullOp, dyn::HoleOp,
                dyn::BoolOp, dyn::NumberOp, dyn::StringOp, dyn::BigIntOp,
                dyn::BinaryOp, dyn::UnaryOp, dyn::TruthyOp, dyn::IsNullishOp,
                dyn::TypeHintOp, dyn::NumberPairOp, dyn::NumberSubOp,
                dyn::UnboxScalarOp, dyn::BoxScalarOp, dyn::GlobalOp,
                dyn::GlobalRefOp, dyn::LocalOp, dyn::LoadOp, dyn::StoreOp,
                dyn::PrintOp, dyn::ConsoleStatusOp, dyn::CheckInitOp,
                dyn::IsExceptionOp, dyn::ThrowErrorOp, dyn::RaiseOp,
                dyn::TakeExceptionOp, dyn::ReturnExceptionOp,
                dyn::ReportExceptionOp>(op))
          return WalkResult::advance();
        return WalkResult::interrupt();
      })
      .wasInterrupted();
}

static void bootstrapIteratorHelpers(Runtime &rt) {
  auto entry = rt.module.lookupSymbol<LLVM::LLVMFuncOp>("tsjs_main");
  if (!entry || entry.isExternal())
    return;
  OpBuilder builder = OpBuilder::atBlockBegin(&entry.getBody().front());
  rt.call(builder, entry.getLoc(), "tsllvm_rt_install_iterator_helpers",
          rt.voidTy(), {});
}
