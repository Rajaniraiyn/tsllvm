// ICU formatters return a malloc-owned, length-delimited UTF-16 buffer.
static tsv intl_format_result(uint16_t *units, int32_t length) {
  if (!units)
    return range_error("ICU error");
  if (length < 0 || (uint32_t)length > TSLLVM_MAX_STRING_LENGTH) {
    free(units);
    return range_error("Invalid string length");
  }
  tsstr *result = str_copy_units(units, (uint32_t)length);
  free(units);
  return from_str(result);
}
