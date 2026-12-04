// tsllvm runtime: primitives, functions, operators and console.log.
//
// Semantics follow ECMA-262 for the abstract operations used here
// (ToNumber, ToString, ToBoolean, ToInt32, IsLessThan, IsLooselyEqual, ...)
// for the supported types.
// Heap allocations are reclaimed when the process exits until the heap
// milestone.

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "core/tsllvm_rt.h"
#include "abi/tsllvm_console.h"
#include "abi/tsllvm_intrinsic_ids.h"
#include "abi/tsllvm_link_features.h"
#include "abi/tsllvm_math.h"
#include "abi/tsllvm_source_records.h"
#include "core/tsllvm_cold_path.h"
#include "core/tsllvm_scratch.h"
#include "strings/tsllvm_utf8.h"

#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "core/tsllvm_banned_libc.h"

#define RT_INLINE static inline __attribute__((always_inline))
#define RT_NORETURN __attribute__((noreturn))
#if __has_attribute(counted_by)
#define RT_COUNTED_BY(count) __attribute__((__counted_by__(count)))
#else
#define RT_COUNTED_BY(count)
#endif
#if __has_attribute(counted_by_or_null)
#define RT_COUNTED_BY_OR_NULL(count)                                           \
  __attribute__((__counted_by_or_null__(count)))
#else
#define RT_COUNTED_BY_OR_NULL(count)
#endif
#if defined(__ELF__) || defined(__MACH__)
#define RT_HIDDEN __attribute__((visibility("hidden")))
#else
#define RT_HIDDEN
#endif

#ifndef TSLLVM_CONSOLE_COMPILER
#if defined(TSLLVM_PRECOMPILED_RUNTIME) && defined(TSLLVM_WITH_TEMPORAL)
// Only programs with Temporal demand link this precompiled variant.
RT_HIDDEN uint32_t tsllvm_rt_link_features =
    TSLLVM_LINK_ALL | TSLLVM_LINK_TEMPORAL | TSLLVM_LINK_TEMPORAL_TYPES;
#else
RT_HIDDEN uint32_t tsllvm_rt_link_features = TSLLVM_LINK_ALL;
#endif
#define RT_LINKED(feature) ((tsllvm_rt_link_features & (feature)) != 0)
#else
#define RT_LINKED(feature) true
#endif

//===----------------------------------------------------------------------===//
// Encoding
//===----------------------------------------------------------------------===//

RT_INLINE bool is_num(tsv v) {
#if TSV_USE_JSC
  return v >= TSV_DOUBLE_OFFSET;
#else
  return v < TSV_NANBOX_FIRST_TAG;
#endif
}

#if TSV_USE_JSC
RT_INLINE bool is_heap_kind(tsv v, tsheapkind kind) {
  if (v < TSV_JSC_HEAP_START || v > TSV_POINTER_MASK)
    return false;
  return ((const tsheapheader *)(uintptr_t)v)->kind == kind;
}
#endif

RT_INLINE bool is_str(tsv v) {
#if TSV_USE_JSC
  return is_heap_kind(v, TSV_HEAP_STRING);
#else
  return (v & ~TSV_POINTER_MASK) == TSV_NANBOX_STRING;
#endif
}

RT_INLINE bool is_function(tsv v) {
#if TSV_USE_JSC
  return is_heap_kind(v, TSV_HEAP_FUNCTION) ||
         is_heap_kind(v, TSV_HEAP_CALLABLE_PROXY);
#else
  return (v & ~TSV_POINTER_MASK) == TSV_NANBOX_FUNCTION;
#endif
}

RT_INLINE bool is_plain_object(tsv v) {
#if TSV_USE_JSC
  return is_heap_kind(v, TSV_HEAP_OBJECT) || is_heap_kind(v, TSV_HEAP_PROXY) ||
         is_heap_kind(v, TSV_HEAP_ARRAY) || is_heap_kind(v, TSV_HEAP_REGEXP) ||
         is_heap_kind(v, TSV_HEAP_REGEXP_ITERATOR) ||
         is_heap_kind(v, TSV_HEAP_NATIVE_ITERATOR) ||
         is_heap_kind(v, TSV_HEAP_WRAPPED_ITERATOR) ||
         is_heap_kind(v, TSV_HEAP_ITERATOR_HELPER) ||
         is_heap_kind(v, TSV_HEAP_GENERATOR) ||
         is_heap_kind(v, TSV_HEAP_COLLECTION) ||
         is_heap_kind(v, TSV_HEAP_COLLECTION_ITERATOR) ||
         is_heap_kind(v, TSV_HEAP_BUFFER) ||
         is_heap_kind(v, TSV_HEAP_DATA_VIEW) ||
         is_heap_kind(v, TSV_HEAP_TYPED_ARRAY) ||
         is_heap_kind(v, TSV_HEAP_DATE) ||
         is_heap_kind(v, TSV_HEAP_DISPOSABLE_STACK) ||
         is_heap_kind(v, TSV_HEAP_ASYNC_DISPOSABLE_STACK) ||
         is_heap_kind(v, TSV_HEAP_ASYNC_GENERATOR) ||
         is_heap_kind(v, TSV_HEAP_PROMISE) || is_heap_kind(v, TSV_HEAP_TIMER) ||
         is_heap_kind(v, TSV_HEAP_FFI_LIBRARY) ||
         is_heap_kind(v, TSV_HEAP_URL_PARAMS) ||
         is_heap_kind(v, TSV_HEAP_URL_PARAMS_ITERATOR);
#else
  return (v & ~TSV_POINTER_MASK) == TSV_NANBOX_OBJECT;
#endif
}

RT_INLINE bool is_error(tsv v) {
#if TSV_USE_JSC
  return is_heap_kind(v, TSV_HEAP_ERROR);
#else
  return (v & ~TSV_POINTER_MASK) == TSV_NANBOX_ERROR;
#endif
}

RT_INLINE bool is_symbol(tsv v) {
#if TSV_USE_JSC
  return is_heap_kind(v, TSV_HEAP_SYMBOL);
#else
  return (v & ~TSV_POINTER_MASK) == TSV_NANBOX_SYMBOL;
#endif
}

RT_INLINE bool is_object(tsv v) {
  return is_plain_object(v) || is_function(v) || is_error(v);
}

RT_INLINE tsobject *as_object(tsv v) {
  return (tsobject *)(uintptr_t)(v & TSV_POINTER_MASK);
}

RT_INLINE bool has_object_kind(tsv v, tsheapkind kind) {
  return is_plain_object(v) && as_object(v)->header.kind == kind;
}

RT_INLINE bool is_date(tsv v) {
  return RT_LINKED(TSLLVM_LINK_DATE) && has_object_kind(v, TSV_HEAP_DATE);
}

RT_INLINE bool is_regexp(tsv v) { return has_object_kind(v, TSV_HEAP_REGEXP); }

