// tsllvm runtime: primitives, functions, operators and console.log.
//
// Semantics follow ECMA-262 for the abstract operations used here
// (ToNumber, ToString, ToBoolean, ToInt32, IsLessThan, IsLooselyEqual, ...)
// for the supported types. Property access and general objects come later.
// Heap allocations are reclaimed when the process exits until the heap
// milestone.

#include "tsllvm_rt.h"

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RT_INLINE static inline __attribute__((always_inline))
#define RT_NORETURN __attribute__((noreturn))
#define RT_COLD __attribute__((cold, noinline))

_Static_assert(sizeof(void *) == 8, "tsllvm requires a 64-bit target");

//===----------------------------------------------------------------------===//
// Encoding
//===----------------------------------------------------------------------===//

RT_INLINE bool is_num(tsv v) {
#if TSV_USE_JSC
  return v >= TSV_DOUBLE_OFFSET;
#else
  return v < TSV_NANBOX_SPECIAL;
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
  return is_heap_kind(v, TSV_HEAP_FUNCTION);
#else
  return (v & ~TSV_POINTER_MASK) == TSV_NANBOX_FUNCTION;
#endif
}

typedef struct {
  tsheapheader header;
  uint32_t name_len; // name and message occupy slices of display
  tsstr *display;
} tserror;

RT_INLINE bool is_error(tsv v) {
#if TSV_USE_JSC
  return is_heap_kind(v, TSV_HEAP_ERROR);
#else
  return (v & ~TSV_POINTER_MASK) == TSV_NANBOX_ERROR;
#endif
}

RT_INLINE tserror *as_error(tsv v) {
#if !TSV_USE_JSC
  v &= TSV_POINTER_MASK;
#endif
  return (tserror *)(uintptr_t)v;
}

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
static _Thread_local tsv pending_exception = TSV_UNDEFINED;

void tsllvm_rt_raise(tsv value) { pending_exception = value; }

tsv tsllvm_rt_take_exception(void) {
  tsv value = pending_exception;
  pending_exception = TSV_UNDEFINED;
  return value;
}

RT_COLD void tsllvm_rt_throw_error(const char *kind, int64_t klen,
                                   const char *msg, int64_t mlen);

static RT_NORETURN RT_COLD void fatal(const char *what) {
  fflush(stdout);
  fprintf(stderr, "FATAL: %s\n", what);
  abort();
}

static void *xrealloc(void *p, size_t n) {
  p = realloc(p, n);
  if (!p)
    fatal("out of memory");
  return p;
}

static void *heap_alloc(size_t size) {
  void *p = malloc(size);
  if (!p)
    fatal("out of memory");
  if ((uintptr_t)p & ~TSV_POINTER_MASK)
    fatal("heap pointer outside the 48-bit value payload");
#if TSV_USE_JSC
  if ((uintptr_t)p < TSV_JSC_HEAP_START)
    fatal("heap pointer in the immediate value range");
#endif
  return p;
}

//===----------------------------------------------------------------------===//
// Functions
//===----------------------------------------------------------------------===//

typedef tsv (*tscode)(tsv self, const tsv *args, uint64_t count);

typedef union {
  tsv value;
  tsv *ref;
} tscapture;

typedef struct {
  tsheapheader header;
  tscode code;
  tsv name;
  tsv source;
  uint64_t arity;
  bool ordinary;
  uint64_t count;
  tscapture captures[];
} tsfunction;

RT_INLINE tsfunction *as_function(tsv v) {
#if !TSV_USE_JSC
  v &= TSV_POINTER_MASK;
#endif
  return (tsfunction *)(uintptr_t)v;
}

tsv *tsllvm_rt_cell(tsv initial) {
  tsv *cell = heap_alloc(sizeof *cell);
  *cell = initial;
  return cell;
}

