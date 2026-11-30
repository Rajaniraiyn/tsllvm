#ifndef TSLLVM_ICU_DATE_INFO_H
#define TSLLVM_ICU_DATE_INFO_H

#include <stdint.h>

typedef enum {
  TSLLVM_DATE_OPTION_STRING,
  TSLLVM_DATE_OPTION_NUMBER,
  TSLLVM_DATE_OPTION_BOOLEAN,
  TSLLVM_DATE_OPTION_UNDEFINED
} tsllvm_icu_date_option_kind;

typedef void (*tsllvm_icu_date_option_callback)(void *, const char *,
                                                tsllvm_icu_date_option_kind,
                                                const uint16_t *,
                                                int32_t length, int32_t number);

typedef int32_t (*tsllvm_icu_date_describe_fn)(
    const char *, const char *, const char *, int32_t, const uint16_t *,
    int32_t, int32_t, tsllvm_icu_date_option_callback, void *);

int32_t tsllvm_icu_date_describe(const char *locale, const char *public_locale,
                                 const char *fields, int32_t flags,
                                 const uint16_t *zone, int32_t zone_length,
                                 int32_t hour_override,
                                 tsllvm_icu_date_option_callback append,
                                 void *context);

#endif
