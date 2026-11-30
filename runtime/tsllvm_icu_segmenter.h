#ifndef TSLLVM_ICU_SEGMENTER_H
#define TSLLVM_ICU_SEGMENTER_H

#include <stdint.h>

// Writes inclusive start and exclusive end UTF-16 offsets. Returns zero
// on ICU failure. The caller supplies an index within the input.
int32_t tsllvm_icu_segment_containing_en_us(const uint16_t *text,
                                            int32_t length, int32_t index,
                                            int32_t boundaries[2]);

#endif
