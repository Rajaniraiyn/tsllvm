// Included by Backend.cpp after ProgramReachability.inc. Runtime-native
// normalization has no locale data, but its Unicode tables are linked only
// when a lookup or reflection can expose String.prototype.normalize.
static bool programMayObserveNormalization(mlir::ModuleOp module) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  auto seesPrototype = [](llvm::StringRef name) {
    return name == "String" || name == "Object" || name == "Reflect" ||
           name == "Proxy" || name == "global" || name == "globalThis";
  };
  auto inspectKey = [](Value key) {
    if (auto literal = key.getDefiningOp<StringOp>()) {
      auto name = literal.getValue();
      return name == "normalize" || name == "constructor";
    }
    return !key.getDefiningOp<NumberOp>();
  };
  auto seesIntrinsic = [](uint64_t id) {
    auto binding = realmBindingForIntrinsic(id);
    return binding < 0 || binding == TSLLVM_REALM_Object ||
           binding == TSLLVM_REALM_Reflect || binding == TSLLVM_REALM_Proxy ||
           binding == TSLLVM_REALM_String;
  };
  return module
      .walk([&](Operation *op) {
        bool observed = false;
        if (auto key = dyn_cast<ObjectGetOp>(op))
          observed = inspectKey(key.getRight());
        else if (auto key = dyn_cast<ObjectHasOp>(op))
          observed = inspectKey(key.getRight());
        else if (auto get = dyn_cast<RealmGetOp>(op))
          observed = seesPrototype(get.getName());
        else if (auto call = dyn_cast<IntrinsicCallOp>(op))
          observed = seesIntrinsic(call.getId());
        else if (auto value = dyn_cast<IntrinsicValueOp>(op))
          observed = seesIntrinsic(value.getId());
        else if (auto function = dyn_cast<func::FuncOp>(op))
          observed = function.isExternal();
        else
          observed = isa<RealmGlobalOp, SloppyReceiverOp, SuperGetOp>(op) ||
                     isa<LLVM::LLVMDialect>(op->getDialect());
        return observed ? WalkResult::interrupt() : WalkResult::advance();
      })
      .wasInterrupted();
}
