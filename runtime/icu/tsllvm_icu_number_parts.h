#ifndef TSLLVM_ICU_NUMBER_PARTS_H
#define TSLLVM_ICU_NUMBER_PARTS_H

#include <stdint.h>

typedef int32_t (*tsllvm_icu_number_part_callback)(void *context,
                                                   const char *type,
                                                   const uint16_t *units,
                                                   int32_t length,
                                                   const char *source);

int32_t tsllvm_icu_number_parts_at_locale(
    const char *locale, const char *skeleton, double value, const char *decimal,
    int32_t size, tsllvm_icu_number_part_callback append, void *context);
int32_t tsllvm_icu_number_parts_en_us(const char *skeleton, double value,
                                      const char *decimal, int32_t size,
                                      tsllvm_icu_number_part_callback append,
                                      void *context);

#endif
