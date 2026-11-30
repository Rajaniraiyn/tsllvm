RT_INLINE int32_t to_int32_wide(double value) {
  uint64_t bits;
  memcpy(&bits, &value, sizeof(bits));
  // Any binary64 magnitude below 2^63 truncates to a valid int64_t.
  // Taking its low bits implements modulo 2^32 for either sign.
  if ((bits & UINT64_C(0x7fffffffffffffff)) < UINT64_C(0x43e0000000000000))
    return (int32_t)(uint32_t)(int64_t)value;
  return to_int32_slow(value);
}

__attribute__((const)) int32_t tsllvm_rt_number_to_int32(double value) {
  return to_int32_wide(value);
}

#define BITWISE_BINOP(name, expr)                                              \
  RT_INLINE double bitwise_##name(double a, double b, bool wide) {             \
    int32_t x = wide ? to_int32_wide(a) : to_int32(a);                         \
    int32_t y = wide ? to_int32_wide(b) : to_int32(b);                         \
    return (double)(expr);                                                     \
  }                                                                            \
  NUMERIC_BINOP(name, bitwise_##name(x, y, false))                             \
  tsv tsllvm_rt_binary_##name##_wide(tsv a, tsv b) {                           \
    if (is_num(a) && is_num(b))                                                \
      return from_d(bitwise_##name(to_d(a), to_d(b), true));                   \
    return numeric_##name##_slow(a, b);                                        \
  }

BITWISE_BINOP(bitand, x &y)
BITWISE_BINOP(bitor, x | y)
BITWISE_BINOP(bitxor, x ^ y)
BITWISE_BINOP(shl, (int32_t)((uint32_t)x << ((uint32_t)y & 31)))
BITWISE_BINOP(sar, x >> ((uint32_t)y & 31))
BITWISE_BINOP(shr, (uint32_t)x >> ((uint32_t)y & 31))

#undef BITWISE_BINOP
