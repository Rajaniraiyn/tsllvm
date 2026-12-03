// The slow path uses runtime scratch allocation and the optional fast_float
// provider.
#ifdef TSLLVM_WITH_FAST_FLOAT
RT_HIDDEN double tsllvm_decimal_from_chars(const uint16_t *first,
                                           const uint16_t *last);
#endif

RT_COLD double convert_decimal_slow(const uint16_t *p, const uint16_t *end) {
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
