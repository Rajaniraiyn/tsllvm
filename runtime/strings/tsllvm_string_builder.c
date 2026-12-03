// Scratch builder for UTF-16 strings that are published only when finished.
typedef struct {
  uint32_t length, capacity;
  uint16_t *units RT_COUNTED_BY(capacity);
} tsstr_builder;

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
  if (length > builder->capacity) {
    uint32_t capacity = builder->capacity ? builder->capacity * 2 : 32;
    if (capacity > TSLLVM_MAX_STRING_LENGTH)
      capacity = TSLLVM_MAX_STRING_LENGTH;
    if (capacity < length)
      capacity = length;
    builder->units =
        xrealloc(builder->units, capacity * sizeof *builder->units);
    builder->capacity = capacity;
  }
  memcpy(builder->units + builder->length, units,
         count * sizeof *builder->units);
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

// Consume the scratch buffer, propagating an earlier abrupt completion.
static tsv str_builder_finish(tsstr_builder *builder, bool success) {
  uint32_t length = builder->length;
  tsv result = TSV_EXCEPTION;
  if (success && length > TSLLVM_MAX_STRING_LENGTH)
    result = range_error("Invalid string length");
  else if (success)
    result = from_str(length ? str_copy_units(builder->units, length)
                             : empty_string());
  free(builder->units);
  *builder = (tsstr_builder){0};
  return result;
}
