#ifndef TSLLVM_BACKEND_OPTIONS_H
#define TSLLVM_BACKEND_OPTIONS_H

#include <stddef.h>
#include <stdint.h>

// Match CompileOptionsV1 in src/lib.rs. A null output path skips that artifact.
typedef struct TsllvmCompileOptionsV1 {
  uint32_t version;
  uint32_t flags;
  uint32_t optLevel;
  const char *pipeline;
  const char *target;
  const char *cpu;
  const char *features;
  const char *relocationModel;
  const char *codeModel;
  const char *const *arguments;
  size_t argumentCount;
  const char *loweredMLIR;
  const char *llvmIR;
  const char *bitcode;
  const char *assembly;
  const char *object;
} TsllvmCompileOptionsV1;

enum TsllvmCompileFlags {
  TsllvmVerbose = 1,
  TsllvmPrintPasses = 2,
  TsllvmTimePasses = 4,
  TsllvmSections = 8,
  TsllvmJscEncoding = 16,
  TsllvmFlushNativeStdio = 32,
  TsllvmKeepBuiltins = 64,
  TsllvmSeparateRuntime = 128,
  TsllvmDisableStableOwnData = 256,
  TsllvmLibrary = 512,
  TsllvmDebugLineTables = 1024,
  TsllvmDebugFull = 2048,
  TsllvmHotColdSplitting = 4096,
};

enum TsllvmLinkRequirements {
  TsllvmLinkPrecompiledRuntime = 1U << 30,
  TsllvmLinkRegExpCompiler = 1U << 31,
};

// Match PhaseTimings in src/lib.rs. All fields are in nanoseconds.
typedef struct TsllvmPhaseTimings {
  uint64_t mlirParse;
  uint64_t mlirPasses;
  uint64_t runtimeLoad;
  uint64_t llvmTranslate;
  uint64_t runtimeLink;
  uint64_t llvmOpt;
  uint64_t codegen;
} TsllvmPhaseTimings;

#ifdef __cplusplus
extern "C" {
#endif

int tsllvm_compile(const char *mlirText, size_t mlirLen,
                   const char *runtimeBitcode, size_t runtimeLen,
                   const char *simdutfBitcode, size_t simdutfLen,
                   const char *decimalBitcode, size_t decimalLen,
                   const TsllvmCompileOptionsV1 *options,
                   TsllvmPhaseTimings *timings, uint32_t *requirements,
                   char **error);
void tsllvm_free(char *error);

#ifdef __cplusplus
}
#endif

#endif
