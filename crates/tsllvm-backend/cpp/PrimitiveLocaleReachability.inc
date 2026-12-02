// Included by Backend.cpp. Literal-only folding paths carry their providers
// directly. Ordinary method values need the reusable provider.
struct PrimitiveLocaleDemand {
  bool numbers = false;
  bool collator = false;
  bool uppercase = false;
};

enum PrimitiveLocaleProvider : unsigned {
  LocaleNumbers = 1,
  LocaleCollator = 2,
  LocaleUppercase = 4,
  AllPrimitiveLocaleProviders = LocaleNumbers | LocaleCollator |
      LocaleUppercase,
};

static constexpr std::pair<llvm::StringLiteral, unsigned>
    primitiveLocaleMethods[] = {
        {"toLocaleString", LocaleNumbers},
        {"localeCompare", LocaleCollator},
        {"toLocaleUpperCase", LocaleUppercase},
};

static unsigned primitiveLocaleMethod(llvm::StringRef name) {
  for (auto [method, provider] : primitiveLocaleMethods)
    if (method == name)
      return provider;
  return 0;
}

static unsigned primitiveReceiverProviders(mlir::Value value) {
  using namespace tsllvm::dyn;
  value = unwrapLookupValue(value);
  if (value.getDefiningOp<StringOp>())
    return LocaleCollator | LocaleUppercase;
  if (value.getDefiningOp<NumberOp>() || value.getDefiningOp<BigIntOp>())
    return LocaleNumbers;
  return 0;
}

static unsigned primitiveLocaleConstructor(mlir::Value value) {
  using namespace tsllvm::dyn;
  int owner = -1;
  value = unwrapLookupValue(value);
  if (auto realm = value.getDefiningOp<RealmGetOp>())
    owner = realmBindingByName(realm.getName());
  else if (auto intrinsic = value.getDefiningOp<IntrinsicValueOp>()) {
    switch (intrinsic.getId()) {
    case INTR_String:
      return LocaleCollator | LocaleUppercase;
    case INTR_Number:
    case INTR_BigInt:
      return LocaleNumbers;
    default:
      return 0;
    }
  }
  if (auto get = value.getDefiningOp<ObjectGetOp>()) {
    auto key = unwrapLookupKey(get.getRight()).getDefiningOp<StringOp>();
    if (key && key.getValue() == "constructor")
      return primitiveReceiverProviders(get.getLeft());
  }
  if (owner == TSLLVM_REALM_String)
    return LocaleCollator | LocaleUppercase;
  if (owner == TSLLVM_REALM_Number || owner == TSLLVM_REALM_BigInt)
    return LocaleNumbers;
  return 0;
}

static unsigned primitiveLocalePrototype(mlir::Value value) {
  using namespace tsllvm::dyn;
  auto get = unwrapLookupValue(value).getDefiningOp<ObjectGetOp>();
  if (!get)
    return 0;
  auto key = unwrapLookupKey(get.getRight()).getDefiningOp<StringOp>();
  if (!key || key.getValue() != "prototype")
    return 0;
  return primitiveLocaleConstructor(get.getLeft());
}

// A key on a fresh record can be observed later through reflection or object
// escape. Only discard demand when that record stays in native formatting.
static bool isLocalPrintedPropertyName(mlir::OpOperand &use) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  auto definition = dyn_cast<ObjectDefineOp>(use.getOwner());
  if (!definition || use.getOperandNumber() != 1 ||
      !isLinkDemandTransparent(definition.getOperation()))
    return false;
  Value object = definition.getObject();
  while (auto earlier = object.getDefiningOp<ObjectDefineOp>()) {
    if (!object.hasOneUse() || !isLinkDemandTransparent(earlier.getOperation()))
      return false;
    object = earlier.getObject();
  }
  if (!object.getDefiningOp<ObjectNewOp>() || !object.hasOneUse())
    return false;

  llvm::SmallVector<Value> pending{definition.getResult()};
  while (!pending.empty()) {
    for (OpOperand &receiver : pending.pop_back_val().getUses()) {
      auto *user = receiver.getOwner();
      if (auto next = dyn_cast<ObjectDefineOp>(user);
          next && receiver.getOperandNumber() == 0 &&
          isLinkDemandTransparent(user))
        pending.push_back(next.getResult());
      else if (!isa<IsExceptionOp, PrintOp>(user))
        return false;
    }
  }
  return true;
}

