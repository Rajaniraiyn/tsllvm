// Included by Backend.cpp after ProgramReachability.inc.
static bool programMayObserveDateLocaleMethods(mlir::ModuleOp module) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  auto localeName = [](llvm::StringRef name) {
    return name == "toLocaleString" || name == "toLocaleDateString" ||
           name == "toLocaleTimeString";
  };
  auto mayChangeLookup = [](Value key) {
    if (auto literal = key.getDefiningOp<StringOp>()) {
      auto name = literal.getValue();
      return name == "global" || name == "globalThis" || name == "__proto__";
    }
    return !key.getDefiningOp<NumberOp>();
  };
  auto isRealmGlobal = [](Value receiver) {
    if (auto get = receiver.getDefiningOp<RealmGetOp>())
      return get.getName() == "globalThis" || get.getName() == "global";
    return static_cast<bool>(receiver.getDefiningOp<RealmGlobalOp>());
  };
  bool observesDate = false;
  bool observesLocaleMethod = false;
  bool observesReflect = false;
  bool observesGet = false;
  bool mutableLookup = false;
  llvm::SmallVector<Value> computedReceivers;
  llvm::StringMap<bool> arrayBindings;
  module.walk([&](Operation *op) {
    if (auto literal = dyn_cast<StringOp>(op)) {
      auto name = literal.getValue();
      observesDate |= name == "Date" || name == "toLocaleDateString" ||
                      name == "toLocaleTimeString";
      observesLocaleMethod |= localeName(name) ||
                              name == "getOwnPropertyDescriptor" ||
                              name == "getOwnPropertyDescriptors";
      observesReflect |= name == "Reflect";
      observesGet |= name == "get";
      mutableLookup |= name == "setPrototypeOf" || name == "__proto__" ||
                       name == "getPrototypeOf" || name == "prototype" ||
                       name == "defineProperty" || name == "defineProperties";
    } else if (auto get = dyn_cast<ObjectGetOp>(op)) {
      Value key = get.getRight();
      if (!key.getDefiningOp<StringOp>() && !key.getDefiningOp<NumberOp>()) {
        computedReceivers.push_back(get.getLeft());
        observesDate |= isRealmGlobal(get.getLeft());
      }
    } else if (auto set = dyn_cast<ObjectSetOp>(op)) {
      mutableLookup |= mayChangeLookup(set.getKey());
    } else if (auto define = dyn_cast<ObjectDefineOp>(op)) {
      mutableLookup |=
          (define.getMode() & 3) == 1 || mayChangeLookup(define.getKey());
    } else if (auto ref = dyn_cast<GlobalRefOp>(op)) {
      llvm::StringRef name = ref.getName();
      for (Operation *user : ref.getRef().getUsers()) {
        if (!isa<LoadOp>(user)) {
          auto store = dyn_cast<StoreOp>(user);
          bool storesArray =
              store && store.getValue().getDefiningOp<ArrayNewOp>();
          auto [entry, inserted] = arrayBindings.try_emplace(name, storesArray);
          if (!inserted)
            entry->second &= storesArray;
        }
      }
    } else if (auto get = dyn_cast<RealmGetOp>(op)) {
      observesDate |= get.getName() == "Date";
      observesReflect |= get.getName() == "Reflect";
    } else if (auto call = dyn_cast<IntrinsicCallOp>(op)) {
      observesDate |=
          realmBindingForIntrinsic(call.getId()) == TSLLVM_REALM_Date;
      observesLocaleMethod |=
          call.getId() == INTR_Reflect_get ||
          call.getId() == INTR_Reflect_getOwnPropertyDescriptor;
    } else if (auto value = dyn_cast<IntrinsicValueOp>(op)) {
      observesDate |=
          realmBindingForIntrinsic(value.getId()) == TSLLVM_REALM_Date;
      observesLocaleMethod |=
          value.getId() == INTR_Reflect_get ||
          value.getId() == INTR_Reflect_getOwnPropertyDescriptor;
    }
    return observesDate && observesLocaleMethod ? WalkResult::interrupt()
                                                : WalkResult::advance();
  });
  if (!observesDate)
    return false;
  if (observesLocaleMethod || (observesReflect && observesGet))
    return true;
  // In the original realm, neither the global object nor an array's
  // prototype chain implements Date methods. Treat unknown receivers and
  // code that can replace a relevant binding or prototype conservatively.
  return llvm::any_of(computedReceivers, [&](Value receiver) {
    if (mutableLookup)
      return true;
    if (auto check = receiver.getDefiningOp<CheckInitOp>())
      receiver = check.getValue();
    if (isRealmGlobal(receiver) || receiver.getDefiningOp<ArrayNewOp>())
      return false;
    if (auto load = receiver.getDefiningOp<LoadOp>())
      if (auto ref = load.getRef().getDefiningOp<GlobalRefOp>())
        return !arrayBindings.lookup(ref.getName());
    return true;
  });
}

static bool installDateLocaleProvider(llvm::Module &program) {
  auto *entry = program.getFunction("tsjs_main");
  if (!entry || entry->isDeclaration())
    return false;
  auto &context = program.getContext();
  auto *ptr = llvm::PointerType::getUnqual(context);
  auto *i32 = llvm::Type::getInt32Ty(context);
  auto *i64 = llvm::Type::getInt64Ty(context);
  auto *f64 = llvm::Type::getDoubleTy(context);
  auto declare = [&](llvm::StringRef name, llvm::Type *result,
                     llvm::ArrayRef<llvm::Type *> parameters) {
    return program.getOrInsertFunction(
        name, llvm::FunctionType::get(result, parameters, false));
  };
  auto canonicalize =
      declare("tsllvm_icu_locale_canonicalize", i32, {ptr, i32, ptr});
  auto resolve = declare("tsllvm_icu_configure_date_locale", ptr,
                         {ptr, i64, ptr, ptr, ptr, ptr});
  auto zone = declare("tsllvm_icu_resolve_date_zone", i32, {ptr, i32, ptr});
  auto prime = declare("tsllvm_icu_date_prime_default_zone", i32, {});
  auto format = declare("tsllvm_icu_date_with_options", ptr,
                        {ptr, ptr, i32, ptr, i32, f64, ptr});
  auto install =
      declare("tsllvm_rt_intl_install_date_locale_provider",
              llvm::Type::getVoidTy(context), {ptr, ptr, ptr, ptr, ptr});
  llvm::IRBuilder<> builder(&*entry->getEntryBlock().getFirstInsertionPt());
  builder.CreateCall(install,
                     {canonicalize.getCallee(), resolve.getCallee(),
                      zone.getCallee(), prime.getCallee(), format.getCallee()});
  return true;
}