RT_INLINE double to_d(tsv v) {
  v -= TSV_DOUBLE_OFFSET;
  double d;
  memcpy(&d, &v, sizeof d);
  return d;
}

RT_INLINE tsv from_d(double d) {
  tsv v;
  if (d != d)
    v = TSV_CANONICAL_NAN;
  else
    memcpy(&v, &d, sizeof v);
  return tsv_encode_double_bits(v, TSV_DOUBLE_OFFSET);
}

RT_INLINE tsstr *as_str(tsv v) {
#if !TSV_USE_JSC
  v &= TSV_POINTER_MASK;
#endif
  return (tsstr *)(uintptr_t)v;
}
RT_INLINE tsv from_bool(bool b) { return b ? TSV_TRUE : TSV_FALSE; }

//===----------------------------------------------------------------------===//
// Fatal errors
//===----------------------------------------------------------------------===//

// The return token selects exceptional control flow. Only that path
// accesses the payload, which may itself be any JavaScript value.
typedef struct {
  tsv value;
  const uint8_t *site;
} tspending_exception;

static _Thread_local tsv pending_exception = TSV_HOLE;
// Borrowed from read-only program data. The value's hole state invalidates it.
static _Thread_local const uint8_t *pending_throw_site;

static inline const uint8_t *exception_site(void) {
  return pending_exception == TSV_HOLE ? NULL : pending_throw_site;
}

RT_INLINE tspending_exception take_pending_exception(void) {
  tspending_exception exception = {pending_exception, exception_site()};
  pending_exception = TSV_HOLE;
  return exception;
}

RT_INLINE void restore_pending_exception(tspending_exception exception) {
  pending_throw_site = exception.site;
  pending_exception = exception.value;
}

RT_COLD void tsllvm_rt_raise(tsv value) {
  restore_pending_exception((tspending_exception){value, NULL});
}

tsv tsllvm_rt_console_status(void) {
  return pending_exception == TSV_HOLE ? TSV_UNDEFINED : TSV_EXCEPTION;
}

tsv tsllvm_rt_take_exception(void) { return take_pending_exception().value; }

static RT_COLD tsv type_error(const char *message);
static RT_COLD tsv range_error(const char *message);

static RT_NORETURN RT_COLD void fatal(const char *what) {
  fflush(stdout);
  fprintf(stderr, "FATAL: %s\n", what);
  abort();
}

void *xrealloc(void *p, size_t n) {
  p = realloc(p, n);
  if (!p)
    fatal("out of memory");
  return p;
}

// Scratch buffers are explicitly freed. Boxed objects use heap_alloc.
static __attribute__((malloc, alloc_size(1, 2))) void *xcalloc(size_t count,
                                                               size_t size) {
  void *p = calloc(count, size);
  if (!p)
    fatal("out of memory");
  return p;
}

#ifdef TSLLVM_CONSOLE_COMPILER
// Each host call releases its temporary boxed values before returning to MLIR.
typedef struct const_allocation {
  struct const_allocation *next;
  max_align_t alignment;
} const_allocation;

static _Thread_local const_allocation *const_allocations;

static void release_constants(void) {
  while (const_allocations) {
    const_allocation *allocation = const_allocations;
    const_allocations = allocation->next;
    free(allocation);
  }
}

static __attribute__((alloc_size(1))) void *heap_alloc(size_t size) {
  if (size > SIZE_MAX - sizeof(const_allocation))
    fatal("out of memory");
  const_allocation *allocation = malloc(sizeof *allocation + size);
  if (!allocation)
    fatal("out of memory");
  allocation->next = const_allocations;
  const_allocations = allocation;
  void *result = allocation + 1;
  if ((uintptr_t)result > TSV_POINTER_MASK)
    fatal("heap pointer outside the 48-bit value payload");
#if TSV_USE_JSC
  if ((uintptr_t)result < TSV_JSC_HEAP_START)
    fatal("heap pointer in the immediate value range");
#endif
  return result;
}
#define heap_alloc_layout(size, layout) heap_alloc(size)
#define heap_charge_allocation(bytes) ((void)(bytes))
#else
#include "heap/tsllvm_heap.c"
#include "heap/tsllvm_heap_roots.c"
#endif

//===----------------------------------------------------------------------===//
// Functions
//===----------------------------------------------------------------------===//

#include "binary/tsllvm_binary.h"
#include "core/tsllvm_realm_state.c"

typedef struct {
  tsobject object;
  tscode code;
  tscode construct;
  tsv name;
  tsv source;
  uint64_t arity;
  bool ordinary;
  tsv home;
  tsrealm *realm;
  tsclass *class;
  uint64_t count;
  tscapture captures[];
} tsfunction;

RT_INLINE tsfunction *as_function(tsv v) {
#if !TSV_USE_JSC
  v &= TSV_POINTER_MASK;
#endif
  return (tsfunction *)(uintptr_t)v;
}

void *tsllvm_rt_cell_alloc(void) {
  return heap_alloc_layout(sizeof(tscell), HEAP_CELL);
}

tscell *tsllvm_rt_cell(tsv initial) {
  tscell *cell = tsllvm_rt_cell_alloc();
  *cell = initial;
  return cell;
}

tsv tsllvm_rt_closure(tscode code, tsv name, tsv source, uint64_t arity,
                      int32_t ordinary, uint64_t count) {
  if (count > (SIZE_MAX - sizeof(tsfunction)) / sizeof(tscapture))
    fatal("closure environment too large");
  tsfunction *fn =
      heap_alloc_layout(sizeof *fn + count * sizeof(tscapture), HEAP_FUNCTION);
  fn->object = (tsobject){.header = {0, 0, TSV_HEAP_FUNCTION}};
  fn->code = code;
  fn->construct = NULL;
  fn->name = name;
  fn->source = source;
  fn->arity = arity;
  fn->ordinary = ordinary != 0;
  fn->home = TSV_UNDEFINED;
  fn->realm = capture_realm();
  fn->class = NULL;
  fn->count = count;
  if (count)
    memset(fn->captures, 0, count * sizeof(tscapture));
  tsv v = (uintptr_t)fn;
#if !TSV_USE_JSC
  v |= TSV_NANBOX_FUNCTION;
#endif
  return v;
}

RT_INLINE tscapture *capture_slot(tsv v, uint64_t index) {
  if (!is_function(v) || index >= as_function(v)->count)
    fatal("invalid native closure environment access");
  return &as_function(v)->captures[index];
}

void tsllvm_rt_capture_set_value(tsv fn, uint64_t index, tsv value) {
  capture_slot(fn, index)->value = value;
}

void tsllvm_rt_capture_set_ref(tsv fn, uint64_t index, tscell *ref) {
  capture_slot(fn, index)->ref = ref;
}

tsv tsllvm_rt_capture_value(tsv fn, uint64_t index) {
  return capture_slot(fn, index)->value;
}

