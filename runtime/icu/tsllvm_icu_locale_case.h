#ifndef TSLLVM_ICU_LOCALE_CASE_H
#define TSLLVM_ICU_LOCALE_CASE_H

#include <stdint.h>

uint16_t *tsllvm_icu_locale_case(const char *tag, const uint16_t *text,
                                 int32_t length, int32_t *output_length);

#endif
