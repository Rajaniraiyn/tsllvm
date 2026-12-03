// Scratch builder for UTF-16 strings that are published only when finished.
typedef enum {
  BUILDER_UNSELECTED,
  BUILDER_UTF16,
  BUILDER_LATIN1,
  BUILDER_CHUNKS,
} tsbuilder_layout;

enum { BUILDER_CHUNK_UNITS = 2048 };

typedef struct tsbuilder_chunk {
  struct tsbuilder_chunk *next;
  uint32_t used;
  uint16_t units[BUILDER_CHUNK_UNITS];
} tsbuilder_chunk;

typedef struct {
  void *units;
  uint32_t length, capacity;
  tsbuilder_layout layout;
  tsbuilder_chunk *first, *last;
} tsstr_builder;

static tsbuilder_layout str_builder_layout(void) {
#ifdef TSLLVM_CONSOLE_COMPILER
  return BUILDER_UTF16;
#else
  static tsbuilder_layout selected;
  if (selected == BUILDER_UNSELECTED) {
    const char *name = getenv("TSLLVM_STRING_BUILDER_LAYOUT");
    selected = name && strcmp(name, "latin1") == 0   ? BUILDER_LATIN1
               : name && strcmp(name, "chunks") == 0 ? BUILDER_CHUNKS
                                                     : BUILDER_UTF16;
  }
  return selected;
#endif
}

static void str_builder_append_chunks(tsstr_builder *builder,
                                      const uint16_t *units, size_t count) {
  while (count) {
    tsbuilder_chunk *chunk = builder->last;
    if (!chunk || chunk->used == BUILDER_CHUNK_UNITS) {
      tsbuilder_chunk *next = xrealloc(NULL, sizeof *next);
      next->next = NULL;
      next->used = 0;
      if (chunk)
        chunk->next = next;
      else
        builder->first = next;
      chunk = builder->last = next;
    }
    size_t available = BUILDER_CHUNK_UNITS - chunk->used;
    size_t copied = count < available ? count : available;
    memcpy(chunk->units + chunk->used, units, copied * sizeof *units);
    chunk->used += copied;
    units += copied;
    count -= copied;
  }
}

// An overflow is sticky. The caller decides when to raise a RangeError.
static bool str_builder_append(tsstr_builder *builder, const uint16_t *units,
                               size_t count) {
  if (builder->length > TSLLVM_MAX_STRING_LENGTH ||
      count > TSLLVM_MAX_STRING_LENGTH - builder->length) {
    builder->length = TSLLVM_MAX_STRING_LENGTH + 1;
    return false;
  }
  if (!count)
    return true;
  uint32_t length = builder->length + (uint32_t)count;
  if (builder->layout == BUILDER_UNSELECTED)
    builder->layout = str_builder_layout();
  if (builder->layout == BUILDER_CHUNKS) {
    str_builder_append_chunks(builder, units, count);
    builder->length = length;
    return true;
  }
  bool widen = false;
  if (builder->layout == BUILDER_LATIN1) {
    for (size_t i = 0; i < count; ++i) {
      if (units[i] > UINT8_MAX) {
        widen = true;
        builder->layout = BUILDER_UTF16;
        break;
      }
    }
  }
  bool grow = length > builder->capacity;
  if (grow) {
    uint32_t capacity = builder->capacity ? builder->capacity * 2 : 32;
    if (capacity > TSLLVM_MAX_STRING_LENGTH)
      capacity = TSLLVM_MAX_STRING_LENGTH;
    builder->capacity = capacity < length ? length : capacity;
  }
  size_t unit_size = builder->layout == BUILDER_LATIN1 ? 1 : sizeof *units;
  if (grow || widen)
    builder->units = xrealloc(builder->units, builder->capacity * unit_size);
  if (widen) {
    uint16_t *wide = builder->units;
    const uint8_t *narrow = builder->units;
    for (uint32_t i = builder->length; i > 0; --i)
      wide[i - 1] = narrow[i - 1];
  }
  if (builder->layout == BUILDER_LATIN1) {
    uint8_t *bytes = builder->units;
    for (size_t i = 0; i < count; ++i)
      bytes[builder->length + i] = (uint8_t)units[i];
  } else {
    uint16_t *wide = builder->units;
    memcpy(wide + builder->length, units, count * sizeof *units);
  }
  builder->length = length;
  return true;
}

static bool str_builder_append_range(tsstr_builder *builder, const tsstr *text,
                                     uint32_t start, uint32_t end) {
  if (str_builder_append(builder, text->units + start, end - start))
    return true;
  range_error("Invalid string length");
  return false;
}

static bool str_builder_append_string(tsstr_builder *builder,
                                      const tsstr *text) {
  return str_builder_append_range(builder, text, 0, text->len);
}

static tsstr *str_copy_units(const uint16_t *units, uint32_t count) {
  tsstr *result = str_alloc(count);
  if (count)
    memcpy(result->units, units, (size_t)count * sizeof *units);
  return result;
}

static tsstr *empty_string(void);

static void str_builder_drop(tsstr_builder *builder) {
  while (builder->first) {
    tsbuilder_chunk *chunk = builder->first;
    builder->first = chunk->next;
    free(chunk);
  }
  free(builder->units);
  *builder = (tsstr_builder){0};
}

static tsstr *str_builder_materialize(const tsstr_builder *builder) {
  uint32_t length = builder->length;
  if (!length)
    return empty_string();
  if (builder->layout == BUILDER_UTF16)
    return str_copy_units(builder->units, length);
  tsstr *result = str_alloc(length);
  if (builder->layout == BUILDER_LATIN1) {
    const uint8_t *bytes = builder->units;
    for (uint32_t i = 0; i < length; ++i)
      result->units[i] = bytes[i];
  } else {
    uint16_t *out = result->units;
    for (const tsbuilder_chunk *chunk = builder->first; chunk;
         chunk = chunk->next) {
      memcpy(out, chunk->units, chunk->used * sizeof *out);
      out += chunk->used;
    }
  }
  return result;
}

// Consume the scratch buffer, propagating an earlier abrupt completion.
static tsv str_builder_finish(tsstr_builder *builder, bool success) {
  uint32_t length = builder->length;
  tsv result = TSV_EXCEPTION;
  if (success && length > TSLLVM_MAX_STRING_LENGTH)
    result = range_error("Invalid string length");
  else if (success)
    result = from_str(str_builder_materialize(builder));
  str_builder_drop(builder);
  return result;
}
