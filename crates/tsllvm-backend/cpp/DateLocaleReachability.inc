// Included by Backend.cpp after ProgramReachability.inc.
static bool programMayObserveDateLocaleMethods(mlir::ModuleOp module) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  auto observesKey = [](Value key) {
    while (auto conversion = key.getDefiningOp<PropertyKeyOp>())
      key = conversion.getValue();
    if (auto literal = key.getDefiningOp<StringOp>()) {
      llvm::StringRef name = literal.getValue();
      return name == "toLocaleString" || name == "toLocaleDateString" ||
             name == "toLocaleTimeString";
    }
    return !key.getDefiningOp<NumberOp>();
  };
  bool observesDate = false;
  bool observesLocaleMethod = false;
  module.walk([&](Operation *op) {
    if (auto literal = dyn_cast<StringOp>(op)) {
      auto name = literal.getValue();
      observesDate |= name == "Date" || name == "toLocaleDateString" ||
                      name == "toLocaleTimeString";
      observesLocaleMethod |= name == "toLocaleString" ||
                              name == "toLocaleDateString" ||
                              name == "toLocaleTimeString";
    } else if (auto get = dyn_cast<ObjectGetOp>(op)) {
      observesLocaleMethod |= observesKey(get.getRight());
    } else if (auto get = dyn_cast<RealmGetOp>(op)) {
      observesDate |= get.getName() == "Date";
    } else if (auto call = dyn_cast<IntrinsicCallOp>(op)) {
      observesDate |=
          realmBindingForIntrinsic(call.getId()) == TSLLVM_REALM_Date;
    } else if (auto value = dyn_cast<IntrinsicValueOp>(op)) {
      observesDate |=
          realmBindingForIntrinsic(value.getId()) == TSLLVM_REALM_Date;
    }
    return observesDate && observesLocaleMethod ? WalkResult::interrupt()
                                                : WalkResult::advance();
  });
  return observesDate && observesLocaleMethod;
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
