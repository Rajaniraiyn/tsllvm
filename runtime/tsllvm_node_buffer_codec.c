typedef enum {
  NODE_ENCODING_UNKNOWN,
  NODE_ENCODING_UTF8,
  NODE_ENCODING_UTF16LE,
  NODE_ENCODING_LATIN1,
  NODE_ENCODING_ASCII,
  NODE_ENCODING_BASE64,
  NODE_ENCODING_BASE64URL,
  NODE_ENCODING_HEX
} tsnode_encoding;

static tsnode_encoding node_buffer_encoding(tsv value) {
  if (!is_str(value))
    return NODE_ENCODING_UNKNOWN;
  tsstr *text = as_str(value);
  char name[10];
  if (text->len >= sizeof name)
    return NODE_ENCODING_UNKNOWN;
  for (uint32_t i = 0; i < text->len; ++i) {
    unsigned c = text->units[i];
    if (!c || c > 127)
      return NODE_ENCODING_UNKNOWN;
    name[i] = c >= 'A' && c <= 'Z' ? (char)(c + 'a' - 'A') : (char)c;
  }
  name[text->len] = 0;
  static const struct {
    const char *name;
    tsnode_encoding encoding;
  } names[] = {
      {"utf8", NODE_ENCODING_UTF8},
      {"utf-8", NODE_ENCODING_UTF8},
      {"utf16le", NODE_ENCODING_UTF16LE},
      {"utf-16le", NODE_ENCODING_UTF16LE},
      {"ucs2", NODE_ENCODING_UTF16LE},
      {"ucs-2", NODE_ENCODING_UTF16LE},
      {"latin1", NODE_ENCODING_LATIN1},
      {"binary", NODE_ENCODING_LATIN1},
      {"ascii", NODE_ENCODING_ASCII},
      {"hex", NODE_ENCODING_HEX},
      {"base64", NODE_ENCODING_BASE64},
      {"base64url", NODE_ENCODING_BASE64URL},
  };
  for (size_t i = 0; i < sizeof names / sizeof *names; ++i)
    if (strcmp(name, names[i].name) == 0)
      return names[i].encoding;
  return NODE_ENCODING_UNKNOWN;
}

static RT_COLD tsv node_unknown_encoding(tsv encoding) {
  tsstr *name = to_string(encoding);
  if (!name)
    return TSV_EXCEPTION;
  CONSOLE_LINE(line);
  put_cstr(&line, "Unknown encoding: ");
  put_str(&line, name);
  tsv result = node_error("TypeError", "ERR_UNKNOWN_ENCODING", &line);
  dispose_line(&line);
  return result;
}

static uint64_t node_buffer_encoded_size(tsstr *text, tsnode_encoding enc) {
  uint64_t length = text->len;
  if (enc == NODE_ENCODING_UTF16LE)
    return 2 * length;
  if (enc == NODE_ENCODING_HEX)
    return length / 2;
  if (enc == NODE_ENCODING_BASE64 || enc == NODE_ENCODING_BASE64URL) {
    // Node's estimate ignores up to two trailing padding bytes.
    for (unsigned i = 0; i < 2 && length && text->units[length - 1] == '='; ++i)
      --length;
    return length * 3 / 4;
  }
  if (enc != NODE_ENCODING_UTF8)
    return length;
  uint64_t bytes = 0;
  for (uint32_t i = 0; i < text->len; ++i) {
    uint16_t c = text->units[i];
    bytes += 1 + (c >= 0x80) + (c >= 0x800);
    if (c >= 0xD800 && c <= 0xDBFF && i + 1 < text->len &&
        text->units[i + 1] >= 0xDC00 && text->units[i + 1] <= 0xDFFF) {
      ++bytes;
      ++i;
    }
  }
  return bytes;
}

