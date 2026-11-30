#ifndef TSLLVM_ICU_RELATIVE_H
#define TSLLVM_ICU_RELATIVE_H

#include <stdint.h>

typedef enum {
  TSLLVM_REL_SECOND,
  TSLLVM_REL_MINUTE,
  TSLLVM_REL_HOUR,
  TSLLVM_REL_DAY,
  TSLLVM_REL_WEEK,
  TSLLVM_REL_MONTH,
  TSLLVM_REL_QUARTER,
  TSLLVM_REL_YEAR,
  TSLLVM_REL_UNIT_COUNT,
} tsllvm_relative_unit;

typedef enum {
  TSLLVM_REL_PART_LITERAL,
  TSLLVM_REL_PART_INTEGER,
  TSLLVM_REL_PART_GROUP,
  TSLLVM_REL_PART_DECIMAL,
  TSLLVM_REL_PART_FRACTION,
} tsllvm_relative_part;
typedef int32_t (*tsllvm_icu_relative_part_callback)(void *context,
                                                     int32_t part,
                                                     const uint16_t *units,
                                                     int32_t length);

// Returns owned length-delimited UTF-16 output, or NULL on ICU failure.
uint16_t *tsllvm_icu_relative_en_us(double value, int32_t unit, int32_t options,
                                    int32_t *length);
uint16_t *tsllvm_icu_relative_at_locale(const char *locale, double value,
                                        int32_t unit, int32_t options,
                                        int32_t *length);
int32_t tsllvm_icu_relative_parts_at_locale(
    const char *locale, double value, int32_t unit, int32_t options,
    tsllvm_icu_relative_part_callback append, void *context);
int32_t
tsllvm_icu_relative_parts_en_us(double value, int32_t unit, int32_t options,
                                tsllvm_icu_relative_part_callback append,
                                void *context);

char *tsllvm_icu_relative_numbering_system(const char *locale);

#endif
