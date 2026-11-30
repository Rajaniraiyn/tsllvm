#ifndef TSLLVM_ICU_NUMBER_RANGE_H
#define TSLLVM_ICU_NUMBER_RANGE_H

#include "tsllvm_icu_number_parts.h"

typedef struct {
  double number;
  const char *decimal;
  int32_t decimal_length;
} tsllvm_icu_range_endpoint;

typedef int32_t (*tsllvm_icu_number_range_fn)(
    const char *, const char *, const char *, const tsllvm_icu_range_endpoint *,
    const tsllvm_icu_range_endpoint *, int32_t, tsllvm_icu_number_part_callback,
    void *);

int32_t tsllvm_icu_number_range(const char *effective_locale,
                                const char *public_locale, const char *skeleton,
                                const tsllvm_icu_range_endpoint *start,
                                const tsllvm_icu_range_endpoint *end,
                                int32_t parts,
                                tsllvm_icu_number_part_callback append,
                                void *context);

#endif
