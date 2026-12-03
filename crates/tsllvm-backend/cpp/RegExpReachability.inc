// Included by MlirPipeline.cpp after the shared realm reachability analysis.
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
           isa<func::FuncOp, BigIntOp, TakeExceptionOp, RealmGetOp,
               IntrinsicPristineOp, ClosureOp, ArgOp, InvokeOp,
               StringRefLiteralOp, StringRefTruthyOp, StringRefEqualOp,
               RegExpNewOp, RegExpStepOp, RegExpCharacterOp>(op));
}
