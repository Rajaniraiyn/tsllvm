// Included by Backend.cpp. Literal-only folding paths carry their providers
// directly. Ordinary method values need the reusable provider.
struct PrimitiveLocaleDemand {
  bool numbers = false;
  bool collator = false;
  bool uppercase = false;
};

class PrimitiveLocaleReachabilityPass
    : public mlir::PassWrapper<PrimitiveLocaleReachabilityPass,
                               mlir::OperationPass<mlir::ModuleOp>> {
public:
  MLIR_DEFINE_EXPLICIT_INTERNAL_INLINE_TYPE_ID(PrimitiveLocaleReachabilityPass)
  explicit PrimitiveLocaleReachabilityPass(PrimitiveLocaleDemand &demand)
      : demand(&demand) {}

  void runOnOperation() override {
    getOperation().walk([&](tsllvm::dyn::StringOp text) {
      auto name = text.getValue();
      demand->numbers |= name == "toLocaleString";
      demand->collator |= name == "localeCompare";
      demand->uppercase |= name == "toLocaleUpperCase";
      return demand->numbers && demand->collator && demand->uppercase
                 ? mlir::WalkResult::interrupt()
                 : mlir::WalkResult::advance();
    });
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
