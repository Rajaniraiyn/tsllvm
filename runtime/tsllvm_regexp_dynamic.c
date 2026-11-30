// Included by tsllvm_regexp_protocol.inc after pattern coercion.
#include "tsllvm_regexp_native.c"

static tsv rx_compile(tsstr *pattern, uint8_t flags, tsv prototype) {
#if TSLLVM_REGEXP_NATIVE_SUPPORTED
  static const uintptr_t helpers[] = {
#define REGEXP_STEP(name) (uintptr_t)tsllvm_rt_regexp_##name,
#define REGEXP_CHARACTER REGEXP_STEP
#include "tsllvm_regexp_helpers.def"
#undef REGEXP_CHARACTER
#undef REGEXP_STEP
  };
  tsllvm_regexp_jit_result result = {0};
  int status = tsllvm_regexp_compile_native(
      pattern->units, pattern->len, flags, helpers,
      sizeof helpers / sizeof *helpers, tsllvm_regexp_emit_native, &result);
  if (status == TSLLVM_REGEXP_JIT_OK)
    return rx_new((rx_matcher)result.matcher, pattern, flags, result.registers,
                  result.captures, result.states, result.names, prototype);
  const char *kind =
      status == TSLLVM_REGEXP_JIT_SYNTAX ? "SyntaxError" : "Error";
  tsllvm_rt_throw_error(kind, strlen(kind), (const char *)result.error,
                        result.error_len);
#else
  (void)pattern;
  (void)flags;
  (void)prototype;
  const char *message = "dynamic RegExp requires x86-64 or AArch64 Linux";
  tsllvm_rt_throw_error("Error", 5, message, strlen(message));
#endif
  return TSV_EXCEPTION;
}
