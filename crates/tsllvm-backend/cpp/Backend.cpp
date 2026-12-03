// In-process code generation through the C ABI.

#include "BackendPipeline.h"
#include "mlir/IR/MLIRContext.h"
#include "mlir/Pass/PassManager.h"
#include "mlir/Support/Timing.h"
#include "tsllvm/InitAll.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Support/raw_ostream.h"
#include <climits>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tsllvm::backend {

int fail(char **error, llvm::StringRef msg) {
  if (error) {
    *error = static_cast<char *>(std::malloc(msg.size() + 1));
    if (*error) {
      std::memcpy(*error, msg.data(), msg.size());
      (*error)[msg.size()] = '\0';
    }
  }
  return 1;
}

void stage(const TsllvmCompileOptionsV1 &opts, llvm::StringRef message) {
  if (opts.flags & TsllvmVerbose)
    llvm::errs() << "tsllvm: " << message << '\n';
}

namespace {

llvm::StringRef optName(llvm::StringRef arg) {
  return arg.ltrim("-").split('=').first;
}

// LLVM's command-line registry is process-global. Serialize its users and
// reject changed options after the first parse, including after a parse error.
std::string configureBackend(const TsllvmCompileOptionsV1 &opts) {
  static const bool registered = [] {
    llvm::InitializeAllTargetInfos();
    llvm::InitializeAllTargets();
    llvm::InitializeAllTargetMCs();
    llvm::InitializeAllAsmPrinters();
    tsllvm::registerAllPasses();
    mlir::registerMLIRContextCLOptions();
    mlir::registerPassManagerCLOptions();
    mlir::registerDefaultTimingManagerCLOptions();
    return true;
  }();
  (void)registered;

  if (opts.argumentCount >= INT_MAX)
    return "too many backend arguments";
  std::vector<std::string> args;
  args.reserve(opts.argumentCount);
  for (size_t i = 0; i < opts.argumentCount; ++i)
    args.emplace_back(opts.arguments[i]);
  static std::optional<std::vector<std::string>> parsed;
  static bool valid = false;
  if (parsed) {
    if (!valid)
      return "LLVM command-line parsing already failed in this process";
    if (*parsed != args)
      return "LLVM command-line options cannot change within a process";
    return {};
  }
  if (args.empty())
    return {};

  std::vector<const char *> argv{"tsllvm"};
  for (const std::string &arg : args) {
    llvm::StringRef name = optName(arg);
    // Response files can introduce implicit flags. Built-in help and version
    // options call exit() even when ParseCommandLineOptions has an error
    // stream.
    if (llvm::StringRef(arg).starts_with("@") || name == "help" ||
        name == "help-hidden" || name == "help-list" ||
        name == "help-list-hidden" || name == "version")
      return "unsupported backend argument: " + arg;
    argv.push_back(arg.c_str());
  }
  std::string errors;
  llvm::raw_string_ostream err(errors);
  valid = llvm::cl::ParseCommandLineOptions(argv.size(), argv.data(), "", &err);
  parsed = std::move(args);
  return valid ? std::string() : "invalid MLIR/LLVM options:\n" + errors;
}

} // namespace
} // namespace tsllvm::backend

extern "C" void tsllvm_free(char *p) { std::free(p); }

extern "C" int tsllvm_link_runtime(const char *const *units, size_t unitCount,
                                   const char *output, char **error) {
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

// Returns 0 on success. On failure, free *error with tsllvm_free.
extern "C" int tsllvm_compile(const char *mlirText, size_t mlirLen,
                              const char *runtimeBitcode, size_t runtimeLen,
                              const char *simdutfBitcode, size_t simdutfLen,
                              const char *decimalBitcode, size_t decimalLen,
                              const TsllvmCompileOptionsV1 *options,
                              TsllvmPhaseTimings *timings,
                              uint32_t *requirements, char **error) {
  using namespace tsllvm::backend;

  if (!options || options->version != 1 || options->optLevel > 5)
    return fail(error, "invalid backend options version or optimization level");
  const auto &opts = *options;
  static std::mutex mutex;
  std::lock_guard lock(mutex);
  PhaseTimer timer;
  timer.begin(timings ? &timings->mlir_parse : nullptr);
  if (auto msg = configureBackend(opts); !msg.empty())
    return fail(error, msg);

  return compileProgram(llvm::StringRef(mlirText, mlirLen),
                        {{runtimeBitcode, runtimeLen},
                         {simdutfBitcode, simdutfLen},
                         {decimalBitcode, decimalLen}},
                        opts, timer, timings, requirements, error);
}
