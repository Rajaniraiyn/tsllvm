#define TSLLVM_NORMALIZATION_IMPL
#include "tsllvm_normalize.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "../core/tsllvm_banned_libc.h"

typedef struct {
  uint32_t point;
  uint16_t offset;
  uint8_t length;
  uint8_t compatibility;
} decomposition;

typedef struct {
  uint32_t first;
  uint32_t last;
  uint8_t ccc;
} combining_range;

typedef struct {
  uint32_t starter;
  uint32_t next;
  uint32_t point;
} composition;

#include "../generated/tsllvm_normalization_data.inc"

enum {
  norm_lead_base = 0x1100,
  norm_vowel_base = 0x1161,
  norm_tail_base = 0x11a7,
  norm_syllable_base = 0xac00,
  norm_lead_count = 19,
  norm_vowel_count = 21,
  norm_tail_count = 28,
  norm_block_count = norm_vowel_count * norm_tail_count,
  norm_syllable_count = norm_lead_count * norm_block_count,
  norm_point_mask = 0x1fffff,
};

#define NORM_COUNT(array) (sizeof(array) / sizeof(*(array)))

typedef struct {
  uint32_t *points;
  size_t length;
  size_t capacity;
} normalization_buffer;

static uint8_t combining_class(uint32_t point) {
  size_t lo = 0, hi = NORM_COUNT(norm_classes);
  while (lo < hi) {
    size_t mid = (lo + hi) / 2;
    const combining_range *range = &norm_classes[mid];
    if (point < range->first)
      hi = mid;
    else if (point > range->last)
      lo = mid + 1;
    else
      return range->ccc;
  }
  return 0;
}

static const decomposition *find_decomposition(uint32_t point) {
  size_t lo = 0, hi = NORM_COUNT(norm_decompositions);
  while (lo < hi) {
    size_t mid = (lo + hi) / 2;
    const decomposition *mapping = &norm_decompositions[mid];
    if (point < mapping->point)
      hi = mid;
    else if (point > mapping->point)
      lo = mid + 1;
    else
      return mapping;
  }
  return NULL;
}

static bool append_point(normalization_buffer *buffer, uint32_t point) {
  if (buffer->length == buffer->capacity) {
    if (buffer->capacity > SIZE_MAX / sizeof(*buffer->points) / 2)
      return false;
    size_t capacity = buffer->capacity ? 2 * buffer->capacity : 32;
    uint32_t *points = realloc(buffer->points, capacity * sizeof(*points));
    if (!points)
      return false;
    buffer->points = points;
    buffer->capacity = capacity;
  }
  buffer->points[buffer->length++] =
      point | ((uint32_t)combining_class(point) << 24);
  return true;
}

static bool decompose_point(normalization_buffer *buffer, uint32_t point,
                            bool compatibility) {
  uint32_t index = point - norm_syllable_base;
  if (index < norm_syllable_count) {
    uint32_t tail = index % norm_tail_count;
    return append_point(buffer, norm_lead_base + index / norm_block_count) &&
           append_point(buffer, norm_vowel_base + (index % norm_block_count) /
                                                      norm_tail_count) &&
           (tail == 0 || append_point(buffer, norm_tail_base + tail));
  }

  const decomposition *mapping = find_decomposition(point);
  if (!mapping || (mapping->compatibility && !compatibility))
    return append_point(buffer, point);
  for (uint8_t i = 0; i < mapping->length; ++i) {
    if (!decompose_point(buffer, norm_decomposition_data[mapping->offset + i],
                         compatibility))
      return false;
  }
  return true;
}

// Stable canonical ordering of each run with nonzero combining classes.
// Already ordered runs need no auxiliary storage.
static bool order_points(normalization_buffer *buffer) {
  uint32_t *scratch = NULL;
  size_t capacity = 0;
  size_t start = 0;
  while (start < buffer->length) {
    if ((buffer->points[start] >> 24) == 0) {
      ++start;
      continue;
    }
    size_t end = start + 1;
    bool disordered = false;
    while (end < buffer->length && (buffer->points[end] >> 24) != 0) {
      disordered |=
          (buffer->points[end - 1] >> 24) > (buffer->points[end] >> 24);
      ++end;
    }
    if (disordered) {
      size_t length = end - start;
      if (capacity < length) {
        uint32_t *storage = realloc(scratch, length * sizeof(*storage));
        if (!storage) {
          free(scratch);
          return false;
        }
        scratch = storage;
        capacity = length;
      }
      size_t offsets[256] = {0};
      for (size_t i = start; i < end; ++i)
        ++offsets[buffer->points[i] >> 24];
      size_t position = 0;
      for (size_t ccc = 1; ccc < NORM_COUNT(offsets); ++ccc) {
        size_t count = offsets[ccc];
        offsets[ccc] = position;
        position += count;
      }
      for (size_t i = start; i < end; ++i) {
        uint32_t point = buffer->points[i];
        scratch[offsets[point >> 24]++] = point;
      }
      memcpy(buffer->points + start, scratch, length * sizeof(*scratch));
    }
    start = end;
  }
  free(scratch);
  return true;
}

