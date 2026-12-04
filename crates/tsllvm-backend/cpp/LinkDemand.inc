// Included by MlirPipeline.cpp after the individual realm and provider rules.
enum class DecimalPolicy {
#define DECIMAL_POLICY(id, spelling, description) id,
#include "DecimalParserChoices.inc"
#undef DECIMAL_POLICY
};

static llvm::cl::opt<DecimalPolicy>
    decimalPolicy("tsllvm-decimal-parser", llvm::cl::init(DecimalPolicy::Auto),
                  llvm::cl::desc("Select the runtime decimal parser provider"),
                  llvm::cl::ValuesClass({
#define DECIMAL_POLICY(id, spelling, description)                              \
  clEnumValN(DecimalPolicy::id, spelling, description),
#include "DecimalParserChoices.inc"
#undef DECIMAL_POLICY
                  }));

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

// Report the Dyn operation at which demand becomes visible. A realm lookup
// can stand for several uses or an escape to otherwise unknown callers.
static std::optional<bool> decimalParserDemand(mlir::Operation *op) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  if (auto get = dyn_cast<RealmGetOp>(op)) {
    auto name = get.getName();
    if (isDecimalParserBinding(name))
      return decimalParserValueIsUsed(get.getResult(), name);
  }
  if (auto call = dyn_cast<IntrinsicCallOp>(op))
    if (call.getId() == INTR_Number || call.getId() == INTR_JSON_parse ||
        call.getId() == INTR_JSON_rawJSON)
      return !call.getArgs().empty() &&
             needsDynamicDecimalParser(call.getArgs().front());
  return std::nullopt;
}

struct TemporalLinkDemand {
  bool required = false;
  bool named = false;
  unsigned types = 0;
};

static bool isNonRealmTest262HostMethod(tsllvm::dyn::ObjectGetOp get) {
  using namespace tsllvm::dyn;
  if (!get)
    return false;
  auto key = unwrapLookupKey(get.getRight()).getDefiningOp<StringOp>();
  return key &&
         (key.getValue() == "detachArrayBuffer" || key.getValue() == "gc");
}

static bool observesTest262HostRealm(mlir::Value host) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  return lookupValueHasUse(host, [](OpOperand &use) {
    auto *owner = use.getOwner();
    if (auto get = dyn_cast<ObjectGetOp>(owner))
      return use.getOperandNumber() != 0 || !isNonRealmTest262HostMethod(get);
    // A direct method call also passes the host as its receiver.
    if (auto call = dyn_cast<InvokeOp>(owner);
        call && use.getOperandNumber() == 1) {
      auto get =
          unwrapLookupValue(call.getCallee()).getDefiningOp<ObjectGetOp>();
      return !isNonRealmTest262HostMethod(get) ||
             unwrapLookupValue(get.getLeft()) != unwrapLookupValue(use.get());
    }
    return true;
  });
}

static bool observesObjectReflection(mlir::Value object) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  return lookupValueHasUse(object, [](OpOperand &use) {
    auto get = dyn_cast<ObjectGetOp>(use.getOwner());
    if (!get || use.getOperandNumber() != 0)
      return true;
    auto key = unwrapLookupKey(get.getRight()).getDefiningOp<StringOp>();
    if (!key || key.getValue() != "prototype")
      return true;
    // The inherited brand-tag method cannot enumerate the receiver's names.
    return lookupValueHasUse(get.getResult(), [](OpOperand &prototypeUse) {
      auto method = dyn_cast<ObjectGetOp>(prototypeUse.getOwner());
      if (!method || prototypeUse.getOperandNumber() != 0)
        return true;
      auto key = unwrapLookupKey(method.getRight()).getDefiningOp<StringOp>();
      return !key || key.getValue() != "toString";
    });
  });
}

