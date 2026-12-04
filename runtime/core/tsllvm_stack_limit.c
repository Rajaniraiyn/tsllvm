// Native stack limit. Compiled functions that can be reentered check it on
// entry and throw Node's RangeError when the stack pointer is below the
// current thread's limit. The limit leaves a reserve for catch and finally
// handlers and for runtime calls they make.
#include <pthread.h>

enum {
  STACK_RESERVE = 256 * 1024,
  // Stacks below 1 MiB keep a quarter of their size in reserve.
  STACK_SMALL = 4 * STACK_RESERVE,
};

#ifdef __ELF__
#define STACK_TLS __attribute__((tls_model("initial-exec")))
#else
#define STACK_TLS
#endif

// Zero leaves a thread unchecked until it measures its stack. The backend
// reads the limit by name to emit the fast check inline (expandStackGuards).
extern _Thread_local uintptr_t tsllvm_rt_stack_limit;
RT_HIDDEN _Thread_local STACK_TLS uintptr_t tsllvm_rt_stack_limit;
// The limit while the RangeError is built. Its construction runs in the
// upper three quarters of the reserve.
static _Thread_local uintptr_t stack_floor;
static _Thread_local bool stack_measured, stack_overflowing;

static inline uintptr_t stack_pointer(void) {
#if __has_builtin(__builtin_stack_address)
  return (uintptr_t)__builtin_stack_address();
#else
  return (uintptr_t)__builtin_frame_address(0);
#endif
}

static bool stack_bounds(uintptr_t *low, size_t *size) {
#if defined(__APPLE__)
  pthread_t self = pthread_self();
  *size = pthread_get_stacksize_np(self);
  *low = (uintptr_t)pthread_get_stackaddr_np(self) - *size;
  return *size != 0;
#elif defined(__linux__)
  pthread_attr_t attr;
  if (pthread_getattr_np(pthread_self(), &attr))
    return false;
  void *address;
  int error = pthread_attr_getstack(&attr, &address, size);
  pthread_attr_destroy(&attr);
  *low = (uintptr_t)address;
  return !error && *size != 0;
#else
  (void)low;
  (void)size;
  return false;
#endif
}

// A thread measures its stack before it first runs compiled code.
static void stack_measure(void) {
  if (stack_measured)
    return;
  stack_measured = true;
  uintptr_t low;
  size_t size;
  // A thread whose stack is unknown keeps no limit.
  if (!stack_bounds(&low, &size))
    return;
  size_t reserve = size < STACK_SMALL ? size / 4 : STACK_RESERVE;
  tsllvm_rt_stack_limit = low + reserve;
  stack_floor = low + reserve / 4;
}

tsv tsllvm_rt_stack_overflow(void);

// Called below the limit. Error construction can reach compiled code, so the
// limit drops into the reserve until the RangeError is pending.
__attribute__((cold, noinline)) tsv tsllvm_rt_stack_overflow(void) {
  bool nested = stack_overflowing;
  uintptr_t limit = tsllvm_rt_stack_limit;
  if (!nested) {
    stack_overflowing = true;
    tsllvm_rt_stack_limit = stack_floor;
  }
  tsv result = range_error("Maximum call stack size exceeded");
  if (!nested) {
    tsllvm_rt_stack_limit = limit;
    stack_overflowing = false;
  }
  return result;
}

// The backend keeps this call opaque through optimization. In each function
// that needs it, it then checks the limit inline and calls
// tsllvm_rt_stack_overflow below it (expandStackGuards).
__attribute__((noinline)) tsv tsllvm_rt_stack_guard(void) {
  if (__builtin_expect(stack_pointer() >= tsllvm_rt_stack_limit, 1))
    return TSV_UNDEFINED;
  return tsllvm_rt_stack_overflow();
}
