// Included by Backend.cpp after the shared realm reachability analysis.
static bool programMayCompileRegExp(mlir::ModuleOp module) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  const auto realms = programRealmBindings(module);
  for (unsigned i = 0; i < realms.size(); ++i)
    if (realms[i] && i != TSLLVM_REALM_console)
      return true;

  // In this closed subset only these named property paths are observable.
  // The matcher methods can operate on a literal. Constructor and String
  // protocol lookup, enumeration, unknown keys and open calls keep the
  // compiler. Invoking a captured function only uses an already exposed value.
  auto localKey = [](Value key) {
    auto name = key.getDefiningOp<StringOp>();
    return name && (name.getValue() == "log" || name.getValue() == "test" ||
                    name.getValue() == "exec");
  };
  auto result = module.walk([&](Operation *op) {
    if (auto get = dyn_cast<ObjectGetOp>(op))
      return localKey(get.getRight()) ? WalkResult::advance()
                                      : WalkResult::interrupt();
    if (auto set = dyn_cast<ObjectSetOp>(op))
      return localKey(set.getKey()) ? WalkResult::advance()
                                    : WalkResult::interrupt();
    if (auto call = dyn_cast<IntrinsicCallOp>(op))
      return realmBindingForIntrinsic(call.getId()) == TSLLVM_REALM_console
                 ? WalkResult::advance()
                 : WalkResult::interrupt();
    if (isa<arith::ArithDialect>(op->getDialect()) ||
        isa<ModuleOp, func::FuncOp, func::CallOp, func::ReturnOp, cf::BranchOp,
            cf::CondBranchOp, cf::SwitchOp, UndefinedOp, NullOp, HoleOp, BoolOp,
            NumberOp, BigIntOp, StringOp, BinaryOp, UnaryOp, TypeHintOp,
            TruthyOp, IsNullishOp, CheckInitOp, IsExceptionOp, TakeExceptionOp,
            ReturnExceptionOp, ReportExceptionOp, LocalOp, GlobalOp,
            GlobalRefOp, LoadOp, StoreOp, NumberPairOp, NumberSubOp, PrintOp,
            PrintArgsOp, ConsoleStatusOp, ThrowErrorOp, RaiseOp, RealmGetOp,
            IntrinsicPristineOp, ClosureOp, ArgOp, InvokeOp, BoxScalarOp,
            UnboxScalarOp, StringRefLiteralOp, StringRefTruthyOp,
            StringRefEqualOp, RegExpNewOp, RegExpStepOp, RegExpCharacterOp>(op))
      return WalkResult::advance();
    return WalkResult::interrupt();
  });
  return result.wasInterrupted();
}

class RegExpReachabilityPass
    : public mlir::PassWrapper<RegExpReachabilityPass,
                               mlir::OperationPass<mlir::ModuleOp>> {
public:
  MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(RegExpReachabilityPass)
  explicit RegExpReachabilityPass(bool &required) : required(&required) {}

  void runOnOperation() override {
    *required = programMayCompileRegExp(getOperation());
    markAllAnalysesPreserved();
  }

private:
  bool *required;
};

static void retainRegExpCompiler(llvm::Module &module) {
  const auto &triple = module.getTargetTriple();
  if (!triple.isOSLinux() || (triple.getArch() != llvm::Triple::x86_64 &&
                              triple.getArch() != llvm::Triple::aarch64))
    return;

  // The precompiled runtime uses a weak reference so mere retention of
  // generic dispatch does not extract the archive. The program contributes
  // the strong reference when it can observe dynamic pattern compilation.
  llvm::LLVMContext &ctx = module.getContext();
  auto *ptr = llvm::PointerType::get(ctx, 0);
  auto *i64 = llvm::Type::getInt64Ty(ctx);
  auto *type = llvm::FunctionType::get(
      llvm::Type::getInt32Ty(ctx),
      {ptr, i64, llvm::Type::getInt8Ty(ctx), ptr, i64, ptr}, false);
  auto *entry = llvm::cast<llvm::Constant>(
      module.getOrInsertFunction("tsllvm_regexp_compile_linked", type)
          .getCallee());
  if (auto *function = llvm::dyn_cast<llvm::Function>(entry))
    function->setLinkage(llvm::GlobalValue::ExternalLinkage);
  auto *root = new llvm::GlobalVariable(module, ptr, true,
                                        llvm::GlobalValue::PrivateLinkage,
                                        entry, "tsllvm.regexp.required");
  llvm::appendToUsed(module, {root});
}
