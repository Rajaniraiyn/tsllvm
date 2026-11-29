// tsllvm runtime (M1): primitive values, strings, operators, console.log.
//
// Semantics follow ECMA-262 for the abstract operations used here
// (ToNumber, ToString, ToBoolean, ToInt32, IsLessThan, IsLooselyEqual, ...)
// restricted to primitive values; objects arrive in a later milestone.
// console.log follows Node.js util.format for primitive arguments.
//
// Memory: strings are never freed yet. Reference counting lands in M3.

#include "tsllvm_rt.h"

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RT_INLINE static inline __attribute__((always_inline))
#define RT_NORETURN __attribute__((noreturn))

//===----------------------------------------------------------------------===//
// Encoding
//===----------------------------------------------------------------------===//

RT_INLINE bool is_num(tsv v) { return v < TSV_TAG_SPECIAL; }
RT_INLINE bool is_str(tsv v) { return (v & TSV_TAG_MASK) == TSV_TAG_STRING; }

RT_INLINE double to_d(tsv v) {
  double d;
  memcpy(&d, &v, sizeof d);
  return d;
}

RT_INLINE tsv from_d(double d) {
  if (d != d)
    return TSV_CANONICAL_NAN;
  tsv v;
  memcpy(&v, &d, sizeof v);
  return v;
}

RT_INLINE tsstr *as_str(tsv v) {
  return (tsstr *)(uintptr_t)(v & TSV_PAYLOAD_MASK);
}
RT_INLINE tsv from_str(tsstr *s) {
  return TSV_TAG_STRING | (uint64_t)(uintptr_t)s;
}
RT_INLINE tsv from_bool(bool b) { return b ? TSV_TRUE : TSV_FALSE; }

//===----------------------------------------------------------------------===//
// Output (buffered stdout) and fatal errors
//===----------------------------------------------------------------------===//

static char out_buf[1 << 16];
static size_t out_len;

static void out_flush(void) {
  if (out_len) {
    fwrite(out_buf, 1, out_len, stdout);
    out_len = 0;
  }
  fflush(stdout);
}

static void out_bytes(const char *p, size_t n) {
  if (n > sizeof out_buf - out_len) {
    out_flush();
    if (n > sizeof out_buf) {
      fwrite(p, 1, n, stdout);
      return;
    }
  }
  memcpy(out_buf + out_len, p, n);
  out_len += n;
}

static void out_cstr(const char *s) { out_bytes(s, strlen(s)); }

static void out_utf16(const uint16_t *u, uint32_t n) {
  char tmp[4];
  for (uint32_t i = 0; i < n; i++) {
    uint32_t c = u[i];
    if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n && u[i + 1] >= 0xDC00 &&
        u[i + 1] <= 0xDFFF) {
      c = 0x10000 + ((c - 0xD800) << 10) + (u[i + 1] - 0xDC00);
      i++;
    } else if (c >= 0xD800 && c <= 0xDFFF) {
      c = 0xFFFD; // lone surrogate
    }
    if (c < 0x80) {
      tmp[0] = (char)c;
      out_bytes(tmp, 1);
    } else if (c < 0x800) {
      tmp[0] = (char)(0xC0 | (c >> 6));
      tmp[1] = (char)(0x80 | (c & 0x3F));
      out_bytes(tmp, 2);
    } else if (c < 0x10000) {
      tmp[0] = (char)(0xE0 | (c >> 12));
      tmp[1] = (char)(0x80 | ((c >> 6) & 0x3F));
      tmp[2] = (char)(0x80 | (c & 0x3F));
      out_bytes(tmp, 3);
    } else {
      tmp[0] = (char)(0xF0 | (c >> 18));
      tmp[1] = (char)(0x80 | ((c >> 12) & 0x3F));
      tmp[2] = (char)(0x80 | ((c >> 6) & 0x3F));
      tmp[3] = (char)(0x80 | (c & 0x3F));
      out_bytes(tmp, 4);
    }
  }
}

RT_NORETURN void tsllvm_rt_throw_error(const char *kind, int64_t klen,
                                       const char *msg, int64_t mlen) {
  out_flush();
  fprintf(stderr, "Uncaught %.*s: %.*s\n", (int)klen, kind, (int)mlen, msg);
  exit(1);
}

static RT_NORETURN void fatal_oom(void) {
  out_flush();
  fputs("FATAL: out of memory\n", stderr);
  abort();
}

//===----------------------------------------------------------------------===//
// Strings
//===----------------------------------------------------------------------===//

