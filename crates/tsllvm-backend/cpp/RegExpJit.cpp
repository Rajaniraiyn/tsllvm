#include "tsllvm/Conversion/Passes.h"
#include "tsllvm/Dialect/Dyn/DynDialect.h"
#include "tsllvm_regexp_jit.h"

#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/ControlFlow/IR/ControlFlow.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/IR/Diagnostics.h"
#include "mlir/Parser/Parser.h"
#include "mlir/Pass/PassManager.h"
#include "mlir/Target/LLVMIR/Dialect/Builtin/BuiltinToLLVMIRTranslation.h"
#include "mlir/Target/LLVMIR/Dialect/LLVMIR/LLVMToLLVMIRTranslation.h"
#include "mlir/Target/LLVMIR/Export.h"

#include "llvm/ExecutionEngine/Orc/LLJIT.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Verifier.h"
#include "llvm/Support/TargetSelect.h"

#include <cstdlib>
#include <cstring>
#include <mutex>

namespace {

using namespace llvm;
using namespace llvm::orc;

constexpr StringLiteral helperNames[] = {
#define REGEXP_STEP(name) "tsllvm_rt_regexp_" #name,
#define REGEXP_CHARACTER REGEXP_STEP
#include "tsllvm_regexp_helpers.def"
#undef REGEXP_CHARACTER
#undef REGEXP_STEP
};

Expected<std::unique_ptr<LLJIT>> createJit(ArrayRef<uintptr_t> helpers) {
  if (InitializeNativeTarget() || InitializeNativeTargetAsmPrinter())
    return createStringError("cannot initialize native RegExp target");

  auto jit = LLJITBuilder()
                 .setLinkProcessSymbolsByDefault(false)
                 .setPlatformSetUp(setUpInactivePlatform)
                 .create();
  if (!jit)
    return jit.takeError();

  SymbolMap symbols;
  for (auto [name, address] : zip_equal(helperNames, helpers))
    symbols[(*jit)->mangleAndIntern(name)] =
        ExecutorSymbolDef(ExecutorAddr(address),
                          JITSymbolFlags::Exported | JITSymbolFlags::Callable);
  if (auto err =
          (*jit)->getMainJITDylib().define(absoluteSymbols(std::move(symbols))))
    return std::move(err);
  return jit;
}

Expected<ExecutorAddr> compileMatcher(LLJIT &jit, StringRef text,
                                      StringRef name) {
  mlir::DialectRegistry registry;
  registry.insert<tsllvm::dyn::DynDialect, mlir::arith::ArithDialect,
                  mlir::cf::ControlFlowDialect, mlir::func::FuncDialect,
                  mlir::LLVM::LLVMDialect>();
  mlir::registerBuiltinDialectTranslation(registry);
  mlir::registerLLVMDialectTranslation(registry);
  mlir::MLIRContext ctx(registry, mlir::MLIRContext::Threading::DISABLED);
  std::string diagnostics;
  raw_string_ostream stream(diagnostics);
  mlir::ScopedDiagnosticHandler handler(&ctx, [&](mlir::Diagnostic &d) {
    stream << d << '\n';
    return mlir::success();
  });
  auto module = mlir::parseSourceString<mlir::ModuleOp>(text, &ctx);
  if (!module)
    return createStringError("cannot parse generated RegExp MLIR: %s",
                             diagnostics.c_str());
  mlir::PassManager pm(&ctx);
  pm.addPass(tsllvm::createDynToLLVM(false, false));
  if (mlir::failed(pm.run(*module)))
    return createStringError("cannot lower generated RegExp MLIR: %s",
                             diagnostics.c_str());

  auto llvmContext = std::make_unique<LLVMContext>();
  auto ir = mlir::translateModuleToLLVMIR(*module, *llvmContext, name);
  if (!ir)
    return createStringError("cannot translate generated RegExp MLIR: %s",
                             diagnostics.c_str());
  ir->setTargetTriple(jit.getTargetTriple());
  ir->setDataLayout(jit.getDataLayout());
  auto *matcher = ir->getFunction(name);
  if (!matcher)
    return createStringError("generated RegExp matcher is missing");
  matcher->setLinkage(GlobalValue::ExternalLinkage);
  matcher->setVisibility(GlobalValue::DefaultVisibility);
  if (verifyModule(*ir, &stream))
    return createStringError("invalid RegExp LLVM IR: %s", diagnostics.c_str());

  auto tracker = jit.getMainJITDylib().createResourceTracker();
  if (auto err = jit.addIRModule(
          tracker, ThreadSafeModule(std::move(ir), std::move(llvmContext))))
    return joinErrors(std::move(err), tracker->remove());
  auto address = jit.lookup(name);
  if (!address)
    return joinErrors(address.takeError(), tracker->remove());
  return address;
}

Expected<ExecutorAddr> materialize(StringRef text, StringRef name,
                                   ArrayRef<uintptr_t> helpers) {
  // Generated executables use one ABI and one runtime helper table.
  static std::mutex mutex;
  static std::unique_ptr<LLJIT> compiler;
  std::lock_guard lock(mutex);
  if (helpers.size() != std::size(helperNames))
    return createStringError("incompatible RegExp matcher helper table");
  if (!compiler) {
    auto jit = createJit(helpers);
    if (!jit)
      return jit.takeError();
    compiler = std::move(*jit);
  }
  return compileMatcher(*compiler, text, name);
}

} // namespace

extern "C" uintptr_t
tsllvm_jit_regexp_matcher(const char *text, size_t length, const char *name,
                          size_t nameLength, const uintptr_t *helpers,
                          size_t helperCount, char **error) {
  auto result =
      materialize(StringRef(text, length), StringRef(name, nameLength),
                  ArrayRef(helpers, helperCount));
  if (result)
    return result->getValue();
  std::string message = toString(result.takeError());
  *error = static_cast<char *>(std::malloc(message.size() + 1));
  if (*error)
    std::memcpy(*error, message.c_str(), message.size() + 1);
  return 0;
}
