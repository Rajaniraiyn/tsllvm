#ifndef TSLLVM_ICU_DATE_RANGE_H
#define TSLLVM_ICU_DATE_RANGE_H

#include "tsllvm_icu_date_parts.h"

typedef int32_t (*tsllvm_icu_date_range_fn)(const char *, const char *, int32_t,
                                            const uint16_t *, int32_t, double,
                                            double, int32_t,
                                            tsllvm_icu_date_part_callback,
                                            void *);

int32_t tsllvm_icu_date_range(const char *locale, const char *fields,
                              int32_t flags, const uint16_t *zone,
                              int32_t zone_length, double start, double end,
                              int32_t parts,
                              tsllvm_icu_date_part_callback append,
                              void *context);

#endif
