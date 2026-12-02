#ifndef TSLLVM_ICU_DATE_PARTS_H
#define TSLLVM_ICU_DATE_PARTS_H

#include "tsllvm_icu_date.h"

typedef int32_t (*tsllvm_icu_date_part_callback)(void *context,
                                                 const char *type,
                                                 const uint16_t *units,
                                                 int32_t length,
                                                 const char *source);

typedef int32_t (*tsllvm_icu_date_parts_fn)(const char *, const char *, int32_t,
                                            const uint16_t *, int32_t, double,
                                            tsllvm_icu_date_part_callback,
                                            void *);

const char *tsllvm_icu_date_field_name(int32_t field);
int32_t tsllvm_icu_date_emit_parts(tsllvm_icu_date_format *format,
                                   double milliseconds,
                                   tsllvm_icu_date_part_callback append,
                                   void *context, const char *source);

int32_t tsllvm_icu_date_parts(const char *locale, const char *fields,
                              int32_t flags, const uint16_t *zone,
                              int32_t zone_length, double milliseconds,
                              tsllvm_icu_date_part_callback append,
                              void *context);

#endif
