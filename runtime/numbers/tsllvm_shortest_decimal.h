#ifndef TSLLVM_SHORTEST_DECIMAL_H
#define TSLLVM_SHORTEST_DECIMAL_H

#include <stdint.h>

// Decimal significand digits and exponent: value = 0.d1d2...dk * 10^n.
typedef struct {
  char d[20];
  int k, n;
} decimal;

__attribute__((visibility("hidden"))) int format_safe_integer(uint64_t value,
                                                              char *out);
__attribute__((visibility("hidden"))) void shortest_decimal(double value,
                                                            decimal *out);

#endif
