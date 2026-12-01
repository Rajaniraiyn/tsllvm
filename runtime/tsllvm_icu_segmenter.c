#include "tsllvm_icu_segmenter.h"
#include "tsllvm_icu_locale_profile.h"
#include "tsllvm_icu_provider.h"

#include <pthread.h>
#include <unicode/ubrk.h>
#include <unicode/utf16.h>

extern const unsigned char tsllvm_icu_segmenter_locale_profile[];

static tsllvm_icu_locale_profile profile;
static pthread_once_t profile_once = PTHREAD_ONCE_INIT;

static void load_profile(void) {
  tsllvm_icu_load_locale_profile(&profile, tsllvm_icu_segmenter_locale_profile);
}

char *tsllvm_icu_resolve_segmenter_locale(const char *const *requests,
                                          size_t request_count) {
  if (!tsllvm_icu_init())
    return NULL;
  pthread_once(&profile_once, load_profile);
  return tsllvm_icu_resolve_base_locale(&profile, requests, request_count);
}

int32_t tsllvm_icu_segmenter_supports_locale(const char *tag) {
  pthread_once(&profile_once, load_profile);
  return tsllvm_icu_profile_supports(&profile, tag);
}

void *tsllvm_icu_segment_iterator_open(const char *locale, int32_t granularity,
                                       const uint16_t *text, int32_t length) {
  static const UBreakIteratorType break_types[TSLLVM_SEGMENT_COUNT] = {
      [TSLLVM_SEGMENT_GRAPHEME] = UBRK_CHARACTER,
      [TSLLVM_SEGMENT_WORD] = UBRK_WORD,
      [TSLLVM_SEGMENT_SENTENCE] = UBRK_SENTENCE,
  };
  if (granularity < 0 || granularity >= TSLLVM_SEGMENT_COUNT ||
      !tsllvm_icu_init())
    return NULL;
  UErrorCode status = U_ZERO_ERROR;
  UBreakIterator *iterator =
      ubrk_open(break_types[granularity], locale, text, length, &status);
  if (U_FAILURE(status)) {
    ubrk_close(iterator);
    return NULL;
  }
  return iterator;
}

static int32_t segment_rule_kind(UBreakIterator *iterator,
                                 int32_t granularity) {
  int32_t status = ubrk_getRuleStatus(iterator);
  // ICU's contiguous numeric, letter, kana and ideographic status ranges.
  return granularity == TSLLVM_SEGMENT_WORD && status >= UBRK_WORD_NUMBER &&
                 status < UBRK_WORD_IDEO_LIMIT
             ? TSLLVM_SEGMENT_WORD_LIKE
             : TSLLVM_SEGMENT_OTHER;
}

int32_t tsllvm_icu_segment_iterator_next(void *cursor, int32_t granularity,
                                         int32_t boundaries[2]) {
  UBreakIterator *iterator = cursor;
  boundaries[0] = ubrk_current(iterator);
  boundaries[1] = ubrk_next(iterator);
  if (boundaries[1] == UBRK_DONE)
    return TSLLVM_SEGMENT_DONE;
  return segment_rule_kind(iterator, granularity);
}

void tsllvm_icu_segment_iterator_close(void *cursor) { ubrk_close(cursor); }

int32_t tsllvm_icu_segment_containing(const char *locale, int32_t granularity,
                                      const uint16_t *text, int32_t length,
                                      int32_t index, int32_t boundaries[2]) {
  UBreakIterator *iterator =
      tsllvm_icu_segment_iterator_open(locale, granularity, text, length);
  if (!iterator)
    return TSLLVM_SEGMENT_ERROR;
  U16_SET_CP_START(text, 0, index);
  boundaries[0] = ubrk_isBoundary(iterator, index)
                      ? index
                      : ubrk_preceding(iterator, index);
  boundaries[1] = ubrk_following(iterator, index);
  int32_t kind = segment_rule_kind(iterator, granularity);
  ubrk_close(iterator);
  if (boundaries[0] < 0 || boundaries[1] <= boundaries[0] ||
      boundaries[1] > length)
    return TSLLVM_SEGMENT_ERROR;
  return kind;
}

int32_t tsllvm_icu_segment_containing_en_us(int32_t granularity,
                                            const uint16_t *text,
                                            int32_t length, int32_t index,
                                            int32_t boundaries[2]) {
  return tsllvm_icu_segment_containing("en_US", granularity, text, length,
                                       index, boundaries);
}