static tsstr *str_alloc(uint32_t len) {
  tsstr *s = malloc(sizeof(tsstr) + (size_t)len * sizeof(uint16_t));
  if (!s)
    fatal_oom();
  s->len = len;
  s->hash = 0;
  return s;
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

static tsstr *str_concat(tsstr *a, tsstr *b) {
  if (a->len == 0)
    return b;
  if (b->len == 0)
    return a;
  uint64_t len = (uint64_t)a->len + b->len;
  if (len > (1u << 30) - 1) // V8's max string length is ~2^29..2^30
    tsllvm_rt_throw_error("RangeError", 10, "Invalid string length", 21);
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

//===----------------------------------------------------------------------===//
// Numbers
//===----------------------------------------------------------------------===//

/// Number::toString(10) (ECMA-262 6.1.6.1.20). Writes ASCII to out (>= 32
/// bytes).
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
  // Shortest round-tripping digits. The correctly rounded p-digit decimal is
  // the closest one, so the first p that round-trips gives the spec's s.
  char tmp[40];
  for (int p = 1; p <= 17; p++) {
    snprintf(tmp, sizeof tmp, "%.*e", p - 1, d);
    if (strtod(tmp, NULL) == d)
      break;
  }
  char digits[24];
  int k = 0;
  const char *c = tmp;
  digits[k++] = *c++;
  if (*c == '.') {
    c++;
    while (*c != 'e')
      digits[k++] = *c++;
  }
  int e = atoi(c + 1);
  while (k > 1 && digits[k - 1] == '0')
    k--;
  int n = e + 1;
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

/// Parse digits in `radix` exactly (via 128-bit accumulation, then rounding
/// through strtod for decimal-free cases is not needed: binary radices are
/// exact up to 2^64, beyond that we fall back to repeated multiply).
static double parse_radix(const uint16_t *u, uint32_t n, int radix, bool *ok) {
  *ok = n > 0;
  unsigned __int128 acc = 0;
  bool big = false;
  double dacc = 0;
  for (uint32_t i = 0; i < n; i++) {
    int dv = digit_value(u[i]);
    if (dv >= radix) {
      *ok = false;
      return NAN;
    }
    if (!big) {
      acc = acc * (unsigned)radix + (unsigned)dv;
      if (acc >> 100) {
        big = true;
        dacc = (double)acc;
      }
    } else {
      dacc = dacc * radix + dv;
    }
  }
  return big ? dacc : (double)acc;
}

/// StringToNumber (ECMA-262 7.1.4.1.1).
static double str_to_num(tsstr *s) {
  const uint16_t *u = s->units;
  uint32_t b = 0, e = s->len;
  while (b < e && is_js_ws(u[b]))
    b++;
  while (e > b && is_js_ws(u[e - 1]))
    e--;
  if (b == e)
    return 0;
  uint32_t n = e - b;
  u += b;
  if (n > 2 && u[0] == '0') {
    int radix = (u[1] | 0x20) == 'x'   ? 16
                : (u[1] | 0x20) == 'o' ? 8
                : (u[1] | 0x20) == 'b' ? 2
                                       : 0;
    if (radix) {
      bool ok;
      double d = parse_radix(u + 2, n - 2, radix, &ok);
      return ok ? d : NAN;
    }
  }
  // StrDecimalLiteral: [+-] (Infinity | digits [. digits] [exp] | . digits
  // [exp])
  char buf[512];
  if (n >= sizeof buf) {
    // Very long numerals: validate and copy into a heap buffer.
    char *heap = malloc(n + 1);
    if (!heap)
      fatal_oom();
    for (uint32_t i = 0; i < n; i++) {
      if (u[i] > 0x7F) {
        free(heap);
        return NAN;
      }
      heap[i] = (char)u[i];
    }
    heap[n] = 0;
    char *end;
    double d = strtod(heap, &end);
    bool full = *end == 0 && strpbrk(heap, "xXnNiI") == NULL;
    free(heap);
    return full ? d : NAN;
  }
  for (uint32_t i = 0; i < n; i++) {
    if (u[i] > 0x7F)
      return NAN;
    buf[i] = (char)u[i];
  }
  buf[n] = 0;
  const char *p = buf;
  bool neg = false;
  if (*p == '+' || *p == '-')
    neg = *p++ == '-';
  if (strcmp(p, "Infinity") == 0)
    return neg ? -INFINITY : INFINITY;
  const char *q = p;
  size_t int_digits = 0, frac_digits = 0;
  while (*q >= '0' && *q <= '9')
    q++, int_digits++;
  if (*q == '.') {
    q++;
    while (*q >= '0' && *q <= '9')
      q++, frac_digits++;
  }
  if (int_digits + frac_digits == 0)
    return NAN;
  if (*q == 'e' || *q == 'E') {
    q++;
    if (*q == '+' || *q == '-')
      q++;
    if (!(*q >= '0' && *q <= '9'))
      return NAN;
    while (*q >= '0' && *q <= '9')
      q++;
  }
  if (*q != 0)
    return NAN;
  return strtod(buf, NULL);
}

RT_INLINE double to_number(tsv v) {
  if (is_num(v))
    return to_d(v);
  if (is_str(v))
    return str_to_num(as_str(v));
  switch (v) {
  case TSV_UNDEFINED:
    return NAN;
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
  return v == TSV_TRUE;
}

static int32_t to_int32(double d) {
  if (!isfinite(d) || d == 0)
    return 0;
  if (d >= -2147483648.0 && d <= 2147483647.0)
    return (int32_t)d;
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
    char msg[600];
    int n =
        snprintf(msg, sizeof msg, "Cannot access '%.*s' before initialization",
                 (int)(len > 500 ? 500 : len), name);
    tsllvm_rt_throw_error("ReferenceError", 14, msg, n);
  }
  return v;
}

tsv tsllvm_rt_binary_add(tsv a, tsv b) {
  if (__builtin_expect(is_num(a) && is_num(b), 1))
    return from_d(to_d(a) + to_d(b));
  if (is_str(a) || is_str(b))
    return from_str(str_concat(to_string(a), to_string(b)));
  return from_d(to_number(a) + to_number(b));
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
  if (is_num(a))
    return from_str(s_number());
  if (is_str(a))
    return from_str(s_string());
  if (a == TSV_TRUE || a == TSV_FALSE)
    return from_str(s_boolean());
  if (a == TSV_NULL)
    return from_str(s_object());
  return from_str(s_undefined());
}

//===----------------------------------------------------------------------===//
// console.log (Node.js util.format for primitives)
//===----------------------------------------------------------------------===//

static tsv *log_args;
static uint32_t log_len, log_cap;

void tsllvm_rt_print_begin(void) { log_len = 0; }

void tsllvm_rt_print_arg(tsv v) {
  if (log_len == log_cap) {
    log_cap = log_cap ? log_cap * 2 : 16;
    log_args = realloc(log_args, log_cap * sizeof(tsv));
    if (!log_args)
      fatal_oom();
  }
  log_args[log_len++] = v;
}

/// util.inspect's formatNumber: like ToString but keeps the sign of -0.
static void out_number(double d) {
  if (d == 0 && signbit(d)) {
    out_cstr("-0");
    return;
  }
  char buf[40];
  out_bytes(buf, (size_t)num_format(d, buf));
}

/// util.inspect for a string: quoted, with escapes for control characters.
static void out_inspect_string(tsstr *s) {
  bool has_single = false, has_double = false, has_backtick = false;
  for (uint32_t i = 0; i < s->len; i++) {
    has_single |= s->units[i] == '\'';
    has_double |= s->units[i] == '"';
    has_backtick |= s->units[i] == '`';
  }
  char q = '\'';
  if (has_single) {
    if (!has_double)
      q = '"';
    else if (!has_backtick)
      q = '`';
  }
  out_bytes(&q, 1);
  for (uint32_t i = 0; i < s->len; i++) {
    uint16_t c = s->units[i];
    char esc[8];
    if (c == (uint16_t)q || c == '\\') {
      esc[0] = '\\';
      esc[1] = (char)c;
      out_bytes(esc, 2);
    } else if (c == '\n') {
      out_cstr("\\n");
    } else if (c == '\t') {
      out_cstr("\\t");
    } else if (c == '\r') {
      out_cstr("\\r");
    } else if (c == '\b') {
      out_cstr("\\b");
    } else if (c == '\f') {
      out_cstr("\\f");
    } else if (c == '\v') {
      out_cstr("\\v");
    } else if (c < 0x20 || c == 0x7F) {
      snprintf(esc, sizeof esc, "\\x%02X", c);
      out_cstr(esc);
    } else {
      out_utf16(&c, 1);
    }
  }
  out_bytes(&q, 1);
}

static void out_inspect(tsv v) {
  if (is_num(v)) {
    out_number(to_d(v));
  } else if (is_str(v)) {
    out_inspect_string(as_str(v));
  } else {
    tsstr *s = to_string(v);
    out_utf16(s->units, s->len);
  }
}

static void out_json(tsv v) {
  if (is_num(v)) {
    double d = to_d(v);
    if (!isfinite(d))
      out_cstr("null");
    else {
      char buf[40];
      out_bytes(buf, (size_t)num_format(d, buf));
    }
  } else if (is_str(v)) {
    tsstr *s = as_str(v);
    out_cstr("\"");
    for (uint32_t i = 0; i < s->len; i++) {
      uint16_t c = s->units[i];
      char esc[8];
      switch (c) {
      case '"':
        out_cstr("\\\"");
        break;
      case '\\':
        out_cstr("\\\\");
        break;
      case '\b':
        out_cstr("\\b");
        break;
      case '\f':
        out_cstr("\\f");
        break;
      case '\n':
        out_cstr("\\n");
        break;
      case '\r':
        out_cstr("\\r");
        break;
      case '\t':
        out_cstr("\\t");
        break;
      default:
        if (c < 0x20 ||
            (c >= 0xD800 && c <= 0xDFFF &&
             !(c <= 0xDBFF && i + 1 < s->len && s->units[i + 1] >= 0xDC00 &&
               s->units[i + 1] <= 0xDFFF) &&
             !(c >= 0xDC00 && i > 0 && s->units[i - 1] >= 0xD800 &&
               s->units[i - 1] <= 0xDBFF))) {
          snprintf(esc, sizeof esc, "\\u%04x", c);
          out_cstr(esc);
        } else {
          out_utf16(&c, 1);
        }
      }
    }
    out_cstr("\"");
  } else {
    tsstr *s = to_string(v);
    out_utf16(s->units, s->len);
  }
}

/// parseInt(string) with radix detection (only 0x/0X prefix).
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
    // Decimal digits: round correctly via strtod.
    char *buf = malloc(i - start + 1);
    if (!buf)
      fatal_oom();
    for (uint32_t j = start; j < i; j++)
      buf[j - start] = (char)u[j];
    buf[i - start] = 0;
    d = strtod(buf, NULL);
    free(buf);
  } else {
    bool ok;
    d = parse_radix(u + start, i - start, radix, &ok);
  }
  return neg ? -d : d;
}

