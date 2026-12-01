// Included by Backend.cpp after the shared realm reachability analysis.
static bool observesRegExpCompiler(mlir::Operation *op) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  // Properties that expose a constructor, prototype, or String/RegExp
  // protocol may reveal the pattern compiler. Unknown keys do the same.
  // Ordinary named capture and match-result reads stay within the closed set
  // of values produced in this module.
  auto localKey = [](Value key) {
    auto name = key.getDefiningOp<StringOp>();
    if (!name)
      return static_cast<bool>(key.getDefiningOp<NumberOp>());
    return llvm::StringSwitch<bool>(name.getValue())
        .Cases({"constructor", "prototype", "__proto__", "match", "matchAll",
                "search", "split", "replace", "replaceAll"},
               false)
        .Default(true);
  };
  if (auto get = dyn_cast<ObjectGetOp>(op))
    return !localKey(get.getRight());
  if (auto set = dyn_cast<ObjectSetOp>(op))
    return !localKey(set.getKey());
  // The realm scan above bounds the values these lookups and calls can see.
  // Literal matchers bring their native body with them.
  return !(isLinkDemandTransparent(op) ||
           isa<arith::ArithDialect>(op->getDialect()) ||
           isa<func::FuncOp, BigIntOp, TakeExceptionOp, PrintArgsOp, RealmGetOp,
               IntrinsicPristineOp, ClosureOp, ArgOp, InvokeOp,
               StringRefLiteralOp, StringRefTruthyOp, StringRefEqualOp,
               RegExpNewOp, RegExpStepOp, RegExpCharacterOp>(op));
}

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