static unsigned observeTemporalTypes(mlir::Value value) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  unsigned types = 0;
  bool escapes = lookupValueHasUse(value, [&](OpOperand &use) {
    auto get = dyn_cast<ObjectGetOp>(use.getOwner());
    if (!get || use.getOperandNumber() != 0)
      return true;
    auto key = unwrapLookupKey(get.getRight()).getDefiningOp<StringOp>();
    if (!key)
      return true;
    // The installed constructors are own data properties. Other lookups
    // could reach an inherited accessor with the namespace as its receiver.
    unsigned type = llvm::StringSwitch<unsigned>(key.getValue())
                        .Case("Duration", TSLLVM_LINK_TEMPORAL)
                        .Case("Instant", TSLLVM_LINK_TEMPORAL_INSTANT)
                        .Case("PlainTime", TSLLVM_LINK_TEMPORAL_PLAIN_TIME)
                        .Case("PlainDate", TSLLVM_LINK_TEMPORAL_PLAIN_DATE)
                        .Default(0);
    types |= type;
    return type == 0;
  });
  return escapes ? TSLLVM_LINK_TEMPORAL_TYPES : types;
}

static TemporalLinkDemand collectTemporalLinkDemand(mlir::ModuleOp module,
                                                    bool closedWorld) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  RealmBindings bindings{};
  bool opaque = !closedWorld;
  bool receiverEscapes = false;
  bool observesReceiverProperties = false;
  bool named = false;
  unsigned types = 0;
  auto observeKey = [&](Value receiver, Value value) {
    auto key = unwrapLookupKey(value).getDefiningOp<StringOp>();
    auto name = key ? key.getValue() : llvm::StringRef{};
    observesReceiverProperties |=
        (!key && !isNumericPropertyKey(value)) ||
        llvm::StringSwitch<bool>(name)
            .Cases({"Temporal", "$262", "get", "has", "ownKeys",
                    "getOwnPropertyNames", "getOwnPropertyDescriptor",
                    "getOwnPropertyDescriptors", "defineProperty",
                    "defineProperties", "keys"},
                   true)
            .Default(false);
    return isRealmGlobalValue(receiver) ? name : llvm::StringRef{};
  };
  module.walk([&](Operation *op) {
    llvm::StringRef name;
    Value lookup;
    if (auto get = dyn_cast<RealmGetOp>(op)) {
      name = get.getName();
      lookup = get.getResult();
    } else if (auto get = dyn_cast<ObjectGetOp>(op)) {
      name = observeKey(get.getLeft(), get.getRight());
      lookup = get.getResult();
    } else if (auto has = dyn_cast<ObjectHasOp>(op))
      // `key in object` puts the key on the left.
      name = observeKey(has.getRight(), has.getLeft());
    else if (auto set = dyn_cast<ObjectSetOp>(op))
      name = observeKey(set.getObject(), set.getKey());
    else if (auto remove = dyn_cast<ObjectDeleteOp>(op))
      name = observeKey(remove.getObject(), remove.getKey());
    else if (auto call = dyn_cast<IntrinsicCallOp>(op)) {
      auto binding = realmBindingForIntrinsic(call.getId());
      observesReceiverProperties |=
          binding == TSLLVM_REALM_Object || binding == TSLLVM_REALM_Reflect;
      switch (call.getId()) {
      case INTR_eval_assign_global:
      case INTR_eval_check_global:
      case INTR_eval_define_global:
      case INTR_eval_resolve_global:
      case INTR_script_delete_global:
        if (!call.getArgs().empty()) {
          if (auto key = unwrapLookupKey(call.getArgs().front())
                             .getDefiningOp<StringOp>())
            name = key.getValue();
          else
            opaque = true;
        }
        break;
      }
    }
    if (name == "Temporal")
      types |=
          lookup ? observeTemporalTypes(lookup) : TSLLVM_LINK_TEMPORAL_TYPES;
    named |= name == "Temporal";
    observesReceiverProperties |=
        (name == "Object" && (!lookup || observesObjectReflection(lookup))) ||
        name == "Reflect" || isa<ForInOp, BuiltinGetOp, BuiltinLinkOp>(op);
    // Detaching a buffer or requesting GC only uses the native host hook.
    // Escapes and other host properties can expose a realm.
    if (name == "$262")
      opaque |= !lookup || observesTest262HostRealm(lookup);
    if (isa<SloppyReceiverOp>(op) ||
        (isa<func::FuncOp>(op) && !cast<func::FuncOp>(op).isExternal()))
      receiverEscapes |=
          observeRealmBindings(op, bindings, /*allowNamedUses=*/true)
              .wasInterrupted();
    else if (!opaque && !(name == "Temporal" && isa<RealmGetOp>(op)) &&
             (isa<RealmGetOp, RealmGlobalOp, func::FuncOp>(op) ||
              isa<LLVM::LLVMDialect>(op->getDialect())))
      opaque = observeRealmBindings(op, bindings, /*allowNamedUses=*/true)
                   .wasInterrupted();
  });
  // Passing a possible realm receiver through closed program code only exposes
  // Temporal if the program can look up its name or inspect property names.
  const bool indirect = opaque ||
                        (receiverEscapes && observesReceiverProperties) ||
                        bindings[TSLLVM_REALM_Temporal] != 0;
  return {named || indirect, named,
          indirect ? TSLLVM_LINK_TEMPORAL_TYPES : types};
}

