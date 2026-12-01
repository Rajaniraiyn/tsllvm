// Included by Backend.cpp. The literal-only folding paths carry their
// providers directly. Ordinary method values need the reusable provider.
static bool programMayObserveNumberLocaleMethods(mlir::ModuleOp module) {
  return module
      .walk([](tsllvm::dyn::StringOp text) {
        return text.getValue() == "toLocaleString"
                   ? mlir::WalkResult::interrupt()
                   : mlir::WalkResult::advance();
      })
      .wasInterrupted();
}

static bool installNumberLocaleProvider(llvm::Module &program) {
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
  auto resolve =
      declare("tsllvm_icu_configure_number_locale", ptr, {ptr, i64, ptr, ptr});
  auto digits = declare("tsllvm_icu_currency_digits", i32, {ptr});
  auto format = declare("tsllvm_icu_number_at_locale", ptr,
                        {ptr, ptr, f64, ptr, i32, ptr});
  auto install = declare("tsllvm_rt_intl_install_number_locale_provider",
                         llvm::Type::getVoidTy(context), {ptr, ptr, ptr, ptr});
  llvm::IRBuilder<> builder(&*entry->getEntryBlock().getFirstInsertionPt());
  builder.CreateCall(install, {canonicalize.getCallee(), resolve.getCallee(),
                               digits.getCallee(), format.getCallee()});
  return true;
}