tscell *tsllvm_rt_capture_ref(tsv fn, uint64_t index) {
  return capture_slot(fn, index)->ref;
}

// The precompiled runtime owns the realm pointer. Keep the common callable
// path importable without referencing that private state.
bool tsllvm_rt_multiple_realms;

__attribute__((noinline)) tsv tsllvm_rt_call_in_realm(tsv fn, tsv receiver,
                                                      const tsv *args,
                                                      uint64_t count,
                                                      tsv new_target) {
  tsfunction *function = as_function(fn);
  // Proxy and bound function wrappers perform their exotic checks in the
  // caller's execution context before entering the actual target.
  tsrealm *saved = enter_realm(function->realm);
  tsv result = function->code(fn, receiver, args, count, new_target);
  leave_realm(saved);
  return result;
}

RT_INLINE tsv enter_callable_at(tsv fn, tsv receiver, const tsv *args,
                                uint64_t count, tsv new_target, tscode entry) {
  if (RT_LINKED(TSLLVM_LINK_REALMS) && tsllvm_rt_multiple_realms)
    return tsllvm_rt_call_in_realm(fn, receiver, args, count, new_target);
  return (entry ? entry : as_function(fn)->code)(fn, receiver, args, count,
                                                 new_target);
}

RT_INLINE tsv enter_callable(tsv fn, tsv receiver, const tsv *args,
                             uint64_t count, tsv new_target) {
  return enter_callable_at(fn, receiver, args, count, new_target, NULL);
}

RT_INLINE tsv call_js(tsv fn, tsv receiver, const tsv *args, uint64_t count) {
  return enter_callable(fn, receiver, args, count, TSV_UNDEFINED);
}

tsv tsllvm_rt_call(tsv callee, const tsv *args, uint64_t count) {
  if (!is_function(callee))
    return type_error("Value is not a function");
  return call_js(callee, TSV_UNDEFINED, args, count);
}

__attribute__((pure)) tsv tsllvm_rt_arg(const tsv *args, uint64_t count,
                                        uint64_t index) {
  return index < count ? args[index] : TSV_UNDEFINED;
}

//===----------------------------------------------------------------------===//
// Strings
//===----------------------------------------------------------------------===//

static int ascii_hex_value(uint16_t digit) {
  if (digit >= '0' && digit <= '9')
    return digit - '0';
  digit |= 'a' ^ 'A';
  return digit >= 'a' && digit <= 'f' ? digit - 'a' + 10 : -1;
}

RT_INLINE tsstr *str_alloc_flat(uint32_t len, bool temporary) {
  size_t size = sizeof(tsstr) + (size_t)len * sizeof(uint16_t);
  tsstr *s =
      temporary ? xrealloc(NULL, size) : heap_alloc_layout(size, HEAP_STRING);
  *s = (tsstr){.header = {0, 0, TSV_HEAP_STRING},
               .len = len,
               .units = (uint16_t *)(s + 1)};
  return s;
}

static tsstr *str_alloc(uint32_t len) { return str_alloc_flat(len, false); }

RT_INLINE tsv from_str(tsstr *s) {
  tsv v = (uintptr_t)s;
#if !TSV_USE_JSC
  v |= TSV_NANBOX_STRING;
#endif
  return v;
}

// Property storage accepts string keys and identity keys with UTF-16
// descriptions.
static bool symbol_key(const tsstr *key) {
  return key->header.kind == TSV_HEAP_SYMBOL;
}

static tsv from_key(tsstr *key) {
  if (!symbol_key(key))
    return from_str(key);
  tsv value = (uintptr_t)key;
#if !TSV_USE_JSC
  value |= TSV_NANBOX_SYMBOL;
#endif
  return value;
}

RT_INLINE tsstr *str_from_ascii_flat(const char *p, size_t n, bool temporary) {
  tsstr *s = str_alloc_flat((uint32_t)n, temporary);
  for (size_t i = 0; i < n; i++)
    s->units[i] = (uint8_t)p[i];
  return s;
}

static tsstr *str_from_ascii(const char *p, size_t n) {
  return str_from_ascii_flat(p, n, false);
}

/// Decode WTF-8 (UTF-8 that may encode lone surrogates) to UTF-16.
static tsstr *str_from_wtf8(const uint8_t *p, size_t n) {
  tsstr *s = str_alloc((uint32_t)n); // UTF-16 length <= byte length
  uint32_t k = 0;
  for (size_t i = 0; i < n;) {
    uint32_t c = p[i];
    if (c < 0x80) {
      i += 1;
    } else if ((c & 0xE0) == 0xC0 && i + 1 < n) {
      c = ((c & 0x1F) << 6) | (p[i + 1] & 0x3F);
      i += 2;
    } else if ((c & 0xF0) == 0xE0 && i + 2 < n) {
      c = ((c & 0x0F) << 12) | ((p[i + 1] & 0x3F) << 6) | (p[i + 2] & 0x3F);
      i += 3;
    } else if ((c & 0xF8) == 0xF0 && i + 3 < n) {
      c = ((c & 0x07) << 18) | ((p[i + 1] & 0x3F) << 12) |
          ((p[i + 2] & 0x3F) << 6) | (p[i + 3] & 0x3F);
      i += 4;
    } else {
      c = 0xFFFD;
      i += 1;
    }
    if (c >= 0x10000) {
      c -= 0x10000;
      s->units[k++] = (uint16_t)(0xD800 + (c >> 10));
      s->units[k++] = (uint16_t)(0xDC00 + (c & 0x3FF));
    } else {
      s->units[k++] = (uint16_t)c;
    }
  }
  s->len = k;
  return s;
}

#include "strings/tsllvm_string_builder.c"
#include "strings/tsllvm_string_concat.c"
#ifndef TSLLVM_CONSOLE_COMPILER
#include "core/tsllvm_stack.c"
#include "core/tsllvm_stack_node_entry.c"
#endif

static bool str_eq(const tsstr *a, const tsstr *b) {
  return a == b || (!symbol_key(a) && !symbol_key(b) && a->len == b->len &&
                    memcmp(a->units, b->units, a->len * sizeof(uint16_t)) == 0);
}

/// Compare by UTF-16 code units (IsLessThan step 3 for strings).
static int str_cmp(tsstr *a, tsstr *b) {
  uint32_t n = a->len < b->len ? a->len : b->len;
  for (uint32_t i = 0; i < n; i++)
    if (a->units[i] != b->units[i])
      return a->units[i] < b->units[i] ? -1 : 1;
  return a->len < b->len ? -1 : (a->len > b->len ? 1 : 0);
}

tsstr *tsllvm_rt_string_ref_lit(uint64_t *cache, const char *bytes,
                                int64_t len) {
  if (!*cache)
    *cache = (uintptr_t)str_from_wtf8((const uint8_t *)bytes, (size_t)len);
  return (tsstr *)(uintptr_t)*cache;
}