static bool intrinsicNeedsNativeDispatch(uint64_t id) {
  switch (id) {
#define REALM_NATIVE_DISPATCH(name, entry)                                     \
  case INTR_##name##_##entry:                                                  \
    return true;
#include "tsllvm_realm_bindings.def"
  default:
    return false;
  }
}

static bool observesArrayFromAsync(mlir::Operation *op) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  if (isa<ArrayConstructorOp>(op))
    return true;
  if (auto get = dyn_cast<RealmGetOp>(op))
    return get.getName() == "Array";
  if (auto key = dyn_cast<StringOp>(op))
    return key.getValue() == "fromAsync";
  if (auto get = dyn_cast<ObjectGetOp>(op)) {
    Value key = unwrapLookupKey(get.getRight());
    if (auto name = key.getDefiningOp<StringOp>())
      return name.getValue() == "constructor";
    return !key.getDefiningOp<NumberOp>() &&
           unwrapLookupValue(get.getLeft()).getDefiningOp<ArrayNewOp>();
  }
  return false;
}

static bool observesStackTrace(mlir::Operation *op) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  if (isa<StackSiteOp, StackCaptureOp, RealmGlobalOp>(op))
    return true;
  if (auto get = dyn_cast<RealmGetOp>(op))
    return get.getName() == "Reflect";
  Value key;
  if (auto get = dyn_cast<ObjectGetOp>(op))
    key = get.getRight();
  else if (auto has = dyn_cast<ObjectHasOp>(op))
    key = has.getLeft();
  if (key)
    return !isa_and_nonnull<StringOp, NumberOp, BoolOp, NullOp, UndefinedOp>(
        unwrapLookupKey(key).getDefiningOp());
  if (auto str = dyn_cast<StringOp>(op))
    return llvm::StringSwitch<bool>(str.getValue())
        .Cases({"captureStackTrace", "getOwnPropertyDescriptor",
                "getOwnPropertyDescriptors", "getOwnPropertyNames", "hasOwn",
                "hasOwnProperty", "propertyIsEnumerable", "defineProperty",
                "defineProperties"},
               true)
        .Default(false);
  return false;
}

