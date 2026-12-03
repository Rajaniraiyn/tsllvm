// Included after the shared string constants and UTF-16 copy helper.
static tsstr *string_slice(const tsstr *str, uint64_t begin, uint64_t end) {
  if (begin == end)
    return empty_string();
  if (!begin && end == str->len)
    return (tsstr *)str;
  return str_copy_units(str->units + begin, (uint32_t)(end - begin));
}

static uint32_t string_code_point(const tsstr *str, uint32_t *position) {
  uint32_t first = str->units[(*position)++];
  if (first >= 0xd800 && first <= 0xdbff && *position < str->len) {
    uint32_t second = str->units[*position];
    if (second >= 0xdc00 && second <= 0xdfff) {
      (*position)++;
      return 0x10000 + ((first - 0xd800) << 10) + second - 0xdc00;
    }
  }
  return first;
}
