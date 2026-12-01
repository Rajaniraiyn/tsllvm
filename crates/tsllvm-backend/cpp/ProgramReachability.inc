// Included by Backend.cpp. Use dyn operations to establish which realm
// bindings and runtime capabilities the linked program can observe.

using RealmBindings = std::array<uint8_t, TSLLVM_REALM_BINDING_COUNT>;

static mlir::Value unwrapLookupValue(mlir::Value value) {
  for (;;) {
    if (auto check = value.getDefiningOp<tsllvm::dyn::CheckInitOp>())
      value = check.getValue();
    else if (auto hint = value.getDefiningOp<tsllvm::dyn::TypeHintOp>())
      value = hint.getValue();
    else
      return value;
  }
}

static mlir::Value unwrapLookupKey(mlir::Value value) {
  value = unwrapLookupValue(value);
  while (auto conversion = value.getDefiningOp<tsllvm::dyn::PropertyKeyOp>())
    value = unwrapLookupValue(conversion.getValue());
  return value;
}

static bool
lookupValueHasUse(mlir::Value value,
                  llvm::function_ref<bool(mlir::OpOperand &)> matches) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  llvm::DenseSet<Value> visited;
  llvm::SmallVector<Value> pending{value};
  while (!pending.empty()) {
    Value current = pending.pop_back_val();
    if (!visited.insert(current).second)
      continue;
    for (OpOperand &use : current.getUses()) {
      Operation *user = use.getOwner();
      if (isa<CheckInitOp, TypeHintOp>(user)) {
        pending.push_back(user->getResult(0));
        continue;
      }
      if (auto branch = dyn_cast<BranchOpInterface>(user)) {
        if (auto argument =
                branch.getSuccessorBlockArgument(use.getOperandNumber())) {
          pending.push_back(*argument);
          continue;
        }
      }
      if (!isa<IsExceptionOp>(user) && matches(use))
        return true;
    }
  }
  return false;
}

static bool isRealmGlobalValue(mlir::Value receiver) {
  using namespace tsllvm::dyn;
  receiver = unwrapLookupValue(receiver);
  if (auto get = receiver.getDefiningOp<RealmGetOp>())
    return get.getName() == "globalThis" || get.getName() == "global";
  return static_cast<bool>(receiver.getDefiningOp<RealmGlobalOp>());
}

static RealmBindings keepAllRealmBindings() {
  RealmBindings all;
  all.fill(1);
  return all;
}

static int realmBindingByName(llvm::StringRef name) {
  return llvm::StringSwitch<int>(name)
#define REALM_BINDING(name) .Case(#name, TSLLVM_REALM_##name)
#include "tsllvm_realm_bindings.def"
#undef REALM_BINDING
      .Default(-1);
}

static int realmBindingForIntrinsic(uint64_t id) {
  switch (id) {
#define CONSOLE(name, formatter, args, effects, specialization)                \
  case INTR_##name:                                                            \
    return TSLLVM_REALM_console;
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)          \
  case INTR_##name:                                                            \
    return TSLLVM_REALM_##name;
#define GLOBAL_METHOD(owner, name, arity, handler, effects)                    \
  case INTR_##owner##_##name:                                                  \
    return TSLLVM_REALM_##owner;
#define MATH_METHOD(name, arity, policy, entry, scalar)                        \
  case INTR_Math_##name:                                                       \
    return TSLLVM_REALM_Math;
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#include "tsllvm_intrinsics.def"
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef MATH_METHOD
#undef GLOBAL_METHOD
#undef CONSTRUCTOR
#undef CONSOLE
  default:
    return -1;
  }
}

static mlir::WalkResult
observeNamedRealmUses(mlir::Value value, RealmBindings &reachable) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  bool escapes = lookupValueHasUse(value, [&](OpOperand &use) {
    if (use.getOperandNumber() != 0)
      return true;
    Operation *owner = use.getOwner();
    Value key;
    if (auto get = dyn_cast<ObjectGetOp>(owner))
      key = get.getRight();
    else if (auto set = dyn_cast<ObjectSetOp>(owner))
      key = set.getKey();
    else if (auto remove = dyn_cast<ObjectDeleteOp>(owner))
      key = remove.getKey();
    else
      return true;
    auto literal = unwrapLookupKey(key).getDefiningOp<StringOp>();
    if (!literal || literal.getValue() == "global" ||
        literal.getValue() == "globalThis")
      return true;
    if (int binding = realmBindingByName(literal.getValue()); binding >= 0)
      reachable[binding] = 1;
    return false;
  });
  return escapes ? WalkResult::interrupt() : WalkResult::advance();
}

