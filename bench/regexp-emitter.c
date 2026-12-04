#define main unused_runtime_main
#include "tsllvm_rt.c"
#undef main
#include "heap/tsllvm_heap_native_roots.c"
#include "node/tsllvm_node_fs_stat_target.c"
#include "node/tsllvm_node_os_memory.c"
#include "node/tsllvm_node_os_network_target.c"
#include "numbers/tsllvm_decimal.c"
#include "numbers/tsllvm_fdlibm.c"
#include "numbers/tsllvm_math.c"
#include "numbers/tsllvm_shortest_decimal.c"
#include "regexp/tsllvm_regexp_native.h"
#include "strings/tsllvm_normalize.c"
#include "strings/tsllvm_utf8.c"
#include <dlfcn.h>
#include <time.h>

#ifdef TSLLVM_BENCH_LLVM
extern tsllvm_rx_emitter tsllvm_regexp_emit_llvm;
#define BENCH_EMITTER tsllvm_regexp_emit_llvm
#else
#define BENCH_EMITTER tsllvm_regexp_emit_native
#endif

static uint64_t ns(void) {
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return (uint64_t)now.tv_sec * 1000000000 + now.tv_nsec;
}

int main(int argc, char **argv) {
  tsllvm_regexp_compiler *orc = NULL;
  if (argc > 1) {
    void *library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!library) {
      fprintf(stderr, "%s\n", dlerror());
      return 1;
    }
    orc = (tsllvm_regexp_compiler *)dlsym(library, "tsllvm_regexp_compile_v1");
    if (!orc)
      return 1;
  }
  static const uintptr_t helpers[] = {
#define REGEXP_STEP(name) (uintptr_t)tsllvm_rt_regexp_##name,
#define REGEXP_CHARACTER REGEXP_STEP
#include "abi/tsllvm_regexp_helpers.def"
  };
  tsllvm_regexp_jit_result result;
  uint64_t start = ns();
  for (unsigned i = 0; i < 101; ++i) {
    char pattern[96];
    snprintf(pattern, sizeof pattern,
             "^(?<word>(?:ab|a){1,4})(?=(?:c|de))c$|x{%u}", i + 1);
    tsstr *source = ascii(pattern);
    if (i == 1)
      start = ns();
    int rc = orc ? orc(source->units, source->len, 0, helpers, RX_HELPER_COUNT,
                       &result)
                 : tsllvm_regexp_compile_native(source->units, source->len, 0,
                                                helpers, RX_HELPER_COUNT,
                                                BENCH_EMITTER, &result);
    if (rc != 0) {
      fprintf(stderr, "%.*s\n", (int)result.error_len, result.error);
      return 1;
    }
    if (i == 0)
      printf("first compile ns: %llu\n", (unsigned long long)(ns() - start));
  }
  printf("warm compile ns per pattern: %llu\n",
         (unsigned long long)((ns() - start) / 100));

  tsstr *pass = ascii("ababac");
  tsstr *fail = ascii("ababax");
  rx_matcher match = (rx_matcher)result.matcher;
  uint64_t registers[32];
  if (result.registers > 32)
    return 2;
  rx_state state = {
      .regs = registers, .width = result.registers, .states = result.states};
  state.choices = state.choices_inline;
  state.capacity =
      sizeof state.choices_inline / sizeof(uint64_t) / RX_CHOICE_WORDS;
  state.trail = state.trail_inline;
  state.trail_capacity =
      sizeof state.trail_inline / sizeof(uint64_t) / RX_TRAIL_WORDS;
  start = ns();
  unsigned matched = 0;
  for (unsigned i = 0; i < 1000000; ++i) {
    memset(registers, 0xff, result.registers * sizeof *registers);
    registers[0] = 0;
    state.depth = 0;
    state.trail_length = 0;
    state.input = i & 1u ? pass : fail;
    state.positions = (size_t)state.input->len + 1;
    matched += match(&state);
  }
  printf("match ns per input: %llu, matched %u\n",
         (unsigned long long)((ns() - start) / 1000000), matched);
  if (state.choices != state.choices_inline)
    free(state.choices);
  if (state.trail != state.trail_inline)
    free(state.trail);
  return matched != 500000;
}
