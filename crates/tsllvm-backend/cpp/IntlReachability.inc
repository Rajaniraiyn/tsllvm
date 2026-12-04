// Included by MlirPipeline.cpp after ProgramReachability.inc. Runtime-native
// normalization has no locale data, but its Unicode tables are linked only
// when a lookup or reflection can expose String.prototype.normalize.
static bool observesNormalization(mlir::Operation *op) {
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
  if (auto key = dyn_cast<ObjectGetOp>(op))
    return inspectKey(key.getRight());
  // `key in object` puts the key on the left.
  if (auto has = dyn_cast<ObjectHasOp>(op))
    return inspectKey(has.getLeft());
  if (auto get = dyn_cast<RealmGetOp>(op))
    return seesPrototype(get.getName());
  if (auto call = dyn_cast<IntrinsicCallOp>(op))
    return seesIntrinsic(call.getId());
  if (auto value = dyn_cast<IntrinsicValueOp>(op))
    return seesIntrinsic(value.getId());
  if (auto function = dyn_cast<func::FuncOp>(op))
    return function.isExternal();
  return isa<RealmGlobalOp, SloppyReceiverOp, SuperGetOp>(op) ||
         isa<LLVM::LLVMDialect>(op->getDialect());
}
