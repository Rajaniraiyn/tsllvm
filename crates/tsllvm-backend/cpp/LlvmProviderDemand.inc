// Provider selection and entry wiring on translated LLVM IR.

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

// The provider entry points are external LLVM functions addressed by native
// Intl lowering. Query the final uses after internalization and dead-code
// elimination so disconnected code does not select a service data package.
static unsigned programIntlRequirements(const llvm::Module &module) {
  static constexpr struct {
    const char *symbol;
    unsigned requirement;
  } providers[] = {
#define ICU_ENTRY(symbol, requirement) {#symbol, TsllvmLink_##requirement},
#include "BackendAbi.def"
  };
  unsigned requirements = 0;
  for (const auto &provider : providers)
    if (const auto *entry = module.getFunction(provider.symbol);
        entry && !entry->use_empty())
      requirements |= provider.requirement;
  return requirements;
}