static uint32_t combine(uint32_t starter, uint32_t next) {
  uint32_t lead = starter - norm_lead_base;
  uint32_t vowel = next - norm_vowel_base;
  if (lead < norm_lead_count && vowel < norm_vowel_count)
    return norm_syllable_base + lead * norm_block_count +
           vowel * norm_tail_count;

  uint32_t syllable = starter - norm_syllable_base;
  uint32_t tail = next - norm_tail_base;
  if (syllable < norm_syllable_count && syllable % norm_tail_count == 0 &&
      tail > 0 && tail < norm_tail_count)
    return starter + tail;

  size_t lo = 0, hi = NORM_COUNT(norm_compositions);
  while (lo < hi) {
    size_t mid = (lo + hi) / 2;
    const composition *entry = &norm_compositions[mid];
    if (starter < entry->starter ||
        (starter == entry->starter && next < entry->next))
      hi = mid;
    else if (starter > entry->starter || next > entry->next)
      lo = mid + 1;
    else
      return entry->point;
  }
  return 0;
}

static void compose_points(normalization_buffer *buffer) {
  size_t starter = SIZE_MAX;
  size_t out = 0;
  uint8_t previous_class = 0;
  for (size_t i = 0; i < buffer->length; ++i) {
    uint32_t point = buffer->points[i] & norm_point_mask;
    uint8_t ccc = buffer->points[i] >> 24;
    if (starter != SIZE_MAX && (previous_class == 0 || previous_class < ccc)) {
      uint32_t combined = combine(buffer->points[starter], point);
      if (combined) {
        buffer->points[starter] = combined;
        continue;
      }
    }
    if (ccc == 0)
      starter = out;
    buffer->points[out++] = point;
    previous_class = ccc;
  }
  buffer->length = out;
}

static bool encode_points(const normalization_buffer *buffer, uint32_t limit,
                          uint16_t **output, uint32_t *output_length) {
  size_t length = 0;
  for (size_t i = 0; i < buffer->length; ++i) {
    length += (buffer->points[i] & norm_point_mask) > 0xffff ? 2 : 1;
    if (length > limit)
      return false;
  }
  uint16_t *units = malloc((length ? length : 1) * sizeof(*units));
  if (!units)
    return false;
  size_t out = 0;
  for (size_t i = 0; i < buffer->length; ++i) {
    uint32_t point = buffer->points[i] & norm_point_mask;
    if (point <= 0xffff) {
      units[out++] = (uint16_t)point;
    } else {
      point -= 0x10000;
      units[out++] = (uint16_t)(0xd800 + (point >> 10));
      units[out++] = (uint16_t)(0xdc00 + (point & 0x3ff));
    }
  }
  *output = units;
  *output_length = (uint32_t)length;
  return true;
}

bool tsllvm_normalize_utf16(const uint16_t *input, uint32_t length,
                            enum tsllvm_normalization_form form, uint32_t limit,
                            uint16_t **output, uint32_t *output_length) {
  normalization_buffer buffer = {0};
  for (uint32_t i = 0; i < length; ++i) {
    uint32_t point = input[i];
    if (point >= 0xd800 && point < 0xdc00 && i + 1 < length) {
      uint32_t trail = input[i + 1] - 0xdc00u;
      if (trail < 0x400) {
        point = 0x10000 + ((point - 0xd800) << 10) + trail;
        ++i;
      }
    }
    if (!decompose_point(&buffer, point, (form & TSLLVM_NFKD) != 0)) {
      free(buffer.points);
      return false;
    }
  }
  bool ok = order_points(&buffer);
  if (ok && (form & TSLLVM_NFC))
    compose_points(&buffer);
  if (ok)
    ok = encode_points(&buffer, limit, output, output_length);
  free(buffer.points);
  return ok;
}
