// C entry points enter the same compiled module graph as an executable.
#include <stdatomic.h>

static atomic_flag tsllvm_library_active = ATOMIC_FLAG_INIT;
static bool tsllvm_library_initialized;

void tsllvm_rt_library_enter(void) {
  if (atomic_flag_test_and_set_explicit(&tsllvm_library_active,
                                        memory_order_acquire)) {
    fputs("tsllvm: concurrent or reentrant call into a C export\n", stderr);
    _Exit(1);
  }
  stack_measure();
  if (!tsllvm_library_initialized) {
    tsllvm_library_initialized = true;
    if (RT_LINKED(TSLLVM_LINK_NODE_PERFORMANCE))
      node_performance_start();
    tsjs_main();
  }
}

void tsllvm_rt_library_leave(void) {
  atomic_flag_clear_explicit(&tsllvm_library_active, memory_order_release);
}