// A prototype passed through an opaque use may be inspected by reflection
// or through an alias. A property read has a key to check. Deleting a
// property does not expose its value.
static bool primitiveLocalePrototypeEscapes(mlir::Value value) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  return lookupValueHasUse(value, [](OpOperand &use) {
    return use.getOperandNumber() != 0 ||
           !isa<ObjectGetOp, ObjectDeleteOp>(use.getOwner());
  });
}

// Even with observable ToPrimitive on the other operand, a literal string
// operand constrains the prefix or suffix of every successful concatenation.
static bool maySpellLocaleKey(mlir::Value key, llvm::StringRef name) {
  using namespace tsllvm;
  using namespace tsllvm::dyn;
  key = unwrapLookupKey(key);
  if (auto text = key.getDefiningOp<StringOp>())
    return text.getValue() == name;
  if (key.getDefiningOp<NumberOp>() || key.getDefiningOp<BigIntOp>() ||
      key.getDefiningOp<BoolOp>() || key.getDefiningOp<UndefinedOp>() ||
      key.getDefiningOp<NullOp>())
    return false;
  auto add = key.getDefiningOp<BinaryOp>();
  if (!add || add.getKind() != BinaryKind::Add)
    return true;
  if (auto left = unwrapLookupValue(add.getLhs()).getDefiningOp<StringOp>();
      left && !name.starts_with(left.getValue()))
    return false;
  if (auto right = unwrapLookupValue(add.getRhs()).getDefiningOp<StringOp>();
      right && !name.ends_with(right.getValue()))
    return false;
  return true;
}

// An opaque value can stand for any property name. A string literal or a
// fixed part of a concatenation gives us a name to check against the receiver.
static bool hasNamedKeyEvidence(mlir::Value value) {
  using namespace tsllvm::dyn;
  value = unwrapLookupKey(value);
  if (value.getDefiningOp<StringOp>())
    return true;
  auto add = value.getDefiningOp<BinaryOp>();
  if (!add || add.getKind() != BinaryKind::Add)
    return false;
  auto nonemptyLiteral = [](mlir::Value operand) {
    auto literal = unwrapLookupValue(operand).getDefiningOp<StringOp>();
    return literal && !literal.getValue().empty();
  };
  return nonemptyLiteral(add.getLhs()) || nonemptyLiteral(add.getRhs());
}

static bool primitiveLocaleConstructorEscapes(mlir::Value value) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  return lookupValueHasUse(value, [&](OpOperand &use) {
    Operation *user = use.getOwner();
    if (use.getOperandNumber() != 0)
      return true;
    if (isa<CallOp, InvokeOp, ConstructOp, InvokeSpreadOp, ConstructSpreadOp,
            ObjectDeleteOp>(user))
      return false;
    if (auto get = dyn_cast<ObjectGetOp>(user)) {
      Value key = unwrapLookupKey(get.getRight());
      // Known prototype reads are tracked on their result.
      return !key.getDefiningOp<StringOp>() &&
             maySpellLocaleKey(key, "prototype");
    }
    return true;
  });
}

static unsigned localeLookupDemand(mlir::Value base, mlir::Value key) {
  unsigned possible = primitiveLocalePrototype(base);
  if (!possible) {
    // Without a bounded name, a computed read can be unrelated to Intl. An
    // explicit provider-bearing prototype is sufficient evidence on its own.
    if (!hasNamedKeyEvidence(key))
      return 0;
    possible = primitiveReceiverProviders(base);
    if (!possible)
      possible = AllPrimitiveLocaleProviders;
  }
  unsigned methods = 0;
  for (auto [method, provider] : primitiveLocaleMethods)
    if ((possible & provider) && maySpellLocaleKey(key, method))
      methods |= provider;
  return methods;
}