static InitialLinkDemand
collectInitialLinkDemand(mlir::ModuleOp module, bool pruneRuntime,
                         bool pruneFeatures, bool scanNormalization,
                         bool scanDate, bool reportDecimal) {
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
  bool arrayFromAsync = false;
  bool asyncDrain = false;
  bool decimalParser = !pruneRuntime;
  bool stackTrace = !pruneRuntime;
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
        if (!arrayFromAsync)
          arrayFromAsync = observesArrayFromAsync(op);
        if (isa<CommonJSPartialExportsOp>(op))
          families |= TSLLVM_LINK_PROXY;
        createsRealms |= isa<Test262InstallOp>(op);
        if (auto get = dyn_cast<BuiltinGetOp>(op))
          nativeDispatch |= builtinNeedsNativeDispatch(get.getModuleId());
        else if (auto link = dyn_cast<BuiltinLinkOp>(op))
          nativeDispatch |= builtinNeedsNativeDispatch(link.getModuleId());
        asyncDrain |= isa<AsyncDrainOp>(op);
        if (!stackTrace)
          stackTrace = observesStackTrace(op);
      }
      if (pruneRuntime &&
          (reportDecimal ||
           (!decimalParser && decimalPolicy == DecimalPolicy::Auto))) {
        if (auto demand = decimalParserDemand(op)) {
          bool retain = decimalPolicy == DecimalPolicy::FastFloat ||
                        (decimalPolicy == DecimalPolicy::Auto && *demand);
          decimalParser |= retain;
          if (reportDecimal)
            llvm::errs() << "tsllvm: decimal parser site " << op->getName()
                         << " at " << op->getLoc() << " requests "
                         << (retain ? "fast-float" : "scalar") << " ("
                         << (decimalPolicy != DecimalPolicy::Auto ? "forced"
                             : *demand ? "dynamic input or escaping binding"
                                       : "no dynamic parsing demand")
                         << ")\n";
        }
      }
      if (!demand.normalization)
        demand.normalization = observesNormalization(op);
      if (scanDate)
        date.observe(op);
    });
  }

  if (pruneRuntime) {
    demand.bindings = bindings;
    arrayFromAsync |=
        gatherLazyBindings && lazyBindings[TSLLVM_REALM_Array] != 0;
    if (arrayFromAsync) {
      demand.features |= TSLLVM_LINK_ARRAY_FROM_ASYNC;
      nativeDispatch = true;
    } else {
      demand.features &= ~TSLLVM_LINK_ARRAY_FROM_ASYNC;
    }
#define REALM_NATIVE_DISPATCH(name, entry)                                     \
  if (gatherLazyBindings)                                                      \
    demand.bindings[TSLLVM_REALM_##name] = lazyBindings[TSLLVM_REALM_##name];  \
  nativeDispatch |= demand.bindings[TSLLVM_REALM_##name] != 0;
#include "tsllvm_realm_bindings.def"
    for (unsigned i = 0; i < demand.bindings.size(); ++i)
      if (demand.bindings[i])
        families |= realmFamily(i);
    demand.features =
        (demand.features & ~TSLLVM_LINK_REALM_FAMILIES) | families;
    if (!createsRealms)
      demand.features &= ~TSLLVM_LINK_REALMS;
    if (!nativeDispatch || asyncDrain)
      demand.features &= ~TSLLVM_LINK_NATIVE_DISPATCH;
    if (nativeDispatch || asyncDrain)
      demand.features |= TSLLVM_LINK_HOST_JOBS;
    else
      demand.features &= ~TSLLVM_LINK_HOST_JOBS;
  }
  demand.dateLocale =
      scanDate && (demand.features & TSLLVM_LINK_DATE) && date.required();
  if (demand.normalization)
    demand.features |= TSLLVM_LINK_NORMALIZATION;
  else
    demand.features &= ~TSLLVM_LINK_NORMALIZATION;
  if (decimalPolicy == DecimalPolicy::FastFloat ||
      (decimalPolicy == DecimalPolicy::Auto && decimalParser))
    demand.features |= TSLLVM_LINK_DECIMAL_PARSER;
  else
    demand.features &= ~TSLLVM_LINK_DECIMAL_PARSER;
  if (stackTrace)
    demand.features |= TSLLVM_LINK_STACKS;
  else
    demand.features &= ~TSLLVM_LINK_STACKS;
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
  // Temporal parses its inputs in the native provider.
  bindings[TSLLVM_REALM_Temporal] = 0;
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
    auto observed = collectNamedPrimitiveLocaleDemand(module);
    demand.numbers |= observed.numbers;
    demand.collator |= observed.collator;
    demand.uppercase |= observed.uppercase;
  }

private:
  mlir::ModuleOp module;
  PrimitiveLocaleDemand &demand;
};
