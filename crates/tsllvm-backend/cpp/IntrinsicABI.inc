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
      {"tsllvm_rt_intrinsic_call", i64, {i64, ptr, i64}},
      {"tsllvm_rt_intrinsic_value", i64, {i64}},
      {"tsllvm_rt_intrinsic_pristine", i32, {i64}},
      {"tsllvm_rt_realm_get", i64, {ptr, i64, i64}},
      {"tsllvm_rt_realm_global", i64, {}},
      {"tsllvm_rt_sloppy_receiver", i64, {i64}},
      {"tsllvm_rt_install_iterator_helpers", llvm::Type::getVoidTy(ctx), {}},
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#define MATH_METHOD(name, arity, policy, entry, llvm)                          \
  {"tsllvm_rt_math_" #name, i64, {ptr, i64}},
#define BUILTIN_MODULE(name, object, aliases, exports)                         \
  {"tsllvm_rt_" #object, i64, {}},
#include "tsllvm_intrinsics.def"
#undef BUILTIN_MODULE
#undef MATH_METHOD
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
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