static bool isReflectGetValue(mlir::Value value) {
  using namespace tsllvm::dyn;
  value = unwrapLookupValue(value);
  if (auto intrinsic = value.getDefiningOp<IntrinsicValueOp>())
    return intrinsic.getId() == INTR_Reflect_get;
  auto get = value.getDefiningOp<ObjectGetOp>();
  if (!get)
    return false;
  auto realm = unwrapLookupValue(get.getLeft()).getDefiningOp<RealmGetOp>();
  return realm && realm.getName() == "Reflect" &&
         hasNamedKeyEvidence(get.getRight()) &&
         maySpellLocaleKey(get.getRight(), "get");
}

// Explicit pipelines retain the provider-free fallback for reflective or
// computed calls with an opaque key. Link a provider when the pipeline has
// exposed a definite locale-method name at the lookup.
static PrimitiveLocaleDemand
collectNamedPrimitiveLocaleDemand(mlir::ModuleOp module) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  unsigned needed = 0;
  auto observeLookup = [&](Value receiver, Value key) {
    if (unwrapLookupKey(key).getDefiningOp<StringOp>())
      needed |= localeLookupDemand(receiver, key);
  };
  auto observeReflectGet = [&](ValueRange args) {
    if (args.size() >= 2)
      observeLookup(args[0], args[1]);
  };
  module.walk([&](Operation *op) {
    if (auto get = dyn_cast<ObjectGetOp>(op))
      observeLookup(get.getLeft(), get.getRight());
    else if (auto method = dyn_cast<ArrayMethodOp>(op))
      observeLookup(method.getReceiver(), method.getKey());
    else if (auto invoke = dyn_cast<InvokeOp>(op)) {
      if (invoke.getLabel() == "Reflect.get" ||
          isReflectGetValue(invoke.getCallee()))
        observeReflectGet(invoke.getArgs());
    } else if (auto direct = dyn_cast<IntrinsicCallOp>(op)) {
      if (direct.getId() == INTR_Reflect_get)
        observeReflectGet(direct.getArgs());
    }
    return needed == AllPrimitiveLocaleProviders ? WalkResult::interrupt()
                                                 : WalkResult::advance();
  });
  return {bool(needed & LocaleNumbers), bool(needed & LocaleCollator),
          bool(needed & LocaleUppercase)};
}

struct PrimitiveLocaleObserver {
  void observe(mlir::Operation *op) {
    using namespace mlir;
    using namespace tsllvm::dyn;
    auto reflectGet = [&](ValueRange args) {
      if (args.size() < 2)
        return;
      needed |= localeLookupDemand(args[0], args[1]);
      readsPrototype |= hasNamedKeyEvidence(args[1]) &&
                        maySpellLocaleKey(args[1], "prototype");
    };
    if (isa<IntrinsicValueOp, ObjectGetOp>(op) &&
        isReflectGetValue(op->getResult(0)) &&
        lookupValueHasUse(op->getResult(0), [&](OpOperand &use) {
          if (use.getOperandNumber() != 0)
            return true;
          if (auto invoke = dyn_cast<InvokeOp>(use.getOwner())) {
            reflectGet(invoke.getArgs());
            return false;
          }
          if (auto call = dyn_cast<CallOp>(use.getOwner())) {
            reflectGet(call.getArgs());
            return false;
          }
          return true;
        }))
      needed |= AllPrimitiveLocaleProviders;
    if (isa<RealmGetOp, IntrinsicValueOp, ObjectGetOp>(op)) {
      unsigned exposed = primitiveLocaleConstructor(op->getResult(0));
      if (exposed && primitiveLocaleConstructorEscapes(op->getResult(0)))
        escaped |= exposed;
    }
    if (auto get = dyn_cast<ObjectGetOp>(op)) {
      unsigned exposed = primitiveLocalePrototype(get.getResult());
      if (exposed && primitiveLocalePrototypeEscapes(get.getResult()))
        needed |= exposed;
      Value receiver = get.getLeft();
      Value key = get.getRight();
      readsPrototype |=
          hasNamedKeyEvidence(key) && maySpellLocaleKey(key, "prototype");
      if (isRealmGlobalValue(receiver) && hasNamedKeyEvidence(key)) {
        if (maySpellLocaleKey(key, "String"))
          needed |= LocaleCollator | LocaleUppercase;
        if (maySpellLocaleKey(key, "Number") ||
            maySpellLocaleKey(key, "BigInt"))
          needed |= LocaleNumbers;
      } else if (!unwrapLookupKey(key).getDefiningOp<StringOp>()) {
        needed |= localeLookupDemand(receiver, key);
      }
    } else if (auto invoke = dyn_cast<InvokeOp>(op)) {
      if (invoke.getLabel() == "Reflect.get")
        reflectGet(invoke.getArgs());
    } else if (auto direct = dyn_cast<IntrinsicCallOp>(op)) {
      if (direct.getId() == INTR_Reflect_get)
        reflectGet(direct.getArgs());
    } else if (auto text = dyn_cast<StringOp>(op)) {
      // Retain literal keys that can become available to other lookup paths.
      unsigned method = primitiveLocaleMethod(text.getValue());
      if (method &&
          llvm::any_of(text.getResult().getUses(), [](OpOperand &use) {
            return !isLocalPrintedPropertyName(use);
          }))
        needed |= method;
    }
  }

