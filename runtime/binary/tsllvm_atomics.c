// Coercion can detach or resize the buffer, so obtain a byte address only
// after revalidating the view.
#include <time.h>
#if defined(__clang__) && (defined(__arm__) || defined(__aarch64__))
#include <arm_acle.h>
#endif
#ifdef __linux__
#include <sys/syscall.h>

// Linux futex UAPI values. The musl sysroot can provide SYS_futex without
// shipping the kernel headers.
enum { FUTEX_WAIT_BITSET_OP = 9, FUTEX_PRIVATE_FLAG_VALUE = 128 };
#endif

typedef enum {
  ATOMIC_LOAD,
  ATOMIC_STORE,
  ATOMIC_ADD,
  ATOMIC_SUB,
  ATOMIC_AND,
  ATOMIC_OR,
  ATOMIC_XOR,
  ATOMIC_EXCHANGE,
  ATOMIC_COMPARE_EXCHANGE,
} tsatomic_op;

static bool atomic_element_type(tselement_type type) {
  return type != BIN_UINT8_CLAMPED && type != BIN_FLOAT16 &&
         type != BIN_FLOAT32 && type != BIN_FLOAT64;
}

static tsv atomic_invalid_view(tsv value, tsview *view, const char *message) {
  if (view)
    return PROPERTY_ERROR(ascii("[object "), ascii(typed_array_name(view)),
                          ascii("]"), ascii(message));
  tsstr *description = intl_value_description(value);
  return description ? PROPERTY_ERROR(description, ascii(message))
                     : TSV_EXCEPTION;
}

static tsview *atomic_validate_view(tsv target, const char *method,
                                    bool waitable, uint64_t *length) {
  tsview *view = has_object_kind(target, TSV_HEAP_TYPED_ARRAY)
                     ? (tsview *)as_object(target)
                     : NULL;
  if (view && !view_byte_length(view, length)) {
    view_invalid_error(method);
    return NULL;
  }
  if (view && (waitable ? view->type == BIN_INT32 || view->type == BIN_BIGINT64
                        : atomic_element_type(view->type)))
    return view;
  atomic_invalid_view(target, view,
                      waitable ? " is not an int32 or BigInt64 typed array."
                               : " is not an integer typed array.");
  return NULL;
}

static bool atomic_index(tsv input, tsview *view, uint64_t snapshot,
                         bool use_current_length, uint64_t *index) {
  if (!binary_index(input, index, "Invalid atomic access index"))
    return false;
  uint64_t length = use_current_length ? typed_array_length(view) : snapshot;
  if (*index < length)
    return true;
  range_error("Invalid atomic access index");
  return false;
}

static tsv atomic_coerce(tselement_type type, tsv value) {
  if (binary_bigint_type(type))
    return bigint_convert(value, false);
  double number;
  if (!numeric_value(value, &number))
    return TSV_EXCEPTION;
  number = integer_or_zero(number);
  return from_d(number == 0 ? 0 : number);
}

#define ATOMIC_WIDTH(type)                                                     \
  do {                                                                         \
    type *cell = (type *)address;                                              \
    type before = (type)expected;                                              \
    type after = (type)value;                                                  \
    switch (op) {                                                              \
    case ATOMIC_LOAD:                                                          \
      return __atomic_load_n(cell, __ATOMIC_SEQ_CST);                          \
    case ATOMIC_STORE:                                                         \
      __atomic_store_n(cell, after, __ATOMIC_SEQ_CST);                         \
      return 0;                                                                \
    case ATOMIC_ADD:                                                           \
      return __atomic_fetch_add(cell, after, __ATOMIC_SEQ_CST);                \
    case ATOMIC_SUB:                                                           \
      return __atomic_fetch_sub(cell, after, __ATOMIC_SEQ_CST);                \
    case ATOMIC_AND:                                                           \
      return __atomic_fetch_and(cell, after, __ATOMIC_SEQ_CST);                \
    case ATOMIC_OR:                                                            \
      return __atomic_fetch_or(cell, after, __ATOMIC_SEQ_CST);                 \
    case ATOMIC_XOR:                                                           \
      return __atomic_fetch_xor(cell, after, __ATOMIC_SEQ_CST);                \
    case ATOMIC_EXCHANGE:                                                      \
      return __atomic_exchange_n(cell, after, __ATOMIC_SEQ_CST);               \
    case ATOMIC_COMPARE_EXCHANGE:                                              \
      __atomic_compare_exchange_n(cell, &before, after, false,                 \
                                  __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);         \
      return before;                                                           \
    }                                                                          \
  } while (0)

