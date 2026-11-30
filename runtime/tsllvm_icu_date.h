#ifndef TSLLVM_ICU_DATE_H
#define TSLLVM_ICU_DATE_H

#include <stdint.h>

typedef struct tsllvm_icu_date_format tsllvm_icu_date_format;

// The adapter accepts an already resolved locale, time zone and ICU skeleton.
// The pattern locale is the base locale used for skeleton generation.
tsllvm_icu_date_format *
tsllvm_icu_date_open(const char *locale, const char *pattern_locale,
                     const uint16_t *zone, int32_t zone_length,
                     const uint16_t *skeleton, int32_t skeleton_length);
void tsllvm_icu_date_close(tsllvm_icu_date_format *format);
tsllvm_icu_date_format *tsllvm_icu_date_open_options(const char *locale,
                                                     const char *fields,
                                                     int32_t flags,
                                                     const uint16_t *zone,
                                                     int32_t zone_length);
void tsllvm_icu_date_normalize_spaces(uint16_t *text, int32_t length);

// Returns an owned length-delimited UTF-16 result for a TimeClipped instant.
uint16_t *tsllvm_icu_date_format_value(const tsllvm_icu_date_format *format,
                                       double milliseconds, int32_t *length);

int32_t tsllvm_icu_date_prime_default_zone(void);
uint16_t *tsllvm_icu_date_with_options(const char *locale, const char *fields,
                                       int32_t flags, const uint16_t *zone,
                                       int32_t zone_length, double milliseconds,
                                       int32_t *length);
uint16_t *tsllvm_icu_date_en_us(double milliseconds, int32_t *length);
uint16_t *tsllvm_icu_date_with_skeleton_en_us(const char *fields,
                                              const uint16_t *zone,
                                              int32_t zone_length,
                                              double milliseconds,
                                              int32_t *length);
uint16_t *tsllvm_icu_date_with_styles_en_us(int32_t styles,
                                            const uint16_t *zone,
                                            int32_t zone_length,
                                            double milliseconds,
                                            int32_t *length);
uint16_t *tsllvm_icu_date_method_en_us(double milliseconds, int32_t mode,
                                       int32_t *length);
uint16_t *tsllvm_icu_date_method_at_locale(const char *locale,
                                           double milliseconds, int32_t mode,
                                           int32_t *length);

#endif
