// In-process code generation: dyn MLIR text -> native object file.
//
// parse -> mem2reg/canonicalize/cse -> dyn-to-llvm -> LLVM IR -> link the
// runtime bitcode -> internalize (only `main` exported) -> O<n> pipeline ->
// object. The program and runtime are optimized as one module, so runtime fast
// paths inline into generated code.

#include "tsllvm/Conversion/Passes.h"
#include "tsllvm/Dialect/Dyn/DynDialect.h"

#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/ControlFlow/IR/ControlFlow.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/LLVMIR/LLVMDialect.h"
#include "mlir/IR/Diagnostics.h"
#include "mlir/IR/MLIRContext.h"
#include "mlir/Parser/Parser.h"
#include "mlir/Pass/PassManager.h"
#include "mlir/Target/LLVMIR/Dialect/Builtin/BuiltinToLLVMIRTranslation.h"
#include "mlir/Target/LLVMIR/Dialect/LLVMIR/LLVMToLLVMIRTranslation.h"
#include "mlir/Target/LLVMIR/Export.h"
#include "mlir/Transforms/Passes.h"

#include "llvm/Bitcode/BitcodeReader.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/LegacyPassManager.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Verifier.h"
#include "llvm/Linker/Linker.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Target/TargetMachine.h"
#include "llvm/Target/TargetOptions.h"
#include "llvm/Transforms/IPO/Internalize.h"

#include <cstdlib>
#include <cstring>
#include <string>

namespace {

char *dup(const std::string &s) {
  char *p = static_cast<char *>(std::malloc(s.size() + 1));
  std::memcpy(p, s.c_str(), s.size() + 1);
  return p;
}

int fail(char **error, const std::string &msg) {
  if (error)
    *error = dup(msg);
  return 1;
}

} // namespace

extern "C" void tsllvm_free(char *p) { std::free(p); }

/// Returns 0 on success. On failure returns nonzero and sets *error to a
/// malloc'd message (free with tsllvm_free).
extern "C" int tsllvm_compile(const char *mlirText, size_t mlirLen,
                              const char *runtimeBitcode, size_t runtimeLen,
                              int optLevel, int useJscEncoding,
                              const char *outObject, const char *dumpLLVM,
                              char **error) {
  std::string diags;
  llvm::raw_string_ostream diagStream(diags);

  mlir::DialectRegistry registry;
  registry.insert<tsllvm::dyn::DynDialect, mlir::arith::ArithDialect,
                  mlir::cf::ControlFlowDialect, mlir::func::FuncDialect,
                  mlir::LLVM::LLVMDialect>();
  mlir::registerBuiltinDialectTranslation(registry);
  mlir::registerLLVMDialectTranslation(registry);
  mlir::MLIRContext ctx(registry);
  ctx.loadAllAvailableDialects();
  mlir::ScopedDiagnosticHandler handler(&ctx, [&](mlir::Diagnostic &d) {
    diagStream << d.getLocation() << ": " << d << "\n";
    return mlir::success();
  });

  mlir::OwningOpRef<mlir::ModuleOp> module =
      mlir::parseSourceString<mlir::ModuleOp>(
          llvm::StringRef(mlirText, mlirLen), &ctx, "program.mlir");
  if (!module)
    return fail(error, "invalid MLIR from the front end:\n" + diags);

  mlir::PassManager pm(&ctx);
  pm.addPass(mlir::createMem2Reg());
  pm.addPass(mlir::createCanonicalizerPass());
  pm.addPass(mlir::createCSEPass());
  pm.addPass(tsllvm::createDynToLLVM(useJscEncoding != 0));
  if (mlir::failed(pm.run(*module)))
    return fail(error, "lowering failed:\n" + diags);

  llvm::LLVMContext llctx;
  std::unique_ptr<llvm::Module> program =
      mlir::translateModuleToLLVMIR(*module, llctx, "program");
  if (!program)
    return fail(error, "translation to LLVM IR failed:\n" + diags);

  auto buffer = llvm::MemoryBuffer::getMemBuffer(
      llvm::StringRef(runtimeBitcode, runtimeLen), "tsllvm_rt.bc",
      /*RequiresNullTerminator=*/false);
  auto runtime = llvm::parseBitcodeFile(buffer->getMemBufferRef(), llctx);
  if (!runtime)
    return fail(error,
                "bad runtime bitcode: " + llvm::toString(runtime.takeError()));
  std::unique_ptr<llvm::Module> mod = std::move(*runtime);
  program->setTargetTriple(mod->getTargetTriple());
  program->setDataLayout(mod->getDataLayout());
  if (llvm::Linker::linkModules(*mod, std::move(program)))
    return fail(error, "linking the runtime failed");
  llvm::internalizeModule(
      *mod, [](const llvm::GlobalValue &gv) { return gv.getName() == "main"; });

  std::string verify;
  llvm::raw_string_ostream verifyStream(verify);
  if (llvm::verifyModule(*mod, &verifyStream))
    return fail(error, "invalid LLVM IR:\n" + verify);

  llvm::InitializeNativeTarget();
  llvm::InitializeNativeTargetAsmPrinter();
  const llvm::Triple &triple = mod->getTargetTriple();
  std::string lookupError;
  const llvm::Target *target =
      llvm::TargetRegistry::lookupTarget(triple, lookupError);
  if (!target)
    return fail(error,
                "no LLVM target for " + triple.str() + ": " + lookupError);
  llvm::TargetOptions options;
  std::unique_ptr<llvm::TargetMachine> tm(target->createTargetMachine(
      triple, "generic", "", options, llvm::Reloc::PIC_));
  mod->setDataLayout(tm->createDataLayout());

  llvm::LoopAnalysisManager lam;
  llvm::FunctionAnalysisManager fam;
  llvm::CGSCCAnalysisManager cgam;
  llvm::ModuleAnalysisManager mam;
  llvm::PassBuilder pb(tm.get());
  pb.registerModuleAnalyses(mam);
  pb.registerCGSCCAnalyses(cgam);
  pb.registerFunctionAnalyses(fam);
  pb.registerLoopAnalyses(lam);
  pb.crossRegisterProxies(lam, fam, cgam, mam);
  llvm::OptimizationLevel level = optLevel <= 0   ? llvm::OptimizationLevel::O0
                                  : optLevel == 1 ? llvm::OptimizationLevel::O1
                                  : optLevel == 2 ? llvm::OptimizationLevel::O2
                                                  : llvm::OptimizationLevel::O3;
  llvm::ModulePassManager mpm = optLevel <= 0
                                    ? pb.buildO0DefaultPipeline(level)
                                    : pb.buildPerModuleDefaultPipeline(level);
  mpm.run(*mod, mam);

  if (dumpLLVM) {
    std::error_code ec;
    llvm::raw_fd_ostream ll(dumpLLVM, ec, llvm::sys::fs::OF_Text);
    if (!ec)
      mod->print(ll, nullptr);
  }

  std::error_code ec;
  llvm::raw_fd_ostream obj(outObject, ec, llvm::sys::fs::OF_None);
  if (ec)
    return fail(error, std::string(outObject) + ": " + ec.message());
  llvm::legacy::PassManager codegen;
  if (tm->addPassesToEmitFile(codegen, obj, nullptr,
                              llvm::CodeGenFileType::ObjectFile))
    return fail(error, "target cannot emit object files");
  codegen.run(*mod);
  obj.flush();
  return 0;
}