tsv tsllvm_rt_string_lit(uint64_t *cache, const char *bytes, int64_t len) {
  return from_str(tsllvm_rt_string_ref_lit(cache, bytes, len));
}

__attribute__((pure)) int32_t tsllvm_rt_string_ref_truthy(const tsstr *str) {
  return str->len != 0;
}

__attribute__((pure)) int32_t tsllvm_rt_string_ref_equal(const tsstr *a,
                                                         const tsstr *b) {
  return str_eq(a, b);
}

#define STATIC_STRING_VALUE(fn, kind, flags, text)                             \
  static tsstr *fn(void) {                                                     \
    static uint16_t units[] = u##text;                                         \
    static tsstr value = {.header = {0, flags, kind},                          \
                          .len = sizeof units / sizeof *units - 1,             \
                          .units = units};                                     \
    return &value;                                                             \
  }
#define STATIC_STR(fn, text) STATIC_STRING_VALUE(fn, TSV_HEAP_STRING, 0, text)
STATIC_STR(s_undefined, "undefined")
STATIC_STR(s_null, "null")
STATIC_STR(s_true, "true")
STATIC_STR(s_false, "false")
STATIC_STR(s_number, "number")
STATIC_STR(s_string, "string")
STATIC_STR(s_boolean, "boolean")
STATIC_STR(s_object, "object")
STATIC_STR(s_function, "function")
STATIC_STR(s_symbol, "symbol")
#ifndef TSLLVM_CONSOLE_COMPILER
STATIC_STR(s_default_label, "default")
#endif

//===----------------------------------------------------------------------===//
// Number -> string
//===----------------------------------------------------------------------===//

#include "numbers/tsllvm_shortest_decimal.h"

/// Number::toString(10) (ECMA-262 6.1.6.1.20). out must hold >= 32 bytes.
static int num_format(double d, char *out) {
  if (d != d) {
    memcpy(out, "NaN", 3);
    return 3;
  }
  if (d == 0) {
    out[0] = '0';
    return 1;
  }
  int pos = 0;
  if (d < 0) {
    out[pos++] = '-';
    d = -d;
  }
  if (isinf(d)) {
    memcpy(out + pos, "Infinity", 8);
    return pos + 8;
  }
  // Below 2^53 the integer's decimal spelling is the unique shortest
  // fixed-notation result. The range guard also makes the cast safe.
  if (d < 0x1p53) {
    int64_t value = (int64_t)d;
    if ((double)value == d)
      return pos + format_safe_integer(value, out + pos);
  }
  decimal x;
  shortest_decimal(d, &x);
  int k = x.k, n = x.n;
  const char *digits = x.d;
  if (k <= n && n <= 21) {
    memcpy(out + pos, digits, k);
    pos += k;
    for (int i = 0; i < n - k; i++)
      out[pos++] = '0';
  } else if (0 < n && n <= 21) {
    memcpy(out + pos, digits, n);
    pos += n;
    out[pos++] = '.';
    memcpy(out + pos, digits + n, k - n);
    pos += k - n;
  } else if (-6 < n && n <= 0) {
    out[pos++] = '0';
    out[pos++] = '.';
    for (int i = 0; i < -n; i++)
      out[pos++] = '0';
    memcpy(out + pos, digits, k);
    pos += k;
  } else {
    out[pos++] = digits[0];
    if (k > 1) {
      out[pos++] = '.';
      memcpy(out + pos, digits + 1, k - 1);
      pos += k - 1;
    }
    pos += snprintf(out + pos, 16, "e%c%d", n - 1 < 0 ? '-' : '+', abs(n - 1));
  }
  return pos;
}

//===----------------------------------------------------------------------===//
// String -> number
//===----------------------------------------------------------------------===//