static uint64_t atomic_access_bytes(tsatomic_op op, uint8_t *address,
                                    unsigned size, uint64_t expected,
                                    uint64_t value) {
  switch (size) {
  case 1:
    ATOMIC_WIDTH(uint8_t);
    break;
  case 2:
    ATOMIC_WIDTH(uint16_t);
    break;
  case 4:
    ATOMIC_WIDTH(uint32_t);
    break;
  case 8:
    ATOMIC_WIDTH(uint64_t);
    break;
  }
  abort();
}

#undef ATOMIC_WIDTH

static tsv atomic_access(const tsv *args, uint64_t count, tsatomic_op op,
                         const char *name) {
  uint64_t length;
  tsview *view =
      atomic_validate_view(tsllvm_rt_arg(args, count, 0), name, false, &length);
  if (!view)
    return TSV_EXCEPTION;
  tselement_type type = view->type;
  unsigned size = binary_element_size(type);
  uint64_t index;
  if (!atomic_index(tsllvm_rt_arg(args, count, 1), view, length / size, false,
                    &index))
    return TSV_EXCEPTION;

  tsv value = TSV_UNDEFINED;
  uint64_t expected = 0;
  if (op == ATOMIC_COMPARE_EXCHANGE) {
    tsv comparison = atomic_coerce(type, tsllvm_rt_arg(args, count, 2));
    if (comparison == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    expected = binary_encode(type, comparison);
  }
  if (op != ATOMIC_LOAD) {
    value = atomic_coerce(
        type,
        tsllvm_rt_arg(args, count, op == ATOMIC_COMPARE_EXCHANGE ? 3 : 2));
    if (value == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  }
  if (!view_byte_length(view, &length) || index >= length / size)
    return view_invalid_error(name);
  uint64_t bits = op == ATOMIC_LOAD ? 0 : binary_encode(type, value);
  uint64_t before = atomic_access_bytes(op, typed_array_address(view, index),
                                        size, expected, bits);
  return op == ATOMIC_STORE ? value : binary_decode(type, before);
}

#define ATOMIC_METHOD(method, op, name)                                        \
  static tsv atomics_##method(tsv self, tsv receiver, const tsv *args,         \
                              uint64_t count,                                  \
                              tsv new_target __attribute__((unused))) {        \
    (void)self;                                                                \
    (void)receiver;                                                            \
    return atomic_access(args, count, op, "Atomics." name);                    \
  }

ATOMIC_METHOD(load, ATOMIC_LOAD, "load")
ATOMIC_METHOD(store, ATOMIC_STORE, "store")
ATOMIC_METHOD(add, ATOMIC_ADD, "add")
ATOMIC_METHOD(sub, ATOMIC_SUB, "sub")
ATOMIC_METHOD(and, ATOMIC_AND, "and")
ATOMIC_METHOD(or, ATOMIC_OR, "or")
ATOMIC_METHOD(xor, ATOMIC_XOR, "xor")
ATOMIC_METHOD(exchange, ATOMIC_EXCHANGE, "exchange")
// V8 uses the Atomics.store name for invalid compareExchange views.
ATOMIC_METHOD(compare_exchange, ATOMIC_COMPARE_EXCHANGE, "store")

#undef ATOMIC_METHOD

static tsv atomics_is_lock_free(tsv self, tsv receiver, const tsv *args,
                                uint64_t count,
                                tsv new_target __attribute__((unused))) {
  (void)self;
  (void)receiver;
  double size;
  if (!numeric_value(tsllvm_rt_arg(args, count, 0), &size))
    return TSV_EXCEPTION;
  // Node compares the Number directly, including for fractional sizes.
  return from_bool(size == 1 || size == 2 || size == 4 || size == 8);
}

static tsv atomics_pause(tsv self, tsv receiver, const tsv *args,
                         uint64_t count,
                         tsv new_target __attribute__((unused))) {
  (void)self;
  (void)receiver;
  tsv hint = tsllvm_rt_arg(args, count, 0);
  if (hint != TSV_UNDEFINED) {
    double n = is_num(hint) ? to_d(hint) : NAN;
    if (!isfinite(n) || n != trunc(n))
      return type_error(
          "Atomics.pause argument must be undefined or an integer");
  }
#if defined(__i386__) || defined(__x86_64__)
  __builtin_ia32_pause();
#elif defined(__clang__) && (defined(__arm__) || defined(__aarch64__))
  // The in-process object streamer does not load a target assembly parser.
  __yield();
#elif defined(__arm__) || defined(__aarch64__)
  __asm__ volatile("yield");
#endif
  return TSV_UNDEFINED;
}

// The isolated thread cannot be notified while blocked. Use a private
// futex word so both Int32 and BigInt64 waits can use the same sleep.
static void atomics_sleep(int64_t nanoseconds) {
  const int64_t per_second = INT64_C(1000000000);
#ifdef __linux__
  uint32_t word = 0;
  struct timespec deadline;
  if (nanoseconds >= 0) {
    if (clock_gettime(CLOCK_MONOTONIC, &deadline))
      fatal("cannot read the monotonic wait clock");
    deadline.tv_sec += nanoseconds / per_second;
    deadline.tv_nsec += nanoseconds % per_second;
    if (deadline.tv_nsec >= per_second) {
      ++deadline.tv_sec;
      deadline.tv_nsec -= per_second;
    }
  }
  for (;;) {
    long result = syscall(SYS_futex, &word,
                          FUTEX_WAIT_BITSET_OP | FUTEX_PRIVATE_FLAG_VALUE, 0,
                          nanoseconds < 0 ? NULL : &deadline, NULL, UINT32_MAX);
    if (!result || errno == EINTR)
      continue;
    if (errno == ETIMEDOUT)
      return;
    fatal("cannot block in Atomics.wait");
  }
#else
  if (nanoseconds < 0)
    for (;;)
      pause();
  struct timespec delay = {nanoseconds / per_second, nanoseconds % per_second};
  while (nanosleep(&delay, &delay) && errno == EINTR) {
  }
#endif
}

static int64_t atomic_timeout_ns(double milliseconds) {
  double nanos = fmax(milliseconds, 0) * 1000000;
  return isnan(milliseconds) || nanos >= 0x1p63 ? -1 : (int64_t)nanos;
}

typedef enum {
  ATOMIC_NOT_EQUAL,
  ATOMIC_TIMED_OUT,
  ATOMIC_WAITING,
} tsatomic_wait_result;

typedef struct {
  tsbuffer *buffer;
  uint64_t offset;
  int64_t nanoseconds;
} tsatomic_wait_location;

static bool atomic_prepare_wait(const tsv *args, uint64_t count,
                                tsatomic_wait_location *location,
                                tsatomic_wait_result *result) {
  tsv target = tsllvm_rt_arg(args, count, 0);
  uint64_t length, index;
  tsview *view = atomic_validate_view(target, "Atomics.wait", true, &length);
  if (!view)
    return false;
  if (!view_buffer(view)->shared) {
    atomic_invalid_view(target, view, " is not a shared typed array.");
    return false;
  }
  // V8's wait and notify validate against the length after index coercion.
  if (!atomic_index(tsllvm_rt_arg(args, count, 1), view, 0, true, &index))
    return false;
  tsv expected = atomic_coerce(view->type, tsllvm_rt_arg(args, count, 2));
  if (expected == TSV_EXCEPTION)
    return false;
  double milliseconds;
  if (!numeric_value(tsllvm_rt_arg(args, count, 3), &milliseconds))
    return false;
  unsigned size = binary_element_size(view->type);
  uint64_t actual = atomic_access_bytes(
      ATOMIC_LOAD, typed_array_address(view, index), size, 0, 0);
  int64_t nanos = atomic_timeout_ns(milliseconds);
  *location = (tsatomic_wait_location){view_buffer(view),
                                       view->offset + index * size, nanos};
  *result = actual != binary_encode(view->type, expected) ? ATOMIC_NOT_EQUAL
            : nanos == 0                                  ? ATOMIC_TIMED_OUT
                                                          : ATOMIC_WAITING;
  return true;
}

static tsv atomics_wait(tsv self, tsv receiver, const tsv *args, uint64_t count,
                        tsv new_target __attribute__((unused))) {
  (void)self;
  (void)receiver;
  tsatomic_wait_location location;
  tsatomic_wait_result result;
  if (!atomic_prepare_wait(args, count, &location, &result))
    return TSV_EXCEPTION;
  if (result == ATOMIC_NOT_EQUAL)
    return from_str(ascii("not-equal"));
  if (result == ATOMIC_WAITING)
    atomics_sleep(location.nanoseconds);
  return from_str(ascii("timed-out"));
}

static tsv atomics_wait_async(tsv, tsv, const tsv *, uint64_t, tsv);
static tsv atomics_notify(tsv, tsv, const tsv *, uint64_t, tsv);
