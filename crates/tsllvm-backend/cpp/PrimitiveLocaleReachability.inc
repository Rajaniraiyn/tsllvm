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

static unsigned primitiveLocaleMethod(llvm::StringRef name) {
  return llvm::StringSwitch<unsigned>(name)
      .Case("toLocaleString", LocaleNumbers)
      .Case("localeCompare", LocaleCollator)
      .Case("toLocaleUpperCase", LocaleUppercase)
      .Default(0);
}

static unsigned primitiveLocalePrototype(mlir::Value value) {
  using namespace tsllvm::dyn;
  auto get = unwrapLookupValue(value).getDefiningOp<ObjectGetOp>();
  if (!get)
    return 0;
  auto key = unwrapLookupKey(get.getRight()).getDefiningOp<StringOp>();
  if (!key || key.getValue() != "prototype")
    return 0;
  int owner = -1;
  value = unwrapLookupValue(get.getLeft());
  if (auto realm = value.getDefiningOp<RealmGetOp>())
    owner = realmBindingByName(realm.getName());
  else if (auto intrinsic = value.getDefiningOp<IntrinsicValueOp>())
    owner = realmBindingForIntrinsic(intrinsic.getId());
  if (owner == TSLLVM_REALM_String)
    return LocaleCollator | LocaleUppercase;
  if (owner == TSLLVM_REALM_Number || owner == TSLLVM_REALM_BigInt)
    return LocaleNumbers;
  return 0;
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
  llvm::SmallVector<Value> pending{value};
  while (!pending.empty()) {
    for (OpOperand &use : pending.pop_back_val().getUses()) {
      auto *user = use.getOwner();
      if (isa<CheckInitOp, TypeHintOp>(user))
        pending.push_back(user->getResult(0));
      else if (!isa<IsExceptionOp>(user) &&
               !(isa<ObjectGetOp, ObjectDeleteOp>(user) &&
                 use.getOperandNumber() == 0))
        return true;
    }
  }
  return false;
}

class PrimitiveLocaleReachabilityPass
    : public mlir::PassWrapper<PrimitiveLocaleReachabilityPass,
                               mlir::OperationPass<mlir::ModuleOp>> {
public:
  MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(PrimitiveLocaleReachabilityPass)
  explicit PrimitiveLocaleReachabilityPass(PrimitiveLocaleDemand &demand)
      : demand(&demand) {}

  void runOnOperation() override {
    using namespace mlir;
    using namespace tsllvm::dyn;
    unsigned needed = 0;
    getOperation().walk([&](Operation *op) {
      if (auto get = dyn_cast<ObjectGetOp>(op)) {
        unsigned exposed = primitiveLocalePrototype(get.getResult());
        if (exposed && primitiveLocalePrototypeEscapes(get.getResult()))
          needed |= exposed;
        unsigned receiver = primitiveLocalePrototype(get.getLeft());
        if (receiver) {
          Value key = unwrapLookupKey(get.getRight());
          if (auto text = key.getDefiningOp<StringOp>())
            needed |= receiver & primitiveLocaleMethod(text.getValue());
          else if (!key.getDefiningOp<NumberOp>())
            needed |= receiver;
        }
      } else if (auto text = dyn_cast<StringOp>(op)) {
        // Retain the conservative literal rule for other lookup paths.
        // Names on a local printed record never become lookup keys.
        unsigned method = primitiveLocaleMethod(text.getValue());
        if (method &&
            llvm::any_of(text.getResult().getUses(), [](OpOperand &use) {
              return !isLocalPrintedPropertyName(use);
            }))
          needed |= method;
      }
      return needed == AllPrimitiveLocaleProviders ? WalkResult::interrupt()
                                                   : WalkResult::advance();
    });
    *demand = {bool(needed & LocaleNumbers), bool(needed & LocaleCollator),
               bool(needed & LocaleUppercase)};
    markAllAnalysesPreserved();
  }

private:
  PrimitiveLocaleDemand *demand;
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