// Buffer accepts a hex prefix and ignores junk and either alphabet in base64.
// Uint8Array.fromBase64 and fromHex use the stricter ECMAScript decoders.
static size_t node_buffer_encode(uint8_t *out, tsstr *text,
                                 tsnode_encoding enc) {
  switch (enc) {
  case NODE_ENCODING_UTF8:
    return encode_units(text->units, text->len, (char *)out, true);
  case NODE_ENCODING_LATIN1:
  case NODE_ENCODING_ASCII:
    for (uint32_t i = 0; i < text->len; ++i)
      out[i] = (uint8_t)text->units[i];
    return text->len;
  case NODE_ENCODING_UTF16LE:
    for (uint32_t i = 0; i < text->len; ++i)
      binary_store(out + 2 * (size_t)i, 2, true, text->units[i]);
    return 2 * (size_t)text->len;
  case NODE_ENCODING_HEX: {
    uint32_t i = 0;
    for (; i + 1 < text->len; i += 2) {
      int hi = ascii_hex_value(text->units[i]),
          lo = ascii_hex_value(text->units[i + 1]);
      if (hi < 0 || lo < 0)
        break;
      out[i / 2] = (uint8_t)(hi << 4 | lo);
    }
    return i / 2;
  }
  case NODE_ENCODING_BASE64:
  case NODE_ENCODING_BASE64URL: {
    unsigned buffer = 0, bits = 0;
    size_t written = 0;
    for (uint32_t i = 0; i < text->len; ++i) {
      uint8_t c = (uint8_t)text->units[i];
      if (c == '=')
        break;
      int value = base64_value(c, false);
      if (value < 0)
        value = base64_value(c, true);
      if (value < 0)
        continue;
      buffer = (buffer << 6) | (unsigned)value;
      bits += 6;
      if (bits >= 8) {
        bits -= 8;
        out[written++] = (uint8_t)(buffer >> bits);
      }
    }
    return written;
  }
  default:
    return 0;
  }
}

static uint8_t *node_buffer_encode_alloc(tsstr *text, tsnode_encoding encoding,
                                         size_t *length) {
  uint64_t capacity = node_buffer_encoded_size(text, encoding);
  uint8_t *bytes = xrealloc(NULL, capacity ? capacity : 1);
  *length = node_buffer_encode(bytes, text, encoding);
  return bytes;
}

static tsv node_buffer_decode(const uint8_t *bytes, uint64_t length,
                              tsnode_encoding enc) {
  bool base64 = enc == NODE_ENCODING_BASE64 || enc == NODE_ENCODING_BASE64URL;
  bool url = enc == NODE_ENCODING_BASE64URL;
  uint64_t units = length;
  if (enc == NODE_ENCODING_HEX)
    units = length * 2;
  else if (enc == NODE_ENCODING_UTF16LE)
    units = length / 2;
  else if (base64)
    units = url ? (length * 4 + 2) / 3 : ((length + 2) / 3) * 4;
  if (units > UINT32_C(0x1FFFFFE8))
    return node_error_ascii(
        "Error", "ERR_STRING_TOO_LONG",
        "Cannot create a string longer than 0x1fffffe8 characters");
  if (enc == NODE_ENCODING_UTF8)
    return from_str(decode_utf8(bytes, length));
  tsstr *result = str_alloc((uint32_t)units);
  if (enc == NODE_ENCODING_HEX) {
    for (uint64_t i = 0; i < length; ++i) {
      result->units[2 * i] = hex_alphabet[bytes[i] >> 4];
      result->units[2 * i + 1] = hex_alphabet[bytes[i] & 15];
    }
  } else if (enc == NODE_ENCODING_UTF16LE) {
    for (uint64_t i = 0; i < units; ++i)
      result->units[i] = (uint16_t)binary_load(bytes + 2 * i, 2, true);
  } else if (base64) {
    const char *alphabet = base64_alphabets[url];
    unsigned buffer = 0, bits = 0;
    uint64_t written = 0;
    for (uint64_t i = 0; i < length; ++i) {
      buffer = (buffer << 8) | bytes[i];
      bits += 8;
      while (bits >= 6) {
        bits -= 6;
        result->units[written++] = alphabet[(buffer >> bits) & 63];
      }
    }
    if (bits)
      result->units[written++] = alphabet[(buffer << (6 - bits)) & 63];
    while (written < units)
      result->units[written++] = '=';
  } else {
    uint8_t mask = enc == NODE_ENCODING_ASCII ? 127 : 255;
    for (uint64_t i = 0; i < length; ++i)
      result->units[i] = bytes[i] & mask;
  }
  return from_str(result);
}