tsv tsllvm_rt_closure(tscode code, tsv name, tsv source, uint64_t arity,
                      int32_t ordinary, uint64_t count) {
  if (count > (SIZE_MAX - sizeof(tsfunction)) / sizeof(tscapture))
    fatal("closure environment too large");
  tsfunction *fn = heap_alloc(sizeof *fn + count * sizeof(tscapture));
  fn->header.kind = TSV_HEAP_FUNCTION;
  fn->code = code;
  fn->name = name;
  fn->source = source;
  fn->arity = arity;
  fn->ordinary = ordinary != 0;
  fn->count = count;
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

void tsllvm_rt_capture_set_ref(tsv fn, uint64_t index, tsv *ref) {
  capture_slot(fn, index)->ref = ref;
}

tsv tsllvm_rt_capture_value(tsv fn, uint64_t index) {
  return capture_slot(fn, index)->value;
}

tsv *tsllvm_rt_capture_ref(tsv fn, uint64_t index) {
  return capture_slot(fn, index)->ref;
}

tsv tsllvm_rt_call(tsv callee, const tsv *args, uint64_t count) {
  if (!is_function(callee)) {
    tsllvm_rt_throw_error("TypeError", 9, "Value is not a function", 23);
    return TSV_EXCEPTION;
  }
  return as_function(callee)->code(callee, args, count);
}

tsv tsllvm_rt_arg(const tsv *args, uint64_t count, uint64_t index) {
  return index < count ? args[index] : TSV_UNDEFINED;
}

//===----------------------------------------------------------------------===//
// Strings
//===----------------------------------------------------------------------===//

static tsstr *str_alloc(uint32_t len) {
  tsstr *s = heap_alloc(sizeof(tsstr) + (size_t)len * sizeof(uint16_t));
  s->header.kind = TSV_HEAP_STRING;
  s->len = len;
  return s;
}

RT_INLINE tsv from_str(tsstr *s) {
  tsv v = (uintptr_t)s;
#if !TSV_USE_JSC
  v |= TSV_NANBOX_STRING;
#endif
  return v;
}

static tsstr *str_from_ascii(const char *p, size_t n) {
  tsstr *s = str_alloc((uint32_t)n);
  for (size_t i = 0; i < n; i++)
    s->units[i] = (uint8_t)p[i];
  return s;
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

RT_COLD void tsllvm_rt_throw_error(const char *kind, int64_t klen,
                                   const char *msg, int64_t mlen) {
  tsstr *message = str_from_wtf8((const uint8_t *)msg, (size_t)mlen);
  uint32_t prefix = (uint32_t)klen + (message->len ? 2 : 0);
  tsstr *display = str_alloc(prefix + message->len);
  for (int64_t i = 0; i < klen; i++)
    display->units[i] = (uint8_t)kind[i];
  if (message->len) {
    display->units[klen] = ':';
    display->units[klen + 1] = ' ';
    memcpy(display->units + prefix, message->units,
           message->len * sizeof(uint16_t));
  }
  free(message);
  tserror *error = heap_alloc(sizeof *error);
  *error = (tserror){{TSV_HEAP_ERROR}, (uint32_t)klen, display};
  tsv value = (uintptr_t)error;
#if !TSV_USE_JSC
  value |= TSV_NANBOX_ERROR;
#endif
  tsllvm_rt_raise(value);
}

static tsstr *str_concat(tsstr *a, tsstr *b) {
  if (a->len == 0)
    return b;
  if (b->len == 0)
    return a;
  uint64_t len = (uint64_t)a->len + b->len;
  if (len > (1u << 29) - 24) { // V8's String::kMaxLength on 64-bit
    tsllvm_rt_throw_error("RangeError", 10, "Invalid string length", 21);
    return NULL;
  }
  tsstr *s = str_alloc((uint32_t)len);
  memcpy(s->units, a->units, a->len * sizeof(uint16_t));
  memcpy(s->units + a->len, b->units, b->len * sizeof(uint16_t));
  return s;
}

static bool str_eq(tsstr *a, tsstr *b) {
  return a == b || (a->len == b->len &&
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

tsv tsllvm_rt_string_lit(tsv *cache, const char *bytes, int64_t len) {
  if (*cache)
    return *cache;
  tsv v = from_str(str_from_wtf8((const uint8_t *)bytes, (size_t)len));
  *cache = v;
  return v;
}

#define STATIC_STR(fn, text)                                                   \
  static tsstr *fn(void) {                                                     \
    static tsstr *s;                                                           \
    if (!s)                                                                    \
      s = str_from_ascii(text, sizeof(text) - 1);                              \
    return s;                                                                  \
  }
STATIC_STR(s_undefined, "undefined")
STATIC_STR(s_null, "null")
STATIC_STR(s_true, "true")
STATIC_STR(s_false, "false")
STATIC_STR(s_number, "number")
STATIC_STR(s_string, "string")
STATIC_STR(s_boolean, "boolean")
STATIC_STR(s_object, "object")
STATIC_STR(s_function, "function")

//===----------------------------------------------------------------------===//
// Number -> string
//===----------------------------------------------------------------------===//

/// Decimal significand digits and exponent: value = 0.d1d2...dk * 10^n.
typedef struct {
  char d[20];
  int k, n;
} decimal;

static void decimal_parse(const char *e_fmt, decimal *out) {
  // e_fmt is "d.ddde±X" or "de±X" as printed by %.*e.
  const char *c = e_fmt;
  out->k = 0;
  out->d[out->k++] = *c++;
  if (*c == '.') {
    c++;
    while (*c != 'e')
      out->d[out->k++] = *c++;
  }
  out->n = atoi(c + 1) + 1;
}

static double decimal_value(const decimal *x) {
  char buf[48];
  snprintf(buf, sizeof buf, "0.%.*se%d", x->k, x->d, x->n);
  return strtod(buf, NULL);
}

/// Adjust the last digit by +1/-1 with carry/borrow, keeping k digits.
static void decimal_step(decimal *x, int dir) {
  int i = x->k - 1;
  if (dir > 0) {
    while (i >= 0 && x->d[i] == '9')
      x->d[i--] = '0';
    if (i < 0) { // 99..9 -> 100..0, one more decimal place
      x->d[0] = '1';
      x->n++;
    } else {
      x->d[i]++;
    }
  } else {
    while (i >= 0 && x->d[i] == '0')
      x->d[i--] = '9';
    x->d[i]--;
    if (x->d[0] == '0') { // 100..0 -> 099..9: renormalize to 99..9
      memmove(x->d, x->d + 1, (size_t)x->k - 1);
      x->d[x->k - 1] = '9';
      x->n--;
    }
  }
}

/// Shortest digits that round-trip, choosing the closest when several do.
/// The nearest k-digit decimal can fall outside the rounding interval of d
/// (asymmetric at powers of two) while a neighbor falls inside, so both
/// neighbors are checked before increasing k.
static void shortest_decimal(double d, decimal *out) {
  char tmp[40];
  for (int p = 1; p <= 17; p++) {
    snprintf(tmp, sizeof tmp, "%.*e", p - 1, d);
    decimal x;
    decimal_parse(tmp, &x);
    if (decimal_value(&x) == d) {
      *out = x;
      break;
    }
    decimal up = x, down = x;
    decimal_step(&up, +1);
    decimal_step(&down, -1);
    bool u = decimal_value(&up) == d, w = decimal_value(&down) == d;
    if (u || w) {
      if (u && w)
        *out = fabs(decimal_value(&up) - d) <= fabs(d - decimal_value(&down))
                   ? up
                   : down;
      else
        *out = u ? up : down;
      break;
    }
    *out = x;
  }
  while (out->k > 1 && out->d[out->k - 1] == '0')
    out->k--;
}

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
  int bits = radix == 16 ? 4 : radix == 8 ? 3 : 1;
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

/// Convert a validated ASCII decimal span with strtod.
static double convert_decimal(const uint16_t *p, const uint16_t *end) {
  size_t n = (size_t)(end - p);
  char stack[256];
  char *buf = n < sizeof stack ? stack : xrealloc(NULL, n + 1);
  for (size_t i = 0; i < n; i++)
    buf[i] = (char)p[i];
  buf[n] = 0;
  double d = strtod(buf, NULL);
  if (buf != stack)
    free(buf);
  return d;
}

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

static tsstr *num_to_str(double d) {
  char buf[40];
  int n = num_format(d, buf);
  return str_from_ascii(buf, (size_t)n);
}

static tsstr *to_string(tsv v) {
  if (is_error(v))
    return as_error(v)->display;
  if (is_function(v))
    return as_str(as_function(v)->source);
  if (is_str(v))
    return as_str(v);
  if (is_num(v))
    return num_to_str(to_d(v));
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
    return as_str(v)->len != 0;
  return v == TSV_TRUE || is_function(v) || is_error(v);
}

static int32_t to_int32(double d) {
  if (d >= -2147483648.0 && d <= 2147483647.0)
    return (int32_t)d; // NaN fails both comparisons and falls through
  if (!isfinite(d))
    return 0;
  double t = fmod(trunc(d), 4294967296.0);
  if (t < 0)
    t += 4294967296.0;
  return (int32_t)(uint32_t)t;
}

static double js_pow(double b, double e) {
  if (e != e)
    return NAN;
  if (e == 0)
    return 1;
  if ((b == 1 || b == -1) && isinf(e))
    return NAN;
  return pow(b, e);
}

//===----------------------------------------------------------------------===//
// Operators (compiler ABI)
//===----------------------------------------------------------------------===//

int32_t tsllvm_rt_truthy(tsv v) { return truthy(v); }

tsv tsllvm_rt_check_init(tsv v, const char *name, int64_t len) {
  if (__builtin_expect(v == TSV_HOLE, 0)) {
    const char prefix[] = "Cannot access '";
    const char suffix[] = "' before initialization";
    size_t size = sizeof prefix - 1 + (size_t)len + sizeof suffix - 1;
    char *msg = xrealloc(NULL, size);
    memcpy(msg, prefix, sizeof prefix - 1);
    memcpy(msg + sizeof prefix - 1, name, (size_t)len);
    memcpy(msg + sizeof prefix - 1 + len, suffix, sizeof suffix - 1);
    tsllvm_rt_throw_error("ReferenceError", 14, msg, size);
    free(msg);
    return TSV_EXCEPTION;
  }
  return v;
}

RT_INLINE tsv to_primitive(tsv v) {
  if (is_function(v))
    return as_function(v)->source;
  return is_error(v) ? from_str(as_error(v)->display) : v;
}

static RT_COLD tsv add_slow(tsv a, tsv b) {
  a = to_primitive(a);
  b = to_primitive(b);
  if (is_str(a) || is_str(b)) {
    tsstr *joined = str_concat(to_string(a), to_string(b));
    return joined ? from_str(joined) : TSV_EXCEPTION;
  }
  return from_d(to_number(a) + to_number(b));
}

tsv tsllvm_rt_binary_add(tsv a, tsv b) {
  if (__builtin_expect(is_num(a) && is_num(b), 1))
    return from_d(to_d(a) + to_d(b));
  return add_slow(a, b);
}

#define NUM_BINOP(name, expr)                                                  \
  tsv tsllvm_rt_binary_##name(tsv a, tsv b) {                                  \
    double x = to_number(a), y = to_number(b);                                 \
    return from_d(expr);                                                       \
  }
NUM_BINOP(sub, x - y)
NUM_BINOP(mul, x *y)
NUM_BINOP(div, x / y)
NUM_BINOP(mod, fmod(x, y))
NUM_BINOP(exp, js_pow(x, y))

#define INT_BINOP(name, expr)                                                  \
  tsv tsllvm_rt_binary_##name(tsv a, tsv b) {                                  \
    int32_t x = to_int32(to_number(a));                                        \
    int32_t y = to_int32(to_number(b));                                        \
    return from_d((double)(expr));                                             \
  }
INT_BINOP(bitand, x &y)
INT_BINOP(bitor, x | y)
INT_BINOP(bitxor, x ^ y)
INT_BINOP(shl, (int32_t)((uint32_t)x << ((uint32_t)y & 31)))
INT_BINOP(sar, x >> ((uint32_t)y & 31))
INT_BINOP(shr, (uint32_t)x >> ((uint32_t)y & 31))

/// IsLessThan: 1 true, 0 false, -1 undefined (NaN involved).
static int less_than(tsv a, tsv b) {
  a = to_primitive(a);
  b = to_primitive(b);
  if (is_str(a) && is_str(b))
    return str_cmp(as_str(a), as_str(b)) < 0;
  double x = to_number(a), y = to_number(b);
  if (x != x || y != y)
    return -1;
  return x < y;
}

tsv tsllvm_rt_binary_lt(tsv a, tsv b) {
  return from_bool(less_than(a, b) == 1);
}
tsv tsllvm_rt_binary_gt(tsv a, tsv b) {
  return from_bool(less_than(b, a) == 1);
}
tsv tsllvm_rt_binary_le(tsv a, tsv b) {
  return from_bool(less_than(b, a) == 0);
}
tsv tsllvm_rt_binary_ge(tsv a, tsv b) {
  return from_bool(less_than(a, b) == 0);
}

static bool strict_eq(tsv a, tsv b) {
  if (is_num(a) && is_num(b))
    return to_d(a) == to_d(b);
  if (is_str(a) && is_str(b))
    return str_eq(as_str(a), as_str(b));
  return a == b;
}

static bool loose_eq(tsv a, tsv b) {
  bool an = is_num(a), bn = is_num(b), as = is_str(a), bs = is_str(b);
  if ((an && bn) || (as && bs) || (!an && !as && !bn && !bs && a == b))
    return strict_eq(a, b);
  bool a_nullish = a == TSV_NULL || a == TSV_UNDEFINED;
  bool b_nullish = b == TSV_NULL || b == TSV_UNDEFINED;
  if (a_nullish || b_nullish)
    return a_nullish && b_nullish;
  bool a_object = is_function(a) || is_error(a);
  bool b_object = is_function(b) || is_error(b);
  if (a_object && b_object)
    return false; // Object identity was checked above.
  if (a_object)
    return loose_eq(to_primitive(a), b);
  if (b_object)
    return loose_eq(a, to_primitive(b));
  if (a == TSV_TRUE || a == TSV_FALSE)
    return loose_eq(from_d(a == TSV_TRUE), b);
  if (b == TSV_TRUE || b == TSV_FALSE)
    return loose_eq(a, from_d(b == TSV_TRUE));
  if ((an && bs) || (as && bn))
    return to_number(a) == to_number(b);
  return false;
}

tsv tsllvm_rt_binary_seq(tsv a, tsv b) { return from_bool(strict_eq(a, b)); }
tsv tsllvm_rt_binary_sne(tsv a, tsv b) { return from_bool(!strict_eq(a, b)); }
tsv tsllvm_rt_binary_eq(tsv a, tsv b) { return from_bool(loose_eq(a, b)); }
tsv tsllvm_rt_binary_ne(tsv a, tsv b) { return from_bool(!loose_eq(a, b)); }

tsv tsllvm_rt_unary_neg(tsv a) { return from_d(-to_number(a)); }
tsv tsllvm_rt_unary_plus(tsv a) { return is_num(a) ? a : from_d(to_number(a)); }
tsv tsllvm_rt_unary_tonumeric(tsv a) { return tsllvm_rt_unary_plus(a); }
tsv tsllvm_rt_unary_not(tsv a) { return from_bool(!truthy(a)); }
tsv tsllvm_rt_unary_bitnot(tsv a) {
  return from_d((double)~to_int32(to_number(a)));
}
tsv tsllvm_rt_unary_tostring(tsv a) { return from_str(to_string(a)); }

tsv tsllvm_rt_unary_typeof(tsv a) {
  if (is_function(a))
    return from_str(s_function());
  if (is_num(a))
    return from_str(s_number());
  if (is_str(a))
    return from_str(s_string());
  if (a == TSV_TRUE || a == TSV_FALSE)
    return from_str(s_boolean());
  if (a == TSV_NULL || is_error(a))
    return from_str(s_object());
  return from_str(s_undefined());
}

//===----------------------------------------------------------------------===//
// console.log
//
// Each call formats one line into a UTF-16 buffer (so surrogate pairs split
// across format segments rejoin), encodes it once, and writes it immediately,
// like Node.js.
//===----------------------------------------------------------------------===//

static tsv *log_args;
static uint32_t log_len, log_cap;
static uint16_t *line;
static size_t line_len, line_cap;

static void put_units(const uint16_t *u, size_t n) {
  if (line_len + n > line_cap) {
    line_cap = (line_len + n) * 2 + 64;
    line = xrealloc(line, line_cap * sizeof(uint16_t));
  }
  memcpy(line + line_len, u, n * sizeof(uint16_t));
  line_len += n;
}

static void put_unit(uint16_t c) { put_units(&c, 1); }

static void put_ascii(const char *s, size_t n) {
  for (size_t i = 0; i < n; i++)
    put_unit((uint8_t)s[i]);
}

static void put_cstr(const char *s) { put_ascii(s, strlen(s)); }
static void put_str(tsstr *s) { put_units(s->units, s->len); }

static void put_number_raw(double d) {
  char buf[40];
  put_ascii(buf, (size_t)num_format(d, buf));
}

/// util.inspect's formatNumber: like ToString but keeps the sign of -0.
static void put_number(double d) {
  if (d == 0 && signbit(d))
    put_cstr("-0");
  else
    put_number_raw(d);
}

static bool is_lone_surrogate(const uint16_t *u, uint32_t n, uint32_t i) {
  uint16_t c = u[i];
  if (c >= 0xD800 && c <= 0xDBFF)
    return !(i + 1 < n && u[i + 1] >= 0xDC00 && u[i + 1] <= 0xDFFF);
  if (c >= 0xDC00 && c <= 0xDFFF)
    return !(i > 0 && u[i - 1] >= 0xD800 && u[i - 1] <= 0xDBFF);
  return false;
}

static bool contains_ascii(tsstr *s, const char *needle) {
  size_t m = strlen(needle);
  for (uint32_t i = 0; i + m <= s->len; i++) {
    size_t j = 0;
    while (j < m && s->units[i + j] == (uint8_t)needle[j])
      j++;
    if (j == m)
      return true;
  }
  return false;
}

/// util.inspect for a string (Node's strEscape).
static void put_inspect_string(tsstr *s) {
  uint16_t quote = '\'';
  if (contains_ascii(s, "'")) {
    if (!contains_ascii(s, "\""))
      quote = '"';
    else if (!contains_ascii(s, "`") && !contains_ascii(s, "${"))
      quote = '`';
  }
  put_unit(quote);
  for (uint32_t i = 0; i < s->len; i++) {
    uint16_t c = s->units[i];
    char esc[12];
    if (c == quote || c == '\\') {
      put_unit('\\');
      put_unit(c);
    } else if (c < 0x20 || (c >= 0x7F && c <= 0x9F)) {
      switch (c) {
      case '\b':
        put_cstr("\\b");
        break;
      case '\t':
        put_cstr("\\t");
        break;
      case '\n':
        put_cstr("\\n");
        break;
      case '\f':
        put_cstr("\\f");
        break;
      case '\r':
        put_cstr("\\r");
        break;
      default:
        snprintf(esc, sizeof esc, "\\x%02X", c);
        put_cstr(esc);
      }
    } else if (is_lone_surrogate(s->units, s->len, i)) {
      snprintf(esc, sizeof esc, "\\u%04x", c);
      put_cstr(esc);
    } else {
      put_unit(c);
    }
  }
  put_unit(quote);
}

static void put_function_label(tsfunction *fn) {
  tsstr *name = as_str(fn->name);
  if (name->len) {
    put_cstr("[Function: ");
    put_str(name);
    put_unit(']');
  } else {
    put_cstr("[Function (anonymous)]");
  }
}

static void put_inspect_function(tsfunction *fn, bool show_hidden) {
  if (show_hidden && fn->ordinary)
    put_cstr("<ref *1> ");
  put_function_label(fn);
  if (!show_hidden)
    return;

  // Node exposes an ordinary function's constructor cycle in %o.
  put_cstr(fn->ordinary ? " {\n  [length]: " : " { [length]: ");
  put_number((double)fn->arity);
  put_cstr(fn->ordinary ? ",\n  [name]: " : ", [name]: ");
  put_inspect_string(as_str(fn->name));
  if (fn->ordinary)
    put_cstr(",\n  [prototype]: { [constructor]: [Circular *1] }\n}");
  else
    put_cstr(" }");
}

static void put_inspect(tsv v) {
  if (is_function(v))
    put_inspect_function(as_function(v), false);
  else if (is_num(v))
    put_number(to_d(v));
  else if (is_str(v))
    put_inspect_string(as_str(v));
  else
    put_str(to_string(v));
}

/// JSON.stringify for primitives (QuoteJSONString for strings).
static void put_json(tsv v) {
  if (is_function(v)) {
    put_str(s_undefined());
    return;
  }
  if (is_num(v)) {
    double d = to_d(v);
    if (!isfinite(d))
      put_cstr("null");
    else
      put_number_raw(d);
    return;
  }
  if (!is_str(v)) {
    put_str(to_string(v));
    return;
  }
  tsstr *s = as_str(v);
  put_unit('"');
  for (uint32_t i = 0; i < s->len; i++) {
    uint16_t c = s->units[i];
    char esc[8];
    switch (c) {
    case '"':
      put_cstr("\\\"");
      break;
    case '\\':
      put_cstr("\\\\");
      break;
    case '\b':
      put_cstr("\\b");
      break;
    case '\f':
      put_cstr("\\f");
      break;
    case '\n':
      put_cstr("\\n");
      break;
    case '\r':
      put_cstr("\\r");
      break;
    case '\t':
      put_cstr("\\t");
      break;
    default:
      if (c < 0x20 || is_lone_surrogate(s->units, s->len, i)) {
        snprintf(esc, sizeof esc, "\\u%04x", c);
        put_cstr(esc);
      } else {
        put_unit(c);
      }
    }
  }
  put_unit('"');
}

/// parseInt(string) without radix: 0x/0X selects 16, otherwise 10.
static double parse_int(tsstr *s) {
  const uint16_t *u = s->units;
  uint32_t i = 0, n = s->len;
  while (i < n && is_js_ws(u[i]))
    i++;
  bool neg = false;
  if (i < n && (u[i] == '+' || u[i] == '-'))
    neg = u[i++] == '-';
  int radix = 10;
  if (i + 1 < n && u[i] == '0' && (u[i + 1] | 0x20) == 'x') {
    radix = 16;
    i += 2;
  }
  uint32_t start = i;
  while (i < n && digit_value(u[i]) < radix)
    i++;
  if (i == start)
    return NAN;
  double d;
  if (radix == 10) {
    d = convert_decimal(u + start, u + i);
  } else {
    bool ok;
    d = parse_pow2_radix(u + start, i - start, radix, &ok);
  }
  return neg ? -d : d;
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

static void put_plain(tsv v) {
  if (is_str(v))
    put_str(as_str(v));
  else
    put_inspect(v);
}

static void emit_line(FILE *stream) {
  // UTF-16 -> UTF-8; lone surrogates become U+FFFD like Node's encoder.
  static char *bytes;
  static size_t cap;
  if (line_len * 3 + 1 > cap) {
    cap = line_len * 3 + 64;
    bytes = xrealloc(bytes, cap);
  }
  size_t k = 0;
  for (size_t i = 0; i < line_len; i++) {
    uint32_t c = line[i];
    if (c >= 0xD800 && c <= 0xDBFF && i + 1 < line_len &&
        line[i + 1] >= 0xDC00 && line[i + 1] <= 0xDFFF) {
      c = 0x10000 + ((c - 0xD800) << 10) + (line[i + 1] - 0xDC00);
      i++;
    } else if (c >= 0xD800 && c <= 0xDFFF) {
      c = 0xFFFD;
    }
    if (c < 0x80) {
      bytes[k++] = (char)c;
    } else if (c < 0x800) {
      bytes[k++] = (char)(0xC0 | (c >> 6));
      bytes[k++] = (char)(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
      bytes[k++] = (char)(0xE0 | (c >> 12));
      bytes[k++] = (char)(0x80 | ((c >> 6) & 0x3F));
      bytes[k++] = (char)(0x80 | (c & 0x3F));
    } else {
      bytes[k++] = (char)(0xF0 | (c >> 18));
      bytes[k++] = (char)(0x80 | ((c >> 12) & 0x3F));
      bytes[k++] = (char)(0x80 | ((c >> 6) & 0x3F));
      bytes[k++] = (char)(0x80 | (c & 0x3F));
    }
  }
  fwrite(bytes, 1, k, stream);
  fflush(stream);
}

void tsllvm_rt_print_begin(void) { log_len = 0; }

void tsllvm_rt_print_arg(tsv v) {
  if (log_len == log_cap) {
    log_cap = log_cap ? log_cap * 2 : 16;
    log_args = xrealloc(log_args, log_cap * sizeof(tsv));
  }
  log_args[log_len++] = v;
}

/// Node.js util.formatWithOptions for primitive arguments.
void tsllvm_rt_print_end(void) {
  line_len = 0;
  uint32_t a = 0;
  if (log_len > 1 && is_str(log_args[0])) {
    tsstr *f = as_str(log_args[0]);
    a = 1;
    uint32_t last = 0;
    for (uint32_t i = 0; i + 1 < f->len; i++) {
      if (f->units[i] != '%')
        continue;
      uint16_t c = f->units[++i];
      if (a < log_len) {
        tsv arg;
        switch (c) {
        case 's':
        case 'd':
        case 'i':
        case 'f':
        case 'j':
        case 'o':
        case 'O':
        case 'c':
          put_units(f->units + last, i - 1 - last);
          arg = log_args[a++];
          if (c == 's') {
            if (is_num(arg))
              put_number(to_d(arg));
            else
              put_str(to_string(arg));
          } else if (c == 'd') {
            put_number(to_number(arg));
          } else if (c == 'i') {
            put_number(parse_int(to_string(arg)));
          } else if (c == 'f') {
            put_number(parse_float(to_string(arg)));
          } else if (c == 'j') {
            put_json(arg);
          } else if (c == 'o' || c == 'O') {
            if (is_function(arg))
              put_inspect_function(as_function(arg), c == 'o');
            else
              put_inspect(arg);
          }
          last = i + 1;
          break;
        case '%':
          put_units(f->units + last, i - last);
          last = i + 1;
          break;
        default:
          break;
        }
      } else if (c == '%') {
        put_units(f->units + last, i - last);
        last = i + 1;
      }
    }
    put_units(f->units + last, f->len - last);
    for (; a < log_len; a++) {
      put_unit(' ');
      put_plain(log_args[a]);
    }
  } else {
    for (; a < log_len; a++) {
      if (a)
        put_unit(' ');
      put_plain(log_args[a]);
    }
  }
  put_unit('\n');
  emit_line(stdout);
}

//===----------------------------------------------------------------------===//
// Uncaught exceptions
//===----------------------------------------------------------------------===//

RT_NORETURN RT_COLD void tsllvm_rt_report_exception(void) {
  tsv value = tsllvm_rt_take_exception();
  fflush(stdout);
  line_len = 0;
  put_cstr("Uncaught ");
  if (is_function(value))
    put_inspect(value);
  else
    put_str(to_string(value));
  put_unit('\n');
  emit_line(stderr);
  exit(1);
}

//===----------------------------------------------------------------------===//
// Entry point
//===----------------------------------------------------------------------===//

extern void tsjs_main(void);

int main(void) {
  tsjs_main();
  fflush(stdout);
  return 0;
}
