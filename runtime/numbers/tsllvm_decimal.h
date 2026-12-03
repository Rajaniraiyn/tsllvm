#ifndef TSLLVM_DECIMAL_H
#define TSLLVM_DECIMAL_H

#include "../core/tsllvm_cold_path.h"
#include <stdint.h>

__attribute__((visibility("hidden"))) double
convert_decimal(const uint16_t *first, const uint16_t *end);

__attribute__((visibility("hidden"))) RT_COLD double
convert_decimal_slow(const uint16_t *first, const uint16_t *end);

#endif
