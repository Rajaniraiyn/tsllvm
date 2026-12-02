#ifndef TSLLVM_ICU_NUMBER_FIELDS_H
#define TSLLVM_ICU_NUMBER_FIELDS_H

#include "tsllvm_icu_number_parts.h"

#include <stdbool.h>
#include <unicode/uformattedvalue.h>

bool tsllvm_icu_number_fields(const UFormattedValue *formatted,
                              const char *skeleton, bool nan, bool range,
                              tsllvm_icu_number_part_callback append,
                              void *context, UErrorCode *status);

#endif
