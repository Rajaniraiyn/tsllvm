// Included by Backend.cpp after the individual realm and provider rules.
struct InitialLinkDemand {
  unsigned features = TSLLVM_LINK_ALL;
  RealmBindings bindings = keepAllRealmBindings();
  bool normalization = true;
  bool dateLocale = false;
  bool webText = true;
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
  // The native runtime object cannot prune its realm initialization, but
  // it can omit the text provider when the global cannot be observed.
  bool gatherBindings = pruneRuntime || scanNormalization;
  RealmBindings lazyBindings{};
  bool gatherLazyBindings = pruneRuntime;
  bool createsRealms = false;
  bool nativeDispatch = false;
  bool asyncDrain = false;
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
      }
      if (!demand.normalization)
        demand.normalization = observesNormalization(op);
      if (scanDate)
        date.observe(op);
    });
  }

  demand.webText = !scanNormalization || bindings[TSLLVM_REALM_TextEncoder];
  if (pruneRuntime) {
    demand.bindings = bindings;
#define REALM_BINDING(name)
#define REALM_NATIVE_DISPATCH(name, entry)                                     \
  if (gatherLazyBindings)                                                     \
    demand.bindings[TSLLVM_REALM_##name] = lazyBindings[TSLLVM_REALM_##name];    \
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
  return demand;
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
    using namespace mlir;
    RealmBindings bindings{};
    bool regexp = !scanRegExp;
    PrimitiveLocaleObserver primitive;
    // Promoted slots and folded keys are visible at this point.
    getOperation().walk([&](Operation *op) {
      if (!regexp)
        regexp = observesRegExpCompiler(op) ||
                 observeRealmBindings(op, bindings).wasInterrupted();
      if (!primitive.complete())
        primitive.observe(op);
      return regexp && primitive.complete() ? WalkResult::interrupt()
                                            : WalkResult::advance();
    });
    bindings[TSLLVM_REALM_console] = 0;
    *regexpRequired = regexp || llvm::any_of(bindings, [](uint8_t binding) {
                        return binding != 0;
                      });
    *primitiveDemand = primitive.demand();
    markAllAnalysesPreserved();
  }

private:
  PrimitiveLocaleDemand *primitiveDemand;
  bool *regexpRequired;
  bool scanRegExp;
};
