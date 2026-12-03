#ifndef TSLLVM_ICU_BUFFER_H
#define TSLLVM_ICU_BUFFER_H

#include <stdbool.h>
#include <stdint.h>
#include <unicode/utypes.h>

// A zero-capacity ICU call can succeed for an empty result or report the
// required size as overflow.
static inline bool tsllvm_icu_preflight_ok(UErrorCode status) {
  return U_SUCCESS(status) || status == U_BUFFER_OVERFLOW_ERROR;
}

// A fixed buffer can lack room for either the text or its terminator.
static inline bool tsllvm_icu_needs_larger_buffer(UErrorCode status) {
  return status == U_BUFFER_OVERFLOW_ERROR ||
         status == U_STRING_NOT_TERMINATED_WARNING;
}

// ICU's buffer capacity includes room for the terminator and fits in int32_t.
static inline int32_t tsllvm_icu_terminated_capacity(int32_t length) {
  return length >= 0 && length < INT32_MAX ? length + 1 : 0;
}

// Use this for APIs that require a nonempty result from an overflow probe.
static inline int32_t tsllvm_icu_preflight_capacity(UErrorCode status,
                                                    int32_t length) {
  return status == U_BUFFER_OVERFLOW_ERROR && length > 0
             ? tsllvm_icu_terminated_capacity(length)
             : 0;
}

#endif
