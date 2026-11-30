// Included with the String prototype operations.

static uint16_t *write_html_ascii(uint16_t *out, const char *ascii_text) {
  while (*ascii_text)
    *out++ = (uint8_t)*ascii_text++;
  return out;
}

static tsv string_create_html(tsv self, tsv receiver, tsv argument,
                              const char *tag, const char *attribute) {
  tsstr *body = string_receiver(self, receiver);
  if (!body)
    return TSV_EXCEPTION;
  tsstr *value = NULL;
  uint64_t length = body->len + 2 * strlen(tag) + 5;
  if (*attribute) {
    value = to_string(argument);
    if (!value)
      return TSV_EXCEPTION;
    length += strlen(attribute) + 4 + value->len;
    for (uint32_t i = 0; i < value->len; i++)
      if (value->units[i] == '"')
        length += 5;
  }
  if (length > TSLLVM_MAX_STRING_LENGTH)
    return range_error("Invalid string length");

  tsstr *result = str_alloc((uint32_t)length);
  uint16_t *out = result->units;
  *out++ = '<';
  out = write_html_ascii(out, tag);
  if (value) {
    *out++ = ' ';
    out = write_html_ascii(out, attribute);
    *out++ = '=';
    *out++ = '"';
    for (uint32_t i = 0; i < value->len; i++) {
      if (value->units[i] == '"')
        out = write_html_ascii(out, "&quot;");
      else
        *out++ = value->units[i];
    }
    *out++ = '"';
  }
  *out++ = '>';
  memcpy(out, body->units, body->len * sizeof *out);
  out += body->len;
  *out++ = '<';
  *out++ = '/';
  out = write_html_ascii(out, tag);
  *out = '>';
  return from_str(result);
}

#define STRING_HTML(name, arity, tag, attr)                                    \
  static tsv string_html_##name(tsv self, tsv receiver, const tsv *args,       \
                                uint64_t count, NATIVE_NEW_TARGET) {           \
    return string_create_html(self, receiver, tsllvm_rt_arg(args, count, 0),   \
                              tag, attr);                                      \
  }
#include "tsllvm_string_html.def"
#undef STRING_HTML
