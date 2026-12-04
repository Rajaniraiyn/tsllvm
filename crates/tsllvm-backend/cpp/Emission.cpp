#include "BackendPipeline.h"
#include "mlir/IR/BuiltinOps.h"
#include "llvm/ADT/STLFunctionalExtras.h"
#include "llvm/ADT/ScopeExit.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/Bitcode/BitcodeReader.h"
#include "llvm/Bitcode/BitcodeWriter.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/LegacyPassManager.h"
#include "llvm/IR/Module.h"
#include "llvm/Linker/Linker.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/ToolOutputFile.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Target/TargetMachine.h"
#include "llvm/Transforms/Utils/Cloning.h"
#include <algorithm>
#include <string>

namespace tsllvm::backend {
namespace {

// ToolOutputFile removes incomplete artifacts when writing or emission fails.
std::string
writeArtifact(const char *path,
              llvm::function_ref<std::string(llvm::raw_fd_ostream &)> write) {
  std::error_code ec;
  llvm::ToolOutputFile file(path, ec, llvm::sys::fs::OF_None);
  if (ec)
    return std::string(path) + ": " + ec.message();
  std::string error = write(file.os());
  file.os().close();
  if (auto ec = file.os().error()) {
    file.os().clear_error();
    return std::string(path) + ": " + ec.message();
  }
  if (error.empty())
    file.keep();
  return error;
}

std::string emitNative(llvm::Module &mod, llvm::TargetMachine &tm,
                       const char *path, llvm::CodeGenFileType type) {
  return writeArtifact(path, [&](llvm::raw_fd_ostream &out) -> std::string {
    llvm::legacy::PassManager codegen;
    if (tm.addPassesToEmitFile(codegen, out, nullptr, type))
      return std::string(path) + ": LLVM target cannot emit this file type";
    codegen.run(mod);
    return {};
  });
}

} // namespace

std::string emitLoweredMLIR(mlir::ModuleOp module,
                            const TsllvmCompileOptionsV1 &opts) {
  stage(opts, "emit LLVM dialect MLIR");
  return writeArtifact(opts.loweredMLIR, [&](llvm::raw_fd_ostream &out) {
    module->print(out, mlir::OpPrintingFlags().enableDebugInfo());
    out << '\n';
    return std::string();
  });
}

// Emit program functions first, the first at a cache line; then runtime
// functions that call program code directly, each at a cache line, since
// inlining may have moved program code into them; then the rest of the
// runtime, starting at a cache line. Program code then keeps its cache-line
// offsets when runtime code it does not call changes size. Cold functions of
// either kind still go to the linker's separate unlikely text.
static void placeProgramText(llvm::Module &module) {
  auto &ctx = module.getContext();
  unsigned runtimeKind = ctx.getMDKindID(RuntimeTextMetadata);
  unsigned entryKind = ctx.getMDKindID(ProgramEntryMetadata);
  auto &functions = module.getFunctionList();
  llvm::SmallVector<llvm::Function *> entries;
  llvm::SmallVector<llvm::Function *> runtime;
  for (llvm::Function &fn : module)
    if (fn.getMetadata(entryKind))
      entries.push_back(&fn);
    else if (fn.getMetadata(runtimeKind))
      runtime.push_back(&fn);
  auto placed = [](llvm::Function &fn) {
    return !fn.isDeclaration() && !fn.hasFnAttribute(llvm::Attribute::Cold) &&
           !fn.getSectionPrefix() && !fn.hasSection();
  };
  auto align = [](llvm::Function &fn) {
    fn.setAlignment(std::max(fn.getAlign().valueOrOne(), llvm::Align(64)));
  };
  for (llvm::Function *fn : entries) {
    functions.splice(functions.end(), functions, fn->getIterator());
    if (placed(*fn))
      align(*fn);
  }
  for (llvm::Function *fn : runtime)
    functions.splice(functions.end(), functions, fn->getIterator());
  // The runtime also starts on a line, so its functions keep their offsets
  // when the program's size changes, as between erased and annotated builds.
  for (llvm::Function *fn : runtime)
    if (placed(*fn)) {
      align(*fn);
      break;
    }
  for (llvm::Function &fn : module) {
    if (fn.getMetadata(runtimeKind))
      break;
    if (placed(fn)) {
      align(fn);
      break;
    }
  }
}

std::string emitLLVM(llvm::Module &mod, llvm::TargetMachine &tm,
                     const TsllvmCompileOptionsV1 &opts, PhaseTimer &timer) {
  if (opts.llvmIR) {
    stage(opts, "emit LLVM IR");
    auto msg = writeArtifact(opts.llvmIR, [&](llvm::raw_fd_ostream &out) {
      mod.print(out, nullptr);
      return std::string();
    });
    if (!msg.empty())
      return msg;
  }
  if (opts.bitcode) {
    stage(opts, "emit LLVM bitcode");
    auto msg = writeArtifact(opts.bitcode, [&](llvm::raw_fd_ostream &out) {
      llvm::WriteBitcodeToFile(mod, out);
      return std::string();
    });
    if (!msg.empty())
      return msg;
  }
  // Unrestricted outlining can increase both link size and hot-path latency.
  // On targets that leave it off, restrict -Oz outlining to known cold code.
  llvm::cl::Option *sizeOutliner = nullptr;
  if (opts.optLevel == 5 && (opts.assembly || opts.object) &&
      tm.Options.EnableMachineOutliner &&
      !tm.Options.SupportsDefaultOutlining) {
    auto *flag =
        llvm::cl::getRegisteredOptions().lookup("enable-machine-outliner");
    if (flag && flag->getNumOccurrences() == 0) {
      if (flag->addOccurrence(0, "enable-machine-outliner", "conservative-pgo"))
        return "cannot enable the LLVM machine outliner";
      sizeOutliner = flag;
    }
  }
  llvm::scope_exit restoreOutliner([&] {
    if (sizeOutliner)
      sizeOutliner->reset();
  });
  // Placement changes only the order of machine code, so the IR and bitcode
  // artifacts above keep the optimizer's order.
  if (opts.assembly || opts.object)
    placeProgramText(mod);
  if (opts.assembly) {
    stage(opts, "emit assembly");
    // Native codegen mutates the module. Emit each format from the same IR.
    auto copy = opts.object ? llvm::CloneModule(mod) : nullptr;
    auto msg = emitNative(copy ? *copy : mod, tm, opts.assembly,
                          llvm::CodeGenFileType::AssemblyFile);
    if (!msg.empty())
      return msg;
  }
  if (opts.object) {
    stage(opts, "emit object");
    auto msg =
        emitNative(mod, tm, opts.object, llvm::CodeGenFileType::ObjectFile);
    if (!msg.empty())
      return msg;
  }
  timer.finish();
  return {};
}

} // namespace tsllvm::backend

extern "C" int tsllvm_link_runtime(const char *const *units, size_t unitCount,
                                   const char *output, char **error) {
  using namespace tsllvm::backend;

  if (!unitCount)
    return fail(error, "no runtime bitcode units");

  llvm::LLVMContext context;
  llvm::Module runtime("llvm-link", context);
  llvm::Linker linker(runtime);
  for (size_t index = 0; index < unitCount; ++index) {
    auto buffer = llvm::MemoryBuffer::getFile(units[index]);
    if (!buffer)
      return fail(error, std::string(units[index]) + ": " +
                             buffer.getError().message());
    auto unit = llvm::parseBitcodeFile((*buffer)->getMemBufferRef(), context);
    if (!unit)
      return fail(error, llvm::toString(unit.takeError()));
    if (linker.linkInModule(std::move(*unit)))
      return fail(error,
                  std::string("could not link runtime unit ") + units[index]);
  }
  auto message = writeArtifact(output, [&](llvm::raw_fd_ostream &stream) {
    llvm::WriteBitcodeToFile(runtime, stream,
                             /*ShouldPreserveUseListOrder=*/true);
    return std::string();
  });
  return message.empty() ? 0 : fail(error, message);
}