/// parseFloat(string): longest StrDecimalLiteral prefix.
static double parse_float(tsstr *s) {
  const uint16_t *u = s->units;
  uint32_t i = 0, n = s->len;
  while (i < n && is_js_ws(u[i]))
    i++;
  char buf[512];
  uint32_t k = 0;
  while (i < n && k + 1 < sizeof buf && u[i] < 0x80)
    buf[k++] = (char)u[i++];
  buf[k] = 0;
  const char *p = buf;
  bool neg = false;
  if (*p == '+' || *p == '-')
    neg = *p++ == '-';
  if (strncmp(p, "Infinity", 8) == 0)
    return neg ? -INFINITY : INFINITY;
  const char *q = p;
  bool digits = false;
  while (*q >= '0' && *q <= '9')
    q++, digits = true;
  if (*q == '.') {
    q++;
    while (*q >= '0' && *q <= '9')
      q++, digits = true;
  }
  if (!digits)
    return NAN;
  if (*q == 'e' || *q == 'E') {
    const char *r = q + 1;
    if (*r == '+' || *r == '-')
      r++;
    if (*r >= '0' && *r <= '9') {
      while (*r >= '0' && *r <= '9')
        r++;
      q = r;
    }
  }
  char saved = *q;
  *(char *)q = 0;
  double d = strtod(buf, NULL);
  *(char *)q = saved;
  return d;
}

