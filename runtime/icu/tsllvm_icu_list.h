#ifndef TSLLVM_ICU_LIST_H
#define TSLLVM_ICU_LIST_H

#include <stdint.h>

typedef struct {
  const uint16_t *units;
  int32_t length;
} tsllvm_intl_list_item;

typedef int32_t (*tsllvm_intl_list_part)(void *result, const uint16_t *units,
                                         int32_t length, int32_t element);

// Formats a list of at least two strings into owned, length-delimited UTF-16.
uint16_t *tsllvm_icu_list_en_us(const tsllvm_intl_list_item *items,
                                int32_t count, int32_t options,
                                int32_t *length);
uint16_t *tsllvm_icu_list_at_locale(const char *locale,
                                    const tsllvm_intl_list_item *items,
                                    int32_t count, int32_t options,
                                    int32_t *length);

// Calls add_part in output order. String units remain valid during the call.
int32_t tsllvm_icu_list_parts_en_us(const tsllvm_intl_list_item *items,
                                    int32_t count, int32_t options,
                                    tsllvm_intl_list_part add_part,
                                    void *result);
int32_t tsllvm_icu_list_parts_at_locale(const char *locale,
                                        const tsllvm_intl_list_item *items,
                                        int32_t count, int32_t options,
                                        tsllvm_intl_list_part add_part,
                                        void *result);

#endif
