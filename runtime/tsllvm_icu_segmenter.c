#include "tsllvm_icu_segmenter.h"
#include "tsllvm_icu_provider.h"

#include <unicode/ubrk.h>
#include <unicode/utf16.h>

int32_t tsllvm_icu_segment_containing_en_us(const uint16_t *text,
                                            int32_t length, int32_t index,
                                            int32_t boundaries[2]) {
  if (!tsllvm_icu_init())
    return 0;
  UErrorCode status = U_ZERO_ERROR;
  UBreakIterator *iterator =
      ubrk_open(UBRK_CHARACTER, "en_US", text, length, &status);
  if (U_FAILURE(status)) {
    ubrk_close(iterator);
    return 0;
  }
  U16_SET_CP_START(text, 0, index);
  boundaries[0] = ubrk_isBoundary(iterator, index)
                      ? index
                      : ubrk_preceding(iterator, index);
  boundaries[1] = ubrk_following(iterator, index);
  ubrk_close(iterator);
  return boundaries[0] >= 0 && boundaries[1] > boundaries[0] &&
         boundaries[1] <= length;
}
