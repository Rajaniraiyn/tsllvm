#ifndef TSLLVM_ICU_FORMATTED_H
#define TSLLVM_ICU_FORMATTED_H

#include <unicode/uformattedvalue.h>

// Copy a nonempty result into caller-owned, length-delimited UTF-16.
UChar *tsllvm_icu_copy_formatted(const UFormattedValue *value, int32_t *length,
                                 UErrorCode *status);

#endif