static mlir::WalkResult observeRealmBindings(mlir::Operation *op,
                                             RealmBindings &reachable,
                                             bool allowNamedUses = false) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  auto keep = [&](int binding) {
    // An unknown binding can invoke an inherited getter. Named-use analysis
    // separately checks the getter's possible uses of its receiver.
    if (binding < 0)
      return allowNamedUses ? WalkResult::advance() : WalkResult::interrupt();
    reachable[binding] = 1;
    return WalkResult::advance();
  };
  auto keepModule = [&](uint64_t id) {
    switch (id) {
    case BUILTIN_MODULE_console:
      return keep(TSLLVM_REALM_console);
    case BUILTIN_MODULE_events:
    case BUILTIN_MODULE_path:
    case BUILTIN_MODULE_path_posix:
    case BUILTIN_MODULE_path_win32:
    case BUILTIN_MODULE_module:
    case BUILTIN_MODULE_tty:
      return WalkResult::advance();
    case BUILTIN_MODULE_perf_hooks:
      return keep(TSLLVM_REALM_performance);
    case BUILTIN_MODULE_fs:
      keep(TSLLVM_REALM_Date);
      return keep(TSLLVM_REALM_Buffer);
    case BUILTIN_MODULE_url:
      return keep(TSLLVM_REALM_URLSearchParams);
    case BUILTIN_MODULE_util:
      keep(TSLLVM_REALM_Date);
      keep(TSLLVM_REALM_Map);
      keep(TSLLVM_REALM_Proxy);
      return keep(TSLLVM_REALM_ArrayBuffer);
    case BUILTIN_MODULE_os:
    case BUILTIN_MODULE_buffer:
      return keep(TSLLVM_REALM_Buffer);
    case BUILTIN_MODULE_fs_promises:
    case BUILTIN_MODULE_ffi:
      return keep(TSLLVM_REALM_ArrayBuffer);
    default:
      return WalkResult::interrupt();
    }
  };
  if (isa<Test262InstallOp>(op) || (!allowNamedUses && isa<AsyncInstallOp>(op)) ||
      isa<LLVM::LLVMDialect>(op->getDialect()))
    return WalkResult::interrupt();
  if (isa<RealmGlobalOp, SloppyReceiverOp>(op))
    return allowNamedUses ? observeNamedRealmUses(op->getResult(0), reachable)
                          : WalkResult::interrupt();
  if (auto function = dyn_cast<func::FuncOp>(op);
      function && function.isExternal()) {
    // These C export shims only guard and call the module initializer,
    // which this walk already visits.
    auto name = function.getSymName();
    if (!function.isPrivate() || (name != "tsllvm_rt_library_enter" &&
                                  name != "tsllvm_rt_library_leave"))
      return WalkResult::interrupt();
  }
  if (auto function = dyn_cast<func::FuncOp>(op);
      allowNamedUses && function && !function.isExternal()) {
    // An inherited accessor can receive the realm even when its caller
    // uses a literal key. Check the compiled strict this uses too.
    for (unsigned i = 0; i < function.getNumArguments(); ++i)
      if (function.getArgAttr(i, "dyn.realm_receiver") &&
          observeNamedRealmUses(function.getArgument(i), reachable)
              .wasInterrupted())
        return WalkResult::interrupt();
  }
  if (auto link = dyn_cast<BuiltinLinkOp>(op))
    return keepModule(link.getModuleId());
  if (auto get = dyn_cast<BuiltinGetOp>(op))
    return keepModule(get.getModuleId());
  if (auto lookup = dyn_cast<RealmGetOp>(op)) {
    auto name = lookup.getName();
    if (name == "global" || name == "globalThis")
      return allowNamedUses ? observeNamedRealmUses(lookup.getResult(), reachable)
                            : WalkResult::interrupt();
    return keep(realmBindingByName(name));
  }
  // Internal entries may operate on the real realm through their native
  // arguments, as the indirect eval binding operations do.
  if (auto call = dyn_cast<IntrinsicCallOp>(op);
      call && realmBindingForIntrinsic(call.getId()) < 0)
    return WalkResult::interrupt();
  if (auto value = dyn_cast<IntrinsicValueOp>(op))
    return keep(realmBindingForIntrinsic(value.getId()));
  if (auto guard = dyn_cast<IntrinsicPristineOp>(op))
    return keep(realmBindingForIntrinsic(guard.getId()));
  return WalkResult::advance();
}

static unsigned realmFamily(int binding) {
  switch (binding) {
  case TSLLVM_REALM_URLSearchParams:
    return TSLLVM_LINK_NODE_URL;
  case TSLLVM_REALM_Buffer:
    return TSLLVM_LINK_NODE_BUFFER | TSLLVM_LINK_BINARY;
  case TSLLVM_REALM_performance:
  case TSLLVM_REALM_Performance:
    return TSLLVM_LINK_NODE_PERFORMANCE;
  case TSLLVM_REALM_TextEncoder:
    return TSLLVM_LINK_WEB_TEXT | TSLLVM_LINK_BINARY;
  case TSLLVM_REALM_TextDecoder:
    return TSLLVM_LINK_WEB_TEXT_DECODER | TSLLVM_LINK_BINARY;
#define REALM_BINDING(name)
#define REALM_FAMILY(name, family)                                             \
  case TSLLVM_REALM_##name:                                                    \
    return TSLLVM_LINK_##family;
#include "tsllvm_realm_bindings.def"
#undef REALM_FAMILY
#undef REALM_BINDING
  default:
    return 0;
  }
}