static bool is_js_ws(uint32_t c) {
  return c == 0x9 || c == 0xA || c == 0xB || c == 0xC || c == 0xD ||
         c == 0x20 || c == 0xA0 || c == 0x1680 ||
         (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 ||
         c == 0x202F || c == 0x205F || c == 0x3000 || c == 0xFEFF;
}

static int digit_value(uint32_t c) {
  if (c >= '0' && c <= '9')
    return (int)(c - '0');
  c |= 0x20;
  if (c >= 'a' && c <= 'z')
    return (int)(c - 'a' + 10);
  return 99;
}

/// Exact, correctly rounded (ties-to-even) parse of digits in radix 2, 8 or
/// 16. Keeps the leading bits plus a sticky bit and rounds once.
static double parse_pow2_radix(const uint16_t *u, uint32_t n, int radix,
                               bool *ok) {
  int bits = __builtin_ctz((unsigned)radix);
  unsigned __int128 acc = 0;
  int shift = 0;
  bool sticky = false;
  *ok = n > 0;
  for (uint32_t i = 0; i < n; i++) {
    int dv = digit_value(u[i]);
    if (dv >= radix) {
      *ok = false;
      return NAN;
    }
    if (!(acc >> 120)) {
      acc = (acc << bits) | (unsigned)dv;
    } else {
      shift += bits;
      sticky |= dv != 0;
    }
  }
  if (acc == 0)
    return 0;
  int len = 128 - (acc >> 64 ? __builtin_clzll((uint64_t)(acc >> 64))
                             : 64 + __builtin_clzll((uint64_t)acc));
  if (len <= 53)
    return ldexp((double)(uint64_t)acc, shift);
  int drop = len - 53;
  uint64_t mant = (uint64_t)(acc >> drop);
  unsigned __int128 rem = acc & (((unsigned __int128)1 << drop) - 1);
  unsigned __int128 half = (unsigned __int128)1 << (drop - 1);
  if (rem > half || (rem == half && (sticky || (mant & 1))))
    mant++;
  return ldexp((double)mant, drop + shift); // mant == 2^53 is still exact
}

/// Validate a StrDecimalLiteral over [p, end) without relying on NUL
/// termination. Returns the end of the longest valid prefix, or p if none.
/// `*inf` reports an "Infinity" token.
static const uint16_t *scan_decimal(const uint16_t *p, const uint16_t *end,
                                    bool *inf) {
  const uint16_t *q = p;
  *inf = false;
  if (q < end && (*q == '+' || *q == '-'))
    q++;
  static const char infinity[] = "Infinity";
  if (end - q >= 8) {
    bool m = true;
    for (int i = 0; i < 8; i++)
      m &= q[i] == (uint16_t)infinity[i];
    if (m) {
      *inf = true;
      return q + 8;
    }
  }
  size_t digits = 0;
  while (q < end && *q >= '0' && *q <= '9')
    q++, digits++;
  if (q < end && *q == '.') {
    q++;
    while (q < end && *q >= '0' && *q <= '9')
      q++, digits++;
  }
  if (digits == 0)
    return p;
  if (q < end && (*q == 'e' || *q == 'E')) {
    const uint16_t *r = q + 1;
    if (r < end && (*r == '+' || *r == '-'))
      r++;
    if (r < end && *r >= '0' && *r <= '9') {
      while (r < end && *r >= '0' && *r <= '9')
        r++;
      q = r;
    }
  }
  return q;
}

#include "numbers/tsllvm_decimal.h"
#include "numbers/tsllvm_decimal_fallback.c"

/// StringToNumber (ECMA-262 7.1.4.1.1).
static double str_to_num(tsstr *s) {
  const uint16_t *b = s->units, *e = s->units + s->len;
  while (b < e && is_js_ws(*b))
    b++;
  while (e > b && is_js_ws(e[-1]))
    e--;
  if (b == e)
    return 0;
  if (e - b > 2 && b[0] == '0') {
    uint16_t x = b[1] | 0x20;
    int radix = x == 'x' ? 16 : x == 'o' ? 8 : x == 'b' ? 2 : 0;
    if (radix) {
      bool ok;
      double d = parse_pow2_radix(b + 2, (uint32_t)(e - b - 2), radix, &ok);
      return ok ? d : NAN;
    }
  }
  bool inf;
  const uint16_t *q = scan_decimal(b, e, &inf);
  if (q != e)
    return NAN;
  if (inf)
    return *b == '-' ? -INFINITY : INFINITY;
  return convert_decimal(b, e);
}

/// parseInt: consume the longest prefix in the selected radix.
static double parse_int(tsstr *s, int radix) {
  const uint16_t *u = s->units;
  uint32_t i = 0, n = s->len;
  while (i < n && is_js_ws(u[i]))
    i++;
  bool negative = false;
  if (i < n && (u[i] == '+' || u[i] == '-'))
    negative = u[i++] == '-';

  bool allow_hex = !radix || radix == 16;
  if (!radix)
    radix = 10;
  if (radix < 2 || radix > 36)
    return NAN;
  if (allow_hex && i + 1 < n && u[i] == '0' && (u[i + 1] | 0x20) == 'x') {
    radix = 16;
    i += 2;
  }

  uint32_t start = i;
  while (i < n && digit_value(u[i]) < radix)
    i++;
  if (i == start)
    return NAN;
  while (start < i && u[start] == '0')
    start++;
  double result = 0;
  if (start == i)
    return negative ? -0.0 : 0;
  if (radix == 10) {
    result = convert_decimal(u + start, u + i);
  } else if ((radix & (radix - 1)) == 0) {
    bool ok;
    result = parse_pow2_radix(u + start, i - start, radix, &ok);
  } else {
    // Match Node's rounding for non-power-of-two, non-decimal bases by
    // accumulating radix chunks at the same 32-bit precision boundary.
    unsigned base = (unsigned)radix;
    unsigned chunk_base = 1, width = 0;
    while (chunk_base <= (UINT32_MAX / 36) / base) {
      chunk_base *= base;
      width++;
    }
    while (start < i) {
      unsigned available = i - start;
      unsigned take = available < width ? available : width;
      unsigned part = 0, scale = 1;
      for (unsigned j = 0; j < take; j++) {
        part = part * base + (unsigned)digit_value(u[start++]);
        scale *= base;
      }
      // Round multiplication before the addition, even on FMA targets.
      volatile double scaled = result * scale;
      result = scaled + part;
    }
  }
  return negative ? -result : result;
}

/// parseFloat(string): the longest StrDecimalLiteral prefix.
static double parse_float(tsstr *s) {
  const uint16_t *b = s->units, *e = s->units + s->len;
  while (b < e && is_js_ws(*b))
    b++;
  bool inf;
  const uint16_t *q = scan_decimal(b, e, &inf);
  if (q == b)
    return NAN;
  if (inf)
    return *b == '-' ? -INFINITY : INFINITY;
  return convert_decimal(b, q);
}

//===----------------------------------------------------------------------===//
// Conversions
//===----------------------------------------------------------------------===//

RT_INLINE double to_number(tsv v) {
  if (is_num(v))
    return to_d(v);
  if (is_str(v))
    return str_to_num(as_str(v));
  switch (v) {
  case TSV_NULL:
  case TSV_FALSE:
    return 0;
  case TSV_TRUE:
    return 1;
  default:
    return NAN;
  }
}

RT_INLINE tsstr *num_to_str_flat(double d, bool temporary) {
  char buf[40];
  int n = num_format(d, buf);
  return str_from_ascii_flat(buf, (size_t)n, temporary);
}

static tsstr *num_to_str(double d) { return num_to_str_flat(d, false); }

#include "numbers/tsllvm_bigint.c"

static tsv object_to_primitive(tsv v, bool string_first, bool default_hint);
#include "numbers/tsllvm_number_coercion.c"
tsv tsllvm_rt_unary_tostring(tsv value);

static tsstr *to_string(tsv v) {
  if (is_object(v)) {
    v = object_to_primitive(v, true, false);
    if (v == TSV_EXCEPTION)
      return NULL;
  }
  if (is_symbol(v)) {
    type_error("Cannot convert a Symbol value to a string");
    return NULL;
  }
  if (is_str(v))
    return as_str(v);
  if (is_num(v))
    return num_to_str(to_d(v));
  if (is_bigint(v))
    return bigint_string(v, 10);
  switch (v) {
  case TSV_UNDEFINED:
    return s_undefined();
  case TSV_NULL:
    return s_null();
  case TSV_TRUE:
    return s_true();
  default:
    return s_false();
  }
}

RT_INLINE bool truthy(tsv v) {
  if (is_num(v)) {
    double d = to_d(v);
    return !(d == 0 || d != d);
  }
  if (is_str(v))
    return tsllvm_rt_string_ref_truthy(as_str(v));
  if (is_bigint(v))
    return v != bigint_immediate(0);
  return v == TSV_TRUE || is_object(v) || is_symbol(v);
}

static RT_COLD __attribute__((const)) int32_t to_int32_slow(double d) {
  uint64_t bits;
  memcpy(&bits, &d, sizeof bits);
  uint64_t magnitude = bits & INT64_MAX;
  if (magnitude < UINT64_C(0x43e0000000000000))
    return (int32_t)(uint32_t)(int64_t)d;
  // At 2^84 the binary64 spacing reaches 2^32. Larger finite Numbers,
  // infinities and NaN all convert to zero.
  if (magnitude >= UINT64_C(0x4530000000000000))
    return 0;
  unsigned shift = (unsigned)(magnitude >> 52) - (1023 + 52);
  // The implicit leading bit is above the low word for all these inputs.
  uint32_t low = (uint32_t)magnitude << shift;
  return (int32_t)(bits >> 63 ? UINT32_C(0) - low : low);
}

RT_INLINE int32_t to_int32(double d) {
  if (d >= -2147483648.0 && d < 2147483648.0)
    return (int32_t)d;
  if (d >= 2147483648.0 && d < 4294967296.0)
    return (int32_t)(uint32_t)d;
  return to_int32_slow(d);
}

// These cases are shared with Node's optimizing compiler. The remaining
// finite powers in Node's default V8 configuration use platform pow.
static bool js_pow_exact(double base, double exponent, double *result) {
  if (isnan(exponent) || ((base == 1 || base == -1) && isinf(exponent)))
    *result = NAN;
  else if (exponent == 0)
    *result = 1;
  else if (exponent == 2)
    *result = base * base;
  else if (exponent == 0.5)
    *result = isinf(base) ? INFINITY : sqrt(base + 0.0);
  else
    return false;
  return true;
}

double js_pow(double base, double exponent) {
  double result;
  return js_pow_exact(base, exponent, &result) ? result : pow(base, exponent);
}

#include "objects/tsllvm_proxy_helpers.c"
// Object operations share the preceding exotic dispatch entry.
#include "objects/tsllvm_objects.c"
#include "strings/tsllvm_string_access.c"

// Class operations use the preceding shared object primitives.
#include "objects/tsllvm_classes.c"

#ifndef TSLLVM_CONSOLE_COMPILER
#include "core/tsllvm_stack_limit.c"
static tsv array_to_locale_string(tsv, tsv, const tsv *, uint64_t, tsv);
static tsv object_to_locale_string(tsv, tsv, const tsv *, uint64_t, tsv);
static tsv typed_array_to_locale_string(tsv, tsv, const tsv *, uint64_t, tsv);
#endif

#include "arrays/tsllvm_array_methods.c"
#include "binary/tsllvm_binary.c"
#include "core/tsllvm_element_hints.c"
#include "regexp/tsllvm_regexp.c"

#ifndef TSLLVM_CONSOLE_COMPILER
static tsv make_generator_function_constructor(tsv prototype);
#endif
// clang-format off
#include "async/tsllvm_resume_frame.c"
#include "async/tsllvm_generators.c"
// clang-format on

//===----------------------------------------------------------------------===//
// Operators (compiler ABI)
//===----------------------------------------------------------------------===//

int32_t tsllvm_rt_truthy(tsv v) { return truthy(v); }

tsv tsllvm_rt_check_init(tsv v, const char *message, int64_t len) {
  if (__builtin_expect(v == TSV_HOLE, 0))
    return throw_error_wtf8(REFERENCE_ERROR, message, len);
  return v;
}

RT_INLINE tsv to_primitive(tsv v) {
  return is_object(v) ? object_to_primitive(v, false, true) : v;
}

static bool primitive_operands(tsv *a, tsv *b, bool default_hint) {
  *a = default_hint ? to_primitive(*a) : number_primitive(*a);
  if (*a == TSV_EXCEPTION)
    return false;
  *b = default_hint ? to_primitive(*b) : number_primitive(*b);
  return *b != TSV_EXCEPTION;
}

static bool numeric_operands(tsv *a, tsv *b) {
  *a = number_primitive(*a);
  if (!numeric_primitive(*a))
    return false;
  *b = number_primitive(*b);
  return numeric_primitive(*b);
}

static tsv add_strings(tsstr *left, tsstr *right) {
  tsstr *joined = right ? str_concat(left, right) : NULL;
  return joined ? from_str(joined) : TSV_EXCEPTION;
}

static RT_COLD tsv add_slow(tsv a, tsv b) {
  if (!primitive_operands(&a, &b, true))
    return TSV_EXCEPTION;
  if (is_str(a) || is_str(b)) {
    tsstr *left = to_string(a);
    tsstr *right = left ? to_string(b) : NULL;
    return add_strings(left, right);
  }
  if (!numeric_primitive(a) || !numeric_primitive(b))
    return TSV_EXCEPTION;
  if (is_bigint(a) || is_bigint(b))
    return bigint_binary(BIG_add, a, b);
  return from_d(to_number(a) + to_number(b));
}

tsv tsllvm_rt_binary_add(tsv a, tsv b) {
  if (__builtin_expect(is_num(a) && is_num(b), 1))
    return from_d(to_d(a) + to_d(b));
  if (is_small_bigint(a) && is_small_bigint(b))
    return big_from_i64(bigint_small(a) + bigint_small(b));
  return add_slow(a, b);
}

tsv tsllvm_rt_binary_add_string(tsv a, tsv b) {
  if (is_str(a) && is_str(b))
    return add_strings(as_str(a), as_str(b));
  return add_slow(a, b);
}

// Keep the Number entry points small for LTO. The same operation serves
// coerced Numbers after the ordered ToNumeric and BigInt checks.
#define NUMERIC_BINOP(name, expr)                                              \
  RT_INLINE tsv numeric_##name(double x, double y) { return from_d(expr); }    \
  static RT_COLD tsv numeric_##name##_slow(tsv a, tsv b) {                     \
    if (!numeric_operands(&a, &b))                                             \
      return TSV_EXCEPTION;                                                    \
    if (is_bigint(a) || is_bigint(b))                                          \
      return bigint_binary(BIG_##name, a, b);                                  \
    double x = to_number(a), y = to_number(b);                                 \
    return numeric_##name(x, y);                                               \
  }                                                                            \
  tsv tsllvm_rt_binary_##name(tsv a, tsv b) {                                  \
    if (is_num(a) && is_num(b))                                                \
      return numeric_##name(to_d(a), to_d(b));                                 \
    return numeric_##name##_slow(a, b);                                        \
  }
