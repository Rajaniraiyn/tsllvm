// Included by tsllvm_regexp_protocol.inc. Pattern input is already coerced
// and the flags are validated by RegExpInitialize.
#include <stdatomic.h>
#if defined(__linux__)
#include <dlfcn.h>
// Standalone static links can still run all precompiled matchers.
#pragma weak dlopen
#pragma weak dlsym
#pragma weak dlclose
#endif

static _Atomic(tsllvm_regexp_compiler *) rx_compiler;

void tsllvm_rt_regexp_require(tsllvm_regexp_compiler *compiler) {
  atomic_store_explicit(&rx_compiler, compiler, memory_order_relaxed);
}

static tsllvm_regexp_compiler *rx_get_compiler(void) {
  tsllvm_regexp_compiler *compiler =
      atomic_load_explicit(&rx_compiler, memory_order_relaxed);
#if defined(__linux__)
  if (!compiler && dlopen && dlsym && dlclose) {
    void *library = dlopen("libtsllvm.so", RTLD_NOW | RTLD_LOCAL);
    if (!library)
      return NULL;
    tsllvm_regexp_compiler *entry =
        (tsllvm_regexp_compiler *)dlsym(library, "tsllvm_regexp_compile_v1");
    if (entry && atomic_compare_exchange_strong_explicit(
                     &rx_compiler, &compiler, entry, memory_order_relaxed,
                     memory_order_relaxed))
      return entry;
    dlclose(library);
  }
#endif
  return compiler;
}

static tsv rx_compile(tsstr *pattern, uint8_t flags, tsv prototype,
                      const char *unavailable) {
  tsllvm_regexp_compiler *compiler = rx_get_compiler();
  if (!compiler) {
    type_error(unavailable);
    return TSV_EXCEPTION;
  }
  static const uintptr_t helpers[] = {
#define REGEXP_STEP(name) (uintptr_t)tsllvm_rt_regexp_##name,
#define REGEXP_CHARACTER REGEXP_STEP
#include "tsllvm_regexp_helpers.def"
#undef REGEXP_CHARACTER
#undef REGEXP_STEP
  };
  tsllvm_regexp_jit_result result = {0};
  int status = compiler(pattern->units, pattern->len, flags, helpers,
                        sizeof helpers / sizeof *helpers, &result);
  if (status == TSLLVM_REGEXP_JIT_OK)
    return rx_new((rx_matcher)result.matcher, pattern, flags, result.registers,
                  result.captures, result.states, result.names, prototype);
  const char *kind =
      status == TSLLVM_REGEXP_JIT_SYNTAX ? "SyntaxError" : "Error";
  tsllvm_rt_throw_error(kind, strlen(kind), (const char *)result.error,
                        result.error_len);
  return TSV_EXCEPTION;
}
