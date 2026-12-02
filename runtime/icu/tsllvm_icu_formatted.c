#include "tsllvm_icu_formatted.h"

#include <stdlib.h>
#include <string.h>

UChar *tsllvm_icu_copy_formatted(const UFormattedValue *value, int32_t *length,
                                 UErrorCode *status) {
  const UChar *text = ufmtval_getString(value, length, status);
  if (U_FAILURE(*status) || *length <= 0)
    return NULL;
  size_t size = (size_t)*length * sizeof *text;
  UChar *copy = malloc(size);
  if (copy)
    memcpy(copy, text, size);
  return copy;
}