static void out_value_plain(tsv v) {
  if (is_str(v)) {
    tsstr *s = as_str(v);
    out_utf16(s->units, s->len);
  } else {
    out_inspect(v);
  }
}

void tsllvm_rt_print_end(void) {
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
          out_utf16(f->units + last, i - 1 - last);
          arg = log_args[a++];
          if (c == 's') {
            if (is_num(arg))
              out_number(to_d(arg));
            else {
              tsstr *s = to_string(arg);
              out_utf16(s->units, s->len);
            }
          } else if (c == 'd') {
            out_number(to_number(arg));
          } else if (c == 'i') {
            out_number(parse_int(to_string(arg)));
          } else if (c == 'f') {
            out_number(parse_float(to_string(arg)));
          } else if (c == 'j') {
            out_json(arg);
          } else if (c == 'o' || c == 'O') {
            out_inspect(arg);
          }
          last = i + 1;
          break;
        case '%':
          out_utf16(f->units + last, i - last);
          last = i + 1;
          break;
        default:
          break;
        }
      } else if (c == '%') {
        out_utf16(f->units + last, i - last);
        last = i + 1;
      }
    }
    out_utf16(f->units + last, f->len - last);
    for (; a < log_len; a++) {
      out_cstr(" ");
      out_value_plain(log_args[a]);
    }
  } else {
    for (; a < log_len; a++) {
      if (a)
        out_cstr(" ");
      out_value_plain(log_args[a]);
    }
  }
  out_cstr("\n");
}

//===----------------------------------------------------------------------===//
// Entry point
//===----------------------------------------------------------------------===//

extern void tsjs_main(void);

int main(void) {
  tsjs_main();
  out_flush();
  return 0;
}
