#ifndef TSLLVM_BACKEND_OPTIONS_H
#define TSLLVM_BACKEND_OPTIONS_H

#include <stddef.h>
#include <stdint.h>

// BackendAbi.def is the single source for these and their Rust mirror.
typedef uint32_t TsllvmAbi_u32;
typedef size_t TsllvmAbi_usize;
typedef const char *TsllvmAbi_str;
typedef const char *const *TsllvmAbi_strs;

typedef struct TsllvmCompileOptionsV1 {
#define COMPILE_OPTION(type, field) TsllvmAbi_##type field;
#include "BackendAbi.def"
} TsllvmCompileOptionsV1;

enum TsllvmCompileFlags {
#define COMPILE_FLAG(name, bit) Tsllvm##name = 1U << bit,
#include "BackendAbi.def"
};

enum TsllvmLinkRequirements {
#define LINK_REQUIREMENT(name, bit) TsllvmLink_##name = 1U << bit,
#include "BackendAbi.def"
};

typedef struct TsllvmPhaseTimings {
#define PHASE_TIMING(name) uint64_t name;
#include "BackendAbi.def"
} TsllvmPhaseTimings;

#ifdef __cplusplus
extern "C" {
#endif

int tsllvm_compile(const char *mlirText, size_t mlirLen,
                   const char *runtimeBitcode, size_t runtimeLen,
                   const char *simdutfBitcode, size_t simdutfLen,
                   const char *decimalBitcode, size_t decimalLen,
                   const char *temporalBitcode, size_t temporalLen,
                   const TsllvmCompileOptionsV1 *options,
                   TsllvmPhaseTimings *timings, uint32_t *requirements,
                   char **error);
int tsllvm_link_runtime(const char *const *units, size_t unitCount,
                        const char *output, char **error);
void tsllvm_free(char *error);

#ifdef __cplusplus
}
#endif

#endif