// These operations can forward program values or compute primitives without
// introducing a new source of provider-dependent values. The walk still
// inspects the operations that produced their inputs and defined their callees.
static bool isLinkDemandTransparent(mlir::Operation *op) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  if (auto call = dyn_cast<IntrinsicCallOp>(op))
    return realmBindingForIntrinsic(call.getId()) == TSLLVM_REALM_console;
  if (auto define = dyn_cast<ObjectDefineOp>(op)) {
    // The walk visits every definition in the chain. An unknown
    // receiver, key or definition mode widens demand at that operation.
    return define.getMode() == 0 && define.getKey().getDefiningOp<StringOp>() &&
           (define.getObject().getDefiningOp<ObjectNewOp>() ||
            define.getObject().getDefiningOp<ObjectDefineOp>());
  }
  return isa<ModuleOp, func::CallOp, func::ReturnOp, cf::BranchOp,
             cf::CondBranchOp, cf::SwitchOp, UndefinedOp, NullOp, HoleOp,
             BoolOp, NumberOp, StringOp, BinaryOp, UnaryOp, TypeHintOp,
             TruthyOp, IsNullishOp, CheckInitOp, IsExceptionOp,
             ReturnExceptionOp, ReportExceptionOp, LocalOp, GlobalOp,
             GlobalRefOp, LoadOp, StoreOp, NumberPairOp, NumberSubOp,
             NumberToInt32Op, BoxScalarOp, UnboxScalarOp, arith::ConstantOp,
             arith::SIToFPOp, arith::CmpFOp, arith::AddFOp, arith::SubFOp,
             arith::MulFOp, arith::DivFOp, PrintOp, ConsoleStatusOp,
             ThrowErrorOp, RaiseOp, RaiseAtOp, ExceptionSiteOp, ResumeRaiseOp,
             StackSiteOp, StackFormatFrameOp, ObjectNewOp>(op);
}

static unsigned observeLinkFeatures(mlir::Operation *op) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  if (isa<BigIntOp>(op))
    return TSLLVM_LINK_BIGINT;
  if (isa<ObjectNewOp>(op))
    return TSLLVM_LINK_OBJECTS;
  if (auto function = dyn_cast<func::FuncOp>(op))
    return function.isExternal() ? TSLLVM_LINK_ALL : 0;
  return isLinkDemandTransparent(op) ? 0 : TSLLVM_LINK_ALL;
}

static bool builtinNeedsNativeDispatch(uint64_t id) {
  enum class BuiltinMode {
    Default,
    NamedOnly,
    PrefixedNamedOnly,
    Dispatcher,
    LazyDispatcher,
    PropertyAlias,
  };
  static constexpr std::array modes{
#define BUILTIN_MODULE(name, load, mode) BuiltinMode::mode,
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#include "tsllvm_intrinsics.def"
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
#undef BUILTIN_MODULE
  };
  static_assert(modes.size() == BUILTIN_MODULE_COUNT);
  return id < modes.size() && modes[id] == BuiltinMode::LazyDispatcher;
}

static void specializeLinkFeatureLoads(llvm::Module &module,
                                       llvm::GlobalVariable &flag,
                                       unsigned features) {
  if (!llvm::all_of(flag.users(), [](llvm::User *user) {
        return llvm::isa<llvm::LoadInst>(user);
      }))
    return;

  llvm::SmallSetVector<llvm::Function *, 32> changed;
  while (!flag.use_empty()) {
    auto *load = llvm::cast<llvm::LoadInst>(*flag.user_begin());
    changed.insert(load->getFunction());
    load->replaceAllUsesWith(llvm::ConstantInt::get(load->getType(), features));
    load->eraseFromParent();
  }
  flag.eraseFromParent();

  // Remove folded edges before the inliner builds its call graph. The same
  // cleanup at -O0 lets GlobalDCE drop unreferenced runtime handlers.
  llvm::FunctionAnalysisManager fam;
  llvm::PassBuilder pb;
  pb.registerFunctionAnalyses(fam);
  llvm::FunctionPassManager fpm;
  fpm.addPass(llvm::SCCPPass());
  fpm.addPass(llvm::InstSimplifyPass());
  fpm.addPass(llvm::SimplifyCFGPass());
  for (auto *fn : changed)
    fpm.run(*fn, fam);

  if (features != TSLLVM_LINK_ALL) {
    llvm::ModuleAnalysisManager mam;
    pb.registerModuleAnalyses(mam);
    llvm::GlobalDCEPass().run(module, mam);
  }
}
