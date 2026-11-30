#include "tsllvm_icu_segmenter.h"
#include "tsllvm_icu_provider.h"

#include <unicode/ubrk.h>
#include <unicode/utf16.h>

int32_t tsllvm_icu_segment_containing_en_us(int32_t granularity,
                                            const uint16_t *text,
                                            int32_t length, int32_t index,
                                            int32_t boundaries[2]) {
  static const UBreakIteratorType break_types[TSLLVM_SEGMENT_COUNT] = {
      [TSLLVM_SEGMENT_GRAPHEME] = UBRK_CHARACTER,
      [TSLLVM_SEGMENT_WORD] = UBRK_WORD,
      [TSLLVM_SEGMENT_SENTENCE] = UBRK_SENTENCE,
  };
  if (granularity < 0 || granularity >= TSLLVM_SEGMENT_COUNT ||
      !tsllvm_icu_init())
    return TSLLVM_SEGMENT_ERROR;
  UErrorCode status = U_ZERO_ERROR;
  UBreakIterator *iterator =
      ubrk_open(break_types[granularity], "en_US", text, length, &status);
  if (U_FAILURE(status)) {
    ubrk_close(iterator);
    return TSLLVM_SEGMENT_ERROR;
  }
  U16_SET_CP_START(text, 0, index);
  boundaries[0] = ubrk_isBoundary(iterator, index)
                      ? index
                      : ubrk_preceding(iterator, index);
  boundaries[1] = ubrk_following(iterator, index);
  int32_t rule_status = ubrk_getRuleStatus(iterator);
  ubrk_close(iterator);
  if (boundaries[0] < 0 || boundaries[1] <= boundaries[0] ||
      boundaries[1] > length)
    return TSLLVM_SEGMENT_ERROR;
  // ICU's contiguous numeric, letter, kana and ideographic status ranges.
  if (granularity == TSLLVM_SEGMENT_WORD && rule_status >= UBRK_WORD_NUMBER &&
      rule_status < UBRK_WORD_IDEO_LIMIT)
    return TSLLVM_SEGMENT_WORD_LIKE;
  return TSLLVM_SEGMENT_OTHER;
}
