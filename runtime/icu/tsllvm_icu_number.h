#ifndef TSLLVM_ICU_NUMBER_H
#define TSLLVM_ICU_NUMBER_H

#include <stdint.h>

typedef struct tsllvm_icu_number_format tsllvm_icu_number_format;

// Locale and skeleton are already negotiated, validated native inputs.
tsllvm_icu_number_format *tsllvm_icu_number_open(const char *locale,
                                                 const char *skeleton);
tsllvm_icu_number_format *tsllvm_icu_number_open_en_us(const char *skeleton);
tsllvm_icu_number_format *
tsllvm_icu_number_open_at_locale(const char *locale, const char *skeleton);
void tsllvm_icu_number_close(tsllvm_icu_number_format *format);

// Each call returns a freshly allocated, length-delimited UTF-16 buffer.
// A decimal input preserves its precision through ICU's decimal formatter.
uint16_t *tsllvm_icu_number_double(const tsllvm_icu_number_format *format,
                                   double value, int32_t *length);
uint16_t *tsllvm_icu_number_decimal(const tsllvm_icu_number_format *format,
                                    const char *decimal, int32_t size,
                                    int32_t *length);

uint16_t *tsllvm_icu_number_en_us(double value, const char *decimal,
                                  int32_t size, int32_t *length);
uint16_t *tsllvm_icu_number_with_skeleton_en_us(const char *skeleton,
                                                double value,
                                                const char *decimal,
                                                int32_t size, int32_t *length);

uint16_t *tsllvm_icu_number_at_locale(const char *locale, const char *skeleton,
                                      double value, const char *decimal,
                                      int32_t size, int32_t *length);

#endif
