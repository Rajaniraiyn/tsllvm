// Include the small-table Ryu implementation in the runtime and console
// compiler so both use the same binary64 rounding.
static int d2s_buffered_n(double value, char *result);
static __attribute__((unused)) void d2s_buffered(double value, char *result);
static __attribute__((unused)) char *d2s(double value);
#define RYU_OPTIMIZE_SIZE
#include "ryu/d2s.c"
#undef RYU_OPTIMIZE_SIZE

/// Decimal significand digits and exponent: value = 0.d1d2...dk * 10^n.
typedef struct {
  char d[20];
  int k, n;
} decimal;

/// Extract shortest digits for a positive finite nonzero binary64 value.
/// Ryu emits D[.DDD]E[-]X without a terminating NUL.
static void shortest_decimal(double d, decimal *out) {
  char scientific[25];
  const char *end = scientific + d2s_buffered_n(d, scientific);
  const char *p = scientific;
  int digits = 0;
  for (; *p != 'E'; ++p) {
    if (*p != '.')
      out->d[digits++] = *p;
  }
  ++p;
  bool negative = *p == '-';
  if (negative)
    ++p;
  int exponent = 0;
  for (; p < end; ++p)
    exponent = exponent * 10 + (*p - '0');

  out->k = digits;
  out->n = 1 + (negative ? -exponent : exponent);
}
