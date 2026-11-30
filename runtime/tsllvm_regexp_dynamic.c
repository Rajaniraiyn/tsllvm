// Included by tsllvm_regexp_protocol.inc. Pattern input is already coerced
// and the flags are validated by RegExpInitialize.
#include <stdatomic.h>

static _Atomic(tsllvm_regexp_compiler *) rx_compiler;

void tsllvm_rt_regexp_require(tsllvm_regexp_compiler *compiler) {
  atomic_store_explicit(&rx_compiler, compiler, memory_order_relaxed);
}

static tsllvm_regexp_compiler *rx_get_compiler(void) {
  return atomic_load_explicit(&rx_compiler, memory_order_relaxed);
}

static tsv rx_compile(tsllvm_regexp_compiler *compiler, tsstr *pattern,
                      uint8_t flags, tsv prototype) {
  static const uintptr_t helpers[] = {
#define RX_HELPER(name) (uintptr_t)tsllvm_rt_regexp_##name
      TSLLVM_REGEXP_HELPERS(RX_HELPER)
#undef RX_HELPER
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
