// Check the intrinsic entry points before linking. LLVM can preserve an
// unresolved external or link calls whose types differ from the definitions.
static std::string verifyIntrinsicABI(const llvm::Module &runtime,
                                      const llvm::Module &program) {
  auto &ctx = runtime.getContext();
  auto *i32 = llvm::Type::getInt32Ty(ctx);
  auto *i64 = llvm::Type::getInt64Ty(ctx);
  auto *ptr = llvm::PointerType::getUnqual(ctx);
  struct Entry {
    llvm::StringRef name;
    llvm::Type *result;
    llvm::SmallVector<llvm::Type *, 3> parameters;
  };
  const Entry entries[] = {
      {"tsllvm_rt_intrinsic_value", i64, {i64}},
      {"tsllvm_rt_intrinsic_pristine", i32, {i64}},
      {"tsllvm_rt_realm_get", i64, {ptr, i64, i64}},
      {"tsllvm_rt_realm_global", i64, {}},
      {"tsllvm_rt_sloppy_receiver", i64, {i64}},
      {"tsllvm_rt_import_builtin", i64, {ptr, i64}},
#define BUILTIN_ENTRY(id, symbol, call) {#symbol, i64, {ptr, i64}},
#define MATH_ENTRY(id, symbol, scalar) {#symbol, i64, {ptr, i64}},
#define BUILTIN_MODULE(name, load, mode)                         \
  {"tsllvm_rt_builtin_" #name, i64, {i64}},
#include "tsllvm_intrinsic_entries.def"
#undef BUILTIN_MODULE
#undef MATH_ENTRY
#undef BUILTIN_ENTRY
  };
  for (const Entry &entry : entries) {
    auto *expected =
        llvm::FunctionType::get(entry.result, entry.parameters, false);
    const auto *definition = runtime.getFunction(entry.name);
    if (!definition || definition->isDeclaration() ||
        !definition->hasExternalLinkage())
      return "missing runtime intrinsic ABI symbol: " + entry.name.str();
    if (definition->getFunctionType() != expected ||
        definition->getCallingConv() != llvm::CallingConv::C)
      return "incompatible runtime intrinsic ABI symbol: " + entry.name.str();
    if (const auto *symbol = program.getNamedValue(entry.name)) {
      const auto *declaration = llvm::dyn_cast<llvm::Function>(symbol);
      if (!declaration || !declaration->isDeclaration() ||
          declaration->getFunctionType() != expected ||
          declaration->getCallingConv() != llvm::CallingConv::C)
        return "incompatible lowered intrinsic ABI symbol: " + entry.name.str();
    }
  }
  return {};
}