  bool complete() const { return mask() == AllPrimitiveLocaleProviders; }

  PrimitiveLocaleDemand demand() const {
    unsigned providers = mask();
    return {bool(providers & LocaleNumbers), bool(providers & LocaleCollator),
            bool(providers & LocaleUppercase)};
  }

private:
  unsigned mask() const { return needed | (readsPrototype ? escaped : 0); }

  unsigned needed = 0, escaped = 0;
  bool readsPrototype = false;
};

static bool installPrimitiveLocaleProviders(llvm::Module &program, bool numbers,
                                            bool strings, bool caseMapping) {
  if (!numbers && !strings && !caseMapping)
    return true;
  auto *entry = program.getFunction("tsjs_main");
  if (!entry || entry->isDeclaration())
    return false;
  auto &context = program.getContext();
  auto *ptr = llvm::PointerType::getUnqual(context);
  auto *i32 = llvm::Type::getInt32Ty(context);
  auto *i64 = llvm::Type::getInt64Ty(context);
  auto declare = [&](llvm::StringRef name, llvm::Type *result,
                     llvm::ArrayRef<llvm::Type *> parameters) {
    return program.getOrInsertFunction(
        name, llvm::FunctionType::get(result, parameters, false));
  };
  auto canonicalize =
      declare("tsllvm_icu_locale_canonicalize", i32, {ptr, i32, ptr});
  llvm::IRBuilder<> builder(&*entry->getEntryBlock().getFirstInsertionPt());
  if (numbers) {
    auto resolve = declare("tsllvm_icu_configure_number_locale", ptr,
                           {ptr, i64, ptr, ptr});
    auto digits = declare("tsllvm_icu_currency_digits", i32, {ptr});
    auto *f64 = llvm::Type::getDoubleTy(context);
    auto format = declare("tsllvm_icu_number_at_locale", ptr,
                          {ptr, ptr, f64, ptr, i32, ptr});
    auto install =
        declare("tsllvm_rt_intl_install_number_locale_provider",
                llvm::Type::getVoidTy(context), {ptr, ptr, ptr, ptr});
    builder.CreateCall(install, {canonicalize.getCallee(), resolve.getCallee(),
                                 digits.getCallee(), format.getCallee()});
  }
  if (strings) {
    auto resolve = declare("tsllvm_icu_resolve_collator_options", ptr,
                           {ptr, i64, i32, ptr, ptr});
    auto compare = declare("tsllvm_icu_collator_at_locale", i32,
                           {ptr, ptr, i32, ptr, i32});
    auto install = declare("tsllvm_rt_intl_install_collator_locale_provider",
                           llvm::Type::getVoidTy(context), {ptr, ptr, ptr});
    builder.CreateCall(install, {canonicalize.getCallee(), resolve.getCallee(),
                                 compare.getCallee()});
  }
  if (caseMapping) {
    auto convert = declare("tsllvm_icu_locale_case", ptr, {ptr, ptr, i32, ptr});
    auto install = declare("tsllvm_rt_intl_install_case_locale_provider",
                           llvm::Type::getVoidTy(context), {ptr, ptr});
    builder.CreateCall(install,
                       {canonicalize.getCallee(), convert.getCallee()});
  }
  return true;
}