NUMERIC_BINOP(sub, x - y)
NUMERIC_BINOP(mul, x *y)
NUMERIC_BINOP(div, x / y)
NUMERIC_BINOP(mod, fmod(x, y))
NUMERIC_BINOP(exp, js_pow(x, y))

#include "numbers/tsllvm_bitwise.c"

/// IsLessThan: 1 true, 0 false, -1 undefined (NaN involved).
static int less_than(tsv a, tsv b) {
  if (is_str(a) && is_str(b))
    return str_cmp(as_str(a), as_str(b)) < 0;
  if (is_bigint(a) || is_bigint(b)) {
    int cmp = bigint_compare(a, b);
    return cmp == BIG_COMPARE_EXCEPTION ? -2
           : cmp == BIG_UNORDERED       ? -1
                                        : cmp < 0;
  }
  double x = to_number(a), y = to_number(b);
  if (x != x || y != y)
    return -1;
  return x < y;
}

#define REL_BINOP(name, op, lhs, rhs, expected)                                \
  static RT_COLD tsv compare_##name##_slow(tsv a, tsv b) {                     \
    if (!primitive_operands(&a, &b, false) || !numeric_primitive(a) ||         \
        !numeric_primitive(b))                                                 \
      return TSV_EXCEPTION;                                                    \
    int comparison = less_than(lhs, rhs);                                      \
    return comparison == -2 ? TSV_EXCEPTION                                    \
                            : from_bool(comparison == expected);               \
  }                                                                            \
  tsv tsllvm_rt_binary_##name(tsv a, tsv b) {                                  \
    if (is_num(a) && is_num(b))                                                \
      return from_bool(to_d(a) op to_d(b));                                    \
    return compare_##name##_slow(a, b);                                        \
  }                                                                            \
  tsv tsllvm_rt_binary_##name##_string(tsv a, tsv b) {                         \
    if (is_str(a) && is_str(b))                                                \
      return from_bool(str_cmp(as_str(a), as_str(b)) op 0);                    \
    return compare_##name##_slow(a, b);                                        \
  }
