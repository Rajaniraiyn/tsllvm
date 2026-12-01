// Included by tsllvm_rt.c. Callers validate the decimal span for their own
// grammar before using these converters.

#ifdef TSLLVM_WITH_FAST_FLOAT
RT_HIDDEN double tsllvm_decimal_from_chars(const uint16_t *first,
                                           const uint16_t *last);
#endif

static RT_COLD double convert_decimal_slow(const uint16_t *p,
                                           const uint16_t *end) {
#ifdef TSLLVM_WITH_FAST_FLOAT
  if (RT_LINKED(TSLLVM_LINK_DECIMAL_PARSER)) {
    for (const uint16_t *q = p; q != end; ++q)
      if (*q == '.' || *q == 'e' || *q == 'E')
        return tsllvm_decimal_from_chars(p, end);
  }
#endif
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

static double convert_decimal(const uint16_t *first, const uint16_t *end) {
  const uint16_t *p = first;
  bool negative = *p == '-';
  if (negative || *p == '+')
    ++p;

  uint64_t mantissa = 0;
  int64_t power = 0;
  bool fractional = false;
  for (; p != end; ++p) {
    if (*p == '.') {
      fractional = true;
      continue;
    }
    if (*p == 'e' || *p == 'E')
      break;
    if (mantissa >= UINT64_C(100000000000000))
      return convert_decimal_slow(first, end);
    mantissa = mantissa * 10 + (*p - '0');
    power -= fractional;
  }

  if (!mantissa)
    return negative ? -0.0 : 0.0;
  if (p != end) {
    ++p;
    bool negative_power = *p == '-';
    if (negative_power || *p == '+')
      ++p;
    int64_t exponent = 0;
    while (p != end) {
      // A string of at most UINT32_MAX code units cannot supply enough
      // fractional digits to bring a larger exponent back into range.
      if (exponent > UINT32_MAX)
        return convert_decimal_slow(first, end);
      exponent = exponent * 10 + (*p++ - '0');
    }
    power += negative_power ? -exponent : exponent;
  }

  // Clinger's bound makes both operands exactly representable in binary64.
  // A single correctly rounded multiply or divide then rounds the decimal.
  static const double powers[] = {
      1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
      1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22,
  };
  if (power < -22 || power > 22)
    return convert_decimal_slow(first, end);
  double value = (double)mantissa;
  value = power < 0 ? value / powers[-power] : value * powers[power];
  return negative ? -value : value;
}
