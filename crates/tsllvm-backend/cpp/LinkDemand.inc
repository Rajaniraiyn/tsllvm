// Included by Backend.cpp after the individual realm and provider rules.
static bool isDecimalParserBinding(llvm::StringRef name) {
  return name == "Number" || name == "parseFloat" || name == "isFinite" ||
         name == "isNaN" || name == "JSON";
}

static bool needsDynamicDecimalParser(mlir::Value input) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  return !isa_and_nonnull<StringOp, NumberOp, BoolOp, NullOp, UndefinedOp>(
      unwrapLookupValue(input).getDefiningOp());
}

static bool decimalParserValueIsUsed(mlir::Value value, llvm::StringRef name) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  return lookupValueHasUse(value, [&](OpOperand &use) {
    Operation *op = use.getOwner();
    // A member call forwards the namespace as its receiver. The callee
    // obtained by the property read supplies the parsing demand.
    if (isa<InvokeOp>(op) && use.getOperandNumber() == 1)
      return false;
    if (use.getOperandNumber() != 0)
      return true;
    if (auto get = dyn_cast<ObjectGetOp>(op)) {
      if (name != "Number" && name != "JSON")
        return true;
      auto key = unwrapLookupKey(get.getRight()).getDefiningOp<StringOp>();
      if (!key)
        return true;
      if (name == "Number" && key.getValue() != "parseFloat")
        return false;
      if (name == "JSON" && key.getValue() != "parse" &&
          key.getValue() != "rawJSON")
        return false;
      return decimalParserValueIsUsed(get.getResult(), key.getValue());
    }
    if (auto invoke = dyn_cast<InvokeOp>(op))
      return !invoke.getArgs().empty() &&
             needsDynamicDecimalParser(invoke.getArgs().front());
    if (auto construct = dyn_cast<ConstructOp>(op))
      return !construct.getArgs().empty() &&
             needsDynamicDecimalParser(construct.getArgs().front());
    return true;
  });
}

static bool observesDecimalParser(mlir::Operation *op) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  if (auto get = dyn_cast<RealmGetOp>(op)) {
    auto name = get.getName();
    return isDecimalParserBinding(name) &&
           decimalParserValueIsUsed(get.getResult(), name);
  }
  if (auto call = dyn_cast<IntrinsicCallOp>(op))
    return (call.getId() == INTR_Number || call.getId() == INTR_JSON_parse ||
            call.getId() == INTR_JSON_rawJSON) &&
           !call.getArgs().empty() &&
           needsDynamicDecimalParser(call.getArgs().front());
  return false;
}

struct InitialLinkDemand {
  unsigned features = TSLLVM_LINK_ALL;
  RealmBindings bindings = keepAllRealmBindings();
  bool normalization = true;
  bool dateLocale = false;
};

static bool intrinsicNeedsNativeDispatch(uint64_t id) {
  switch (id) {
#define REALM_BINDING(name)
#define REALM_NATIVE_DISPATCH(name, entry)                                     \
  case INTR_##name##_##entry:                                                  \
    return true;
#include "tsllvm_realm_bindings.def"
#undef REALM_NATIVE_DISPATCH
#undef REALM_BINDING
  default:
    return false;
  }
}