REL_BINOP(lt, <, a, b, 1)
REL_BINOP(gt, >, b, a, 1)
REL_BINOP(le, <=, b, a, 0)
REL_BINOP(ge, >=, a, b, 0)

static bool strict_eq(tsv a, tsv b) {
  if (is_num(a) && is_num(b))
    return to_d(a) == to_d(b);
  if (is_str(a) && is_str(b))
    return str_eq(as_str(a), as_str(b));
  if (is_bigint(a) && is_bigint(b))
    return bigint_equal(a, b);
  return a == b;
}

static tsv loose_eq(tsv a, tsv b) {
  if (a == TSV_EXCEPTION || b == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  bool an = is_num(a), bn = is_num(b), as = is_str(a), bs = is_str(b);
  if ((an && bn) || (as && bs) || a == b)
    return from_bool(strict_eq(a, b));
  bool a_nullish = nullish(a), b_nullish = nullish(b);
  if (a_nullish || b_nullish)
    return from_bool(a_nullish && b_nullish);
  bool a_object = is_object(a), b_object = is_object(b);
  if (a_object && b_object)
    return TSV_FALSE;
  if (a_object)
    return loose_eq(to_primitive(a), b);
  if (b_object)
    return loose_eq(a, to_primitive(b));
  if (a == TSV_TRUE || a == TSV_FALSE)
    return loose_eq(from_d(a == TSV_TRUE), b);
  if (b == TSV_TRUE || b == TSV_FALSE)
    return loose_eq(a, from_d(b == TSV_TRUE));
  bool ai = is_bigint(a), bi = is_bigint(b);
  if ((ai && (bi || bn || bs)) || (bi && (an || as))) {
    int cmp = bigint_compare(a, b);
    return cmp == BIG_COMPARE_EXCEPTION ? TSV_EXCEPTION : from_bool(cmp == 0);
  }
  if ((an && bs) || (as && bn))
    return from_bool(to_number(a) == to_number(b));
  return TSV_FALSE;
}

tsv tsllvm_rt_binary_seq(tsv a, tsv b) { return from_bool(strict_eq(a, b)); }
tsv tsllvm_rt_binary_sne(tsv a, tsv b) { return from_bool(!strict_eq(a, b)); }
tsv tsllvm_rt_binary_eq(tsv a, tsv b) { return loose_eq(a, b); }
tsv tsllvm_rt_binary_ne(tsv a, tsv b) {
  tsv equal = loose_eq(a, b);
  return equal == TSV_EXCEPTION ? equal : from_bool(equal == TSV_FALSE);
}

tsv tsllvm_rt_unary_neg(tsv a) {
  a = number_primitive(a);
  if (is_bigint(a))
    return bigint_neg(a);
  return numeric_primitive(a) ? from_d(-to_number(a)) : TSV_EXCEPTION;
}
tsv tsllvm_rt_unary_tonumeric(tsv a) {
  a = number_primitive(a);
  if (!numeric_primitive(a))
    return TSV_EXCEPTION;
  return is_bigint(a) || is_num(a) ? a : from_d(to_number(a));
}

// The frontend performs ToNumeric once so postfix update can return it.
tsv tsllvm_rt_unary_inc(tsv a) {
  return is_bigint(a) ? bigint_binary(BIG_add, a, bigint_immediate(1))
                      : from_d(to_d(a) + 1);
}
tsv tsllvm_rt_unary_dec(tsv a) {
  return is_bigint(a) ? bigint_binary(BIG_sub, a, bigint_immediate(1))
                      : from_d(to_d(a) - 1);
}
tsv tsllvm_rt_unary_not(tsv a) { return from_bool(!truthy(a)); }
tsv tsllvm_rt_unary_bitnot(tsv a) {
  a = number_primitive(a);
  if (is_bigint(a))
    return bigint_binary(BIG_bitxor, a, bigint_immediate(-1));
  return numeric_primitive(a) ? from_d((double)~to_int32(to_number(a)))
                              : TSV_EXCEPTION;
}
tsv tsllvm_rt_unary_tostring(tsv a) {
  tsstr *str = to_string(a);
  return str ? from_str(str) : TSV_EXCEPTION;
}

tsv tsllvm_rt_unary_typeof(tsv a) {
  if (is_function(a))
    return from_str(s_function());
  if (is_symbol(a))
    return from_str(s_symbol());
  if (is_num(a))
    return from_str(s_number());
  if (is_str(a))
    return from_str(s_string());
  if (is_bigint(a))
    return from_str(s_bigint());
  if (a == TSV_TRUE || a == TSV_FALSE)
    return from_str(s_boolean());
  if (a == TSV_NULL || is_object(a))
    return from_str(s_object());
  return from_str(s_undefined());
}

#define NATIVE_NEW_TARGET tsv new_target __attribute__((unused))
#ifndef TSLLVM_CONSOLE_COMPILER
static tsv number_locale_string(tsv, tsv, const tsv *, uint64_t,
                                NATIVE_NEW_TARGET);
static tsv bigint_locale_string(tsv, tsv, const tsv *, uint64_t,
                                NATIVE_NEW_TARGET);
static tsv string_locale_compare(tsv, tsv, const tsv *, uint64_t,
                                 NATIVE_NEW_TARGET);
static tsv string_locale_upper(tsv, tsv, const tsv *, uint64_t,
                               NATIVE_NEW_TARGET);
#endif
#include "core/tsllvm_core_builtins.c"
#include "core/tsllvm_error_stack.c"
#ifndef TSLLVM_CONSOLE_COMPILER
#include "core/tsllvm_stack_call_site.c"
#include "core/tsllvm_stack_snapshot.c"
#endif
#include "numbers/tsllvm_math_internal.h"

#include "console/tsllvm_console.c"

#ifndef TSLLVM_CONSOLE_COMPILER
#include "intl/tsllvm_intl_diagnostics.c"

#include "binary/tsllvm_atomics.c"

#include "intl/tsllvm_intl_options.c"
#include "intl/tsllvm_intl_result.c"

#include "intl/tsllvm_intl_array_prototype.c"

#include "intl/tsllvm_intl_locales.c"

#include "intl/tsllvm_intl_locale_info.c"
#include "intl/tsllvm_intl_locale_options.c"

#include "intl/tsllvm_intl_locale_object.c"

#include "intl/tsllvm_intl_collator.c"
#include "intl/tsllvm_intl_collator_object.c"
#include "intl/tsllvm_intl_date.c"
#include "intl/tsllvm_intl_digits.c"

#include "intl/tsllvm_intl_date_options.c"

#include "intl/tsllvm_intl_date_object.c"

#include "intl/tsllvm_intl_display_names.c"
#include "intl/tsllvm_intl_display_object.c"
#include "intl/tsllvm_intl_list.c"
#include "intl/tsllvm_intl_list_object.c"
#include "intl/tsllvm_intl_number.c"
#include "intl/tsllvm_intl_number_parts.c"

#include "intl/tsllvm_intl_number_options.c"
#include "intl/tsllvm_intl_number_range.c"

#include "intl/tsllvm_intl_number_object.c"
#include "intl/tsllvm_intl_number_prototype.c"

#include "intl/tsllvm_intl_plural.c"

#include "intl/tsllvm_intl_plural_options.c"

#include "intl/tsllvm_intl_plural_object.c"

#include "arrays/tsllvm_iterator_helpers.c"
#include "core/tsllvm_json.c"
#include "core/tsllvm_json_stringify.c"
#include "intl/tsllvm_intl_relative.c"
#include "intl/tsllvm_intl_relative_object.c"
#include "intl/tsllvm_intl_segmenter.c"
#include "intl/tsllvm_intl_segmenter_object.c"
#include "intl/tsllvm_intl_string_prototype.c"
#include "intl/tsllvm_intl_supported_values.c"

#include "console/tsllvm_console_json.c"

static tsv is_generator_function_constructor(const tsv *, uint64_t);
static tsv is_async_function_constructor(const tsv *, uint64_t);
static tsv is_async_generator_function_constructor(const tsv *, uint64_t);
static tsstr *decode_utf8(const uint8_t *bytes, size_t length) {
  tsstr *result = str_alloc((uint32_t)length);
  result->len = decode_utf8_units(bytes, length, result->units, false);
  return result;
}

// clang-format off
#include "node/tsllvm_node_errors.c"
#include "node/tsllvm_node_buffer.c"
#include "node/tsllvm_node_performance.c"
#include "node/tsllvm_node_url_params.c"
#include "strings/tsllvm_text_encoder.c"
#include "strings/tsllvm_text_decoder.c"
#endif
#include "temporal/tsllvm_temporal.c"
#include "core/tsllvm_registry.c"
#ifndef TSLLVM_CONSOLE_COMPILER
#include "objects/tsllvm_stable_own_data.c"
// clang-format on

#ifndef TSLLVM_CONSOLE_COMPILER
RT_NORETURN void tsllvm_rt_report_exception(void);
RT_NORETURN void tsllvm_rt_report_esm_exception(void);
static RT_NORETURN void report_microtask_exception(void);
static RT_NORETURN void report_rejection_exception(void);
static void activate_dynamic_dispatcher(void);
void tsllvm_rt_raise_at(tsv value, const uint8_t *site);
// clang-format off
#include "core/tsllvm_dispatch.c"
#include "async/tsllvm_promises.c"
#include "async/tsllvm_async_iterator_prototype.c"
#include "async/tsllvm_async_generators.c"
#include "async/tsllvm_async_iterators.c"
#include "arrays/tsllvm_array_from_async.c"
#include "async/tsllvm_async_frames.c"
#include "async/tsllvm_suspendable_constructors.c"
#include "modules/tsllvm_module_evaluation.c"
#include "modules/tsllvm_commonjs.c"
#include "modules/tsllvm_dynamic_import.c"
#include "node/tsllvm_node_events.c"
#include "async/tsllvm_async_host.c"
#include "async/tsllvm_atomics_async.c"
#include "modules/tsllvm_commonjs_cycle.c"
#include "core/tsllvm_test262_host.c"
#include "ffi/tsllvm_ffi_memory.c"
#include "ffi/tsllvm_ffi_calls.c"
#include "core/tsllvm_host_workers.c"
#include "core/tsllvm_host_uring.c"
#include "node/tsllvm_node_system_errors.c"
#include "node/tsllvm_node_fs.c"
#include "node/tsllvm_node_fs_promises.c"
#include "node/tsllvm_node_dns.c"
#include "node/tsllvm_node_path.c"
#include "node/tsllvm_node_os.c"
#include "node/tsllvm_node_process.c"
#include "node/tsllvm_node_tty.c"
#include "node/tsllvm_node_util.c"
#include "modules/tsllvm_builtin_modules.c"
#include "heap/tsllvm_heap_trace.c"
#include "heap/tsllvm_heap_sweep.c"
#include "heap/tsllvm_heap_checkpoint.c"
// clang-format on
#endif

//===----------------------------------------------------------------------===//
// Uncaught exceptions
//===----------------------------------------------------------------------===//

#include "core/tsllvm_fatal_exception.c"

//===----------------------------------------------------------------------===//
// Entry point
//===----------------------------------------------------------------------===//

void tsllvm_rt_flush_native_stdio(void) { fflush(NULL); }

extern void tsjs_main(void);

#include "core/tsllvm_library.c"

#ifdef TSLLVM_HEAP_CENSUS
// The compiler calls this immediately after constructing a literal. Attribute
// its returned allocation only if it is also the last recorded allocation.
void tsllvm_rt_heap_census_label(tsv value, const char *name,
                                 uint32_t placement) {
  if (!census_last_slot ||
      heap_unbox_root(value) != (uintptr_t)census_last_address)
    return;
  tsheap_census_slot *slot = census_last_slot;
  tsheap_census_site *previous = &census_sites[slot->site - 1];
  size_t bytes = slot->bytes;
  tsheap_layout layout = previous->layout;
  --previous->allocated;
  --previous->pending;
  previous->allocated_bytes -= bytes;
  previous->live_bytes -= bytes;
  previous->peak = census_previous_peak;
  census_account(slot, census_find_site(name, layout, placement), bytes);
  census_last_slot = NULL;
}

static void heap_census_at_exit(void) {
  // The program has returned. Use the published roots, as scheduled sweep
  // does, so the report does not need the native stack-walk instructions.
  heap_trace(false);
  census_report();
}
#endif

int main(int argc, char **argv) {
#if TSLLVM_HEAP_ASAN
  if (atexit(heap_sanitizer_teardown))
    fatal("could not register sanitizer heap teardown");
#endif
#ifdef TSLLVM_HEAP_CENSUS
  if (atexit(heap_census_at_exit))
    fatal("could not register heap census");
#endif
  if (RT_LINKED(TSLLVM_LINK_NODE_PERFORMANCE))
    node_performance_start();
  native_argc = argc;
  native_argv = argv;
  stack_measure();
  tsjs_main();
  if (RT_LINKED(TSLLVM_LINK_NATIVE_DISPATCH) && dynamic_dispatcher)
    dynamic_dispatcher(0);
  heap_report_host_collection();
  return 0;
}

#ifdef TSLLVM_CHECK_RUNTIME_ABI
#include "RuntimePrototypes.h"
#endif
#endif
