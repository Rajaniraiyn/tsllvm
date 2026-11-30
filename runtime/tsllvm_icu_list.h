#ifndef TSLLVM_ICU_LIST_H
#define TSLLVM_ICU_LIST_H

#include <stdint.h>

typedef struct {
  const uint16_t *units;
  int32_t length;
} tsllvm_intl_list_item;

// Formats a list of at least two strings into owned, length-delimited UTF-16.
uint16_t *tsllvm_icu_list_en_us(const tsllvm_intl_list_item *items,
                                int32_t count, int32_t options,
                                int32_t *length);

#endif
