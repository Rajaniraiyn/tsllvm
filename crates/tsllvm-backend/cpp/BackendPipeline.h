#ifndef TSLLVM_BACKEND_PIPELINE_H
#define TSLLVM_BACKEND_PIPELINE_H

#include "BackendOptions.h"
#include "tsllvm_link_features.h"
#include "tsllvm_realm_bindings.h"
#include "llvm/ADT/StringRef.h"
#include <array>
#include <chrono>
#include <memory>
#include <string>

namespace llvm {
class LLVMContext;
class Module;
class TargetMachine;
} // namespace llvm

namespace mlir {
class ModuleOp;
}

namespace tsllvm::backend {

struct BitcodeInput {
  const char *data;
  size_t size;
};

struct RuntimeBitcode {
  BitcodeInput runtime;
  BitcodeInput simdutf;
  BitcodeInput decimal;
  BitcodeInput temporal;
};

class PhaseTimer {
  using Clock = std::chrono::steady_clock;
  uint64_t *elapsed = nullptr;
  Clock::time_point start;

public:
  void begin(uint64_t *field) {
    finish();
    elapsed = field;
    if (elapsed)
      start = Clock::now();
  }

  void finish() {
    if (elapsed) {
      *elapsed += std::chrono::duration_cast<std::chrono::nanoseconds>(
                      Clock::now() - start)
                      .count();
      elapsed = nullptr;
    }
  }

  ~PhaseTimer() { finish(); }
};

using RealmBindings = std::array<uint8_t, TSLLVM_REALM_BINDING_COUNT>;

inline RealmBindings keepAllRealmBindings() {
  RealmBindings all;
  all.fill(1);
  return all;
}

struct InitialLinkDemand {
  unsigned features = TSLLVM_LINK_ALL;
  RealmBindings bindings = keepAllRealmBindings();
  bool normalization = true;
  bool dateLocale = false;
};

struct PrimitiveLocaleDemand {
  bool numbers = false;
  bool collator = false;
  bool uppercase = false;
};

int fail(char **error, llvm::StringRef message);
void stage(const TsllvmCompileOptionsV1 &opts, llvm::StringRef message);

int compileProgram(llvm::StringRef mlirText, const RuntimeBitcode &bitcode,
                   const TsllvmCompileOptionsV1 &opts, PhaseTimer &timer,
                   TsllvmPhaseTimings *timings, uint32_t *requirements,
                   char **error);

std::string loadRuntime(const TsllvmCompileOptionsV1 &opts,
                        llvm::StringRef bitcode, bool separateRuntime,
                        llvm::LLVMContext &llctx,
                        std::unique_ptr<llvm::Module> &mod,
                        std::unique_ptr<llvm::TargetMachine> &tm);

int compileLLVM(std::unique_ptr<llvm::Module> program,
                std::unique_ptr<llvm::Module> &mod, llvm::TargetMachine &tm,
                const RuntimeBitcode &bitcode,
                const InitialLinkDemand &initialDemand,
                const PrimitiveLocaleDemand &primitiveLocaleDemand,
                bool regexpRequired, bool separateRuntime,
                const TsllvmCompileOptionsV1 &opts, PhaseTimer &timer,
                TsllvmPhaseTimings *timings, uint32_t *requirements,
                char **error);

std::string emitLoweredMLIR(mlir::ModuleOp module,
                            const TsllvmCompileOptionsV1 &opts);

// Function metadata on runtime and provider code, for code placement.
inline constexpr llvm::StringLiteral RuntimeTextMetadata = "tsllvm.runtime";
// Function metadata on runtime code that calls program code directly, such as
// main. Inlining can move hot program code into these functions.
inline constexpr llvm::StringLiteral ProgramEntryMetadata =
    "tsllvm.program-entry";

std::string emitLLVM(llvm::Module &mod, llvm::TargetMachine &tm,
                     const TsllvmCompileOptionsV1 &opts, PhaseTimer &timer);

} // namespace tsllvm::backend

#endif // TSLLVM_BACKEND_PIPELINE_H
