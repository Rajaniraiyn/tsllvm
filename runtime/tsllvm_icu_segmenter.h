#ifndef TSLLVM_ICU_SEGMENTER_H
#define TSLLVM_ICU_SEGMENTER_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
  TSLLVM_SEGMENT_GRAPHEME,
  TSLLVM_SEGMENT_WORD,
  TSLLVM_SEGMENT_SENTENCE,
  TSLLVM_SEGMENT_COUNT,
} tsllvm_segment_granularity;

typedef enum {
  TSLLVM_SEGMENT_ERROR,
  TSLLVM_SEGMENT_OTHER,
  TSLLVM_SEGMENT_WORD_LIKE,
  TSLLVM_SEGMENT_DONE,
} tsllvm_segment_result;

// Writes inclusive start and exclusive end UTF-16 offsets. Returns zero
// on ICU failure. The caller supplies an index within the input.
int32_t tsllvm_icu_segment_containing_en_us(int32_t granularity,
                                            const uint16_t *text,
                                            int32_t length, int32_t index,
                                            int32_t boundaries[2]);
int32_t tsllvm_icu_segment_containing(const char *locale, int32_t granularity,
                                      const uint16_t *text, int32_t length,
                                      int32_t index, int32_t boundaries[2]);
char *tsllvm_icu_resolve_segmenter_locale(const char *const *requests,
                                          size_t request_count);
int32_t tsllvm_icu_segmenter_supports_locale(const char *tag);

// A cursor borrows the immutable UTF-16 input until closed.
void *tsllvm_icu_segment_iterator_open(const char *locale, int32_t granularity,
                                       const uint16_t *text, int32_t length);
int32_t tsllvm_icu_segment_iterator_next(void *cursor, int32_t granularity,
                                         int32_t boundaries[2]);
void tsllvm_icu_segment_iterator_close(void *cursor);

#endif