static InitialLinkDemand collectInitialLinkDemand(mlir::ModuleOp module,
                                                  bool pruneRuntime,
                                                  bool pruneFeatures,
                                                  bool scanNormalization,
                                                  bool scanDate) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  InitialLinkDemand demand;
  demand.normalization = !scanNormalization;
  if (pruneFeatures)
    demand.features = 0;
  RealmBindings bindings{};
  bool gatherBindings = pruneRuntime;
  RealmBindings lazyBindings{};
  bool gatherLazyBindings = pruneRuntime;
  bool createsRealms = false;
  bool nativeDispatch = false;
  bool asyncDrain = false;
  bool decimalParser = !pruneRuntime;
  unsigned families = 0;
  DateLocaleDemand date;
  if (pruneRuntime || scanNormalization || scanDate) {
    // Visit callback bodies and statically compiled dynamic source too.
    module.walk([&](Operation *op) {
      if (gatherBindings &&
          observeRealmBindings(op, bindings).wasInterrupted()) {
        bindings = keepAllRealmBindings();
        gatherBindings = false;
      }
      if (pruneRuntime) {
        if (gatherLazyBindings &&
            observeRealmBindings(op, lazyBindings, /*allowNamedUses=*/true)
                .wasInterrupted())
          gatherLazyBindings = false;
        if (demand.features != TSLLVM_LINK_ALL)
          demand.features |= observeLinkFeatures(op);
        if (auto call = dyn_cast<IntrinsicCallOp>(op)) {
          families |= realmFamily(realmBindingForIntrinsic(call.getId()));
          nativeDispatch |= intrinsicNeedsNativeDispatch(call.getId());
        }
        if (isa<CommonJSPartialExportsOp>(op))
          families |= TSLLVM_LINK_PROXY;
        createsRealms |= isa<Test262InstallOp>(op);
        if (auto get = dyn_cast<BuiltinGetOp>(op))
          nativeDispatch |= builtinNeedsNativeDispatch(get.getModuleId());
        else if (auto link = dyn_cast<BuiltinLinkOp>(op))
          nativeDispatch |= builtinNeedsNativeDispatch(link.getModuleId());
        asyncDrain |= isa<AsyncDrainOp>(op);
        if (!decimalParser)
          decimalParser = observesDecimalParser(op);
      }
      if (!demand.normalization)
        demand.normalization = observesNormalization(op);
      if (scanDate)
        date.observe(op);
    });
  }

  if (pruneRuntime) {
    demand.bindings = bindings;
#define REALM_BINDING(name)
#define REALM_NATIVE_DISPATCH(name, entry)                                     \
  if (gatherLazyBindings)                                                      \
    demand.bindings[TSLLVM_REALM_##name] = lazyBindings[TSLLVM_REALM_##name];  \
  nativeDispatch |= demand.bindings[TSLLVM_REALM_##name] != 0;
#include "tsllvm_realm_bindings.def"
#undef REALM_NATIVE_DISPATCH
#undef REALM_BINDING
    for (unsigned i = 0; i < demand.bindings.size(); ++i)
      if (demand.bindings[i])
        families |= realmFamily(i);
    demand.features =
        (demand.features & ~TSLLVM_LINK_REALM_FAMILIES) | families;
    if (!createsRealms)
      demand.features &= ~TSLLVM_LINK_REALMS;
    if (!nativeDispatch || asyncDrain)
      demand.features &= ~TSLLVM_LINK_NATIVE_DISPATCH;
  }
  demand.dateLocale =
      scanDate && (demand.features & TSLLVM_LINK_DATE) && date.required();
  if (demand.normalization)
    demand.features |= TSLLVM_LINK_NORMALIZATION;
  else
    demand.features &= ~TSLLVM_LINK_NORMALIZATION;
  if (decimalParser)
    demand.features |= TSLLVM_LINK_DECIMAL_PARSER;
  else
    demand.features &= ~TSLLVM_LINK_DECIMAL_PARSER;
  return demand;
}

static PrimitiveLocaleDemand collectProviderDemand(mlir::ModuleOp module,
                                                   bool &regexpRequired,
                                                   bool scanRegExp) {
  using namespace mlir;
  RealmBindings bindings{};
  bool regexp = !scanRegExp;
  PrimitiveLocaleObserver primitive;
  // Promoted slots and folded keys are visible at this point.
  module.walk([&](Operation *op) {
    if (!regexp)
      regexp = observesRegExpCompiler(op) ||
               observeRealmBindings(op, bindings).wasInterrupted();
    if (!primitive.complete())
      primitive.observe(op);
    return regexp && primitive.complete() ? WalkResult::interrupt()
                                          : WalkResult::advance();
  });
  bindings[TSLLVM_REALM_console] = 0;
  regexpRequired = regexp || llvm::any_of(bindings, [](uint8_t binding) {
                     return binding != 0;
                   });
  return primitive.demand();
}

class LinkProviderDemandPass
    : public mlir::PassWrapper<LinkProviderDemandPass,
                               mlir::OperationPass<mlir::ModuleOp>> {
public:
  MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(LinkProviderDemandPass)
  LinkProviderDemandPass(PrimitiveLocaleDemand &primitiveDemand,
                         bool &regexpRequired, bool scanRegExp)
      : primitiveDemand(&primitiveDemand), regexpRequired(&regexpRequired),
        scanRegExp(scanRegExp) {}

  void runOnOperation() override {
    *primitiveDemand =
        collectProviderDemand(getOperation(), *regexpRequired, scanRegExp);
    markAllAnalysesPreserved();
  }

private:
  PrimitiveLocaleDemand *primitiveDemand;
  bool *regexpRequired;
  bool scanRegExp;
};

// A user pipeline can place arbitrary transforms before conversion. Observe
// the resulting Dyn IR at the same point as the default pipeline.
class CustomPipelineProviderDemand : public mlir::PassInstrumentation {
public:
  CustomPipelineProviderDemand(mlir::ModuleOp module,
                               PrimitiveLocaleDemand &demand)
      : module(module), demand(demand) {}

  void runBeforePass(mlir::Pass *pass, mlir::Operation *op) override {
    if (op != module.getOperation() ||
        pass->getArgument() != "tsllvm-lower-to-llvm")
      return;
    bool regexpRequired = true;
    auto observed = collectProviderDemand(module, regexpRequired, false);
    demand.numbers |= observed.numbers;
    demand.collator |= observed.collator;
    demand.uppercase |= observed.uppercase;
  }

private:
  mlir::ModuleOp module;
  PrimitiveLocaleDemand &demand;
};
