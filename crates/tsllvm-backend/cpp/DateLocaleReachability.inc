// Included by Backend.cpp after ProgramReachability.inc.
static mlir::Value unwrapDateLookupValue(mlir::Value value) {
  for (;;) {
    if (auto check = value.getDefiningOp<tsllvm::dyn::CheckInitOp>())
      value = check.getValue();
    else if (auto hint = value.getDefiningOp<tsllvm::dyn::TypeHintOp>())
      value = hint.getValue();
    else
      return value;
  }
}

static mlir::Value unwrapDateLookupKey(mlir::Value value) {
  value = unwrapDateLookupValue(value);
  while (auto conversion = value.getDefiningOp<tsllvm::dyn::PropertyKeyOp>())
    value = unwrapDateLookupValue(conversion.getValue());
  return value;
}

static bool programMayObserveDateLocaleMethods(mlir::ModuleOp module) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  auto localeName = [](llvm::StringRef name) {
    return name == "toLocaleString" || name == "toLocaleDateString" ||
           name == "toLocaleTimeString";
  };
  auto mayChangeLookup = [](Value key) {
    key = unwrapDateLookupKey(key);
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
  auto isDateConstructor = [](Value value) {
    value = unwrapDateLookupValue(value);
    if (auto global = value.getDefiningOp<RealmGetOp>())
      return global.getName() == "Date";
    if (auto intrinsic = value.getDefiningOp<IntrinsicValueOp>())
      return intrinsic.getId() == INTR_Date;
    return false;
  };
  auto isDatePrototype = [&](Value value) {
    auto get = unwrapDateLookupValue(value).getDefiningOp<ObjectGetOp>();
    if (!get || !isDateConstructor(get.getLeft()))
      return false;
    auto key = unwrapDateLookupKey(get.getRight()).getDefiningOp<StringOp>();
    return key && key.getValue() == "prototype";
  };
  bool observesDate = false;
  bool observesLocaleMethod = false;
  bool createsDate = false;
  bool exposesDatePrototype = false;
  bool enumeratesDescriptors = false;
  bool mutableLookup = false;
  llvm::SmallVector<Value> computedReceivers;
  llvm::StringMap<bool> arrayBindings;
  llvm::StringMap<bool> datePrototypeBindings;
  llvm::SmallVector<Value> datePrototypeRefs;
  auto observeReflectGet = [&](ValueRange args) {
    if (args.size() < 2)
      return;
    Value key = unwrapDateLookupKey(args[1]);
    if (!key.getDefiningOp<StringOp>() && !key.getDefiningOp<NumberOp>())
      computedReceivers.push_back(unwrapDateLookupValue(args[0]));
  };
  module.walk([&](Operation *op) {
    if (auto literal = dyn_cast<StringOp>(op)) {
      auto name = literal.getValue();
      observesDate |= name == "Date" || name == "toLocaleDateString" ||
                      name == "toLocaleTimeString";
      observesLocaleMethod |= localeName(name);
      mutableLookup |= name == "setPrototypeOf" || name == "__proto__";
      enumeratesDescriptors |= name == "getOwnPropertyDescriptors";
    } else if (auto get = dyn_cast<ObjectGetOp>(op)) {
      Value receiver = unwrapDateLookupValue(get.getLeft());
      Value key = unwrapDateLookupKey(get.getRight());
      exposesDatePrototype |= isDatePrototype(get.getResult());
      if (!key.getDefiningOp<StringOp>() && !key.getDefiningOp<NumberOp>())
        computedReceivers.push_back(receiver);
    } else if (auto construct = dyn_cast<ConstructOp>(op)) {
      createsDate |= isDateConstructor(construct.getCallee());
    } else if (auto invoke = dyn_cast<InvokeOp>(op)) {
      if (invoke.getLabel() == "Reflect.get")
        observeReflectGet(invoke.getArgs());
    } else if (auto store = dyn_cast<StoreOp>(op)) {
      if (isDatePrototype(store.getValue())) {
        if (auto ref = store.getRef().getDefiningOp<GlobalRefOp>())
          datePrototypeBindings[ref.getName()] = true;
        else
          datePrototypeRefs.push_back(store.getRef());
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
          bool storesArray = store && unwrapDateLookupValue(store.getValue())
                                          .getDefiningOp<ArrayNewOp>();
          auto [entry, inserted] = arrayBindings.try_emplace(name, storesArray);
          if (!inserted)
            entry->second &= storesArray;
        }
      }
    } else if (auto get = dyn_cast<RealmGetOp>(op)) {
      observesDate |= get.getName() == "Date";
    } else if (auto call = dyn_cast<IntrinsicCallOp>(op)) {
      observesDate |=
          realmBindingForIntrinsic(call.getId()) == TSLLVM_REALM_Date;
      if (call.getId() == INTR_Reflect_get)
        observeReflectGet(call.getArgs());
    } else if (auto value = dyn_cast<IntrinsicValueOp>(op)) {
      observesDate |=
          realmBindingForIntrinsic(value.getId()) == TSLLVM_REALM_Date;
    }
    return observesDate && observesLocaleMethod ? WalkResult::interrupt()
                                                : WalkResult::advance();
  });
  if (!observesDate)
    return false;
  if (observesLocaleMethod || (exposesDatePrototype && enumeratesDescriptors))
    return true;
  if (!createsDate && !exposesDatePrototype)
    return false;
  // In the original realm, neither the global object nor an array's
  // prototype chain implements Date methods. Treat unknown receivers and
  // code that can replace a relevant binding or prototype conservatively.
  return llvm::any_of(computedReceivers, [&](Value receiver) {
    auto load = receiver.getDefiningOp<LoadOp>();
    auto ref =
        load ? load.getRef().getDefiningOp<GlobalRefOp>() : GlobalRefOp{};
    if (isDatePrototype(receiver) ||
        (ref && datePrototypeBindings.lookup(ref.getName())) ||
        (load && llvm::is_contained(datePrototypeRefs, load.getRef())))
      return true;
    if (!createsDate)
      return false;
    if (mutableLookup)
      return true;
    if (isRealmGlobal(receiver) || receiver.getDefiningOp<ArrayNewOp>())
      return false;
    return !ref || !arrayBindings.lookup(ref.getName());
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
