// Included by tsllvm_binary.c. Decoders write whole chunks, including the
// valid prefix before a syntax error in setFromHex or setFromBase64.
static const char hex_alphabet[] = "0123456789abcdef";
static const char *const base64_alphabets[] = {
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/",
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_",
};

typedef enum { BASE64_LOOSE, BASE64_STRICT, BASE64_STOP } tsbase64_chunk;

typedef struct {
  bool url;
  bool omit_padding;
  tsbase64_chunk last;
} tsbase64_options;

typedef struct {
  uint64_t read;
  uint64_t written;
  const char *error;
} tsbyte_decode;

static const char hex_error[] =
    "Input string must contain hex characters in even length";
static const char base64_invalid[] =
    "Found a character that cannot be part of a valid base64 string.";
static const char base64_incomplete[] =
    "The base64 input terminates with a single character, excluding padding "
    "(=).";
static const char base64_extra_bits[] =
    "The base64 input terminates with non-zero padding bits.";

static int hex_value(uint16_t ch) {
  if (ch >= '0' && ch <= '9')
    return ch - '0';
  ch |= 'a' ^ 'A';
  return ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : -1;
}

static tsbyte_decode decode_hex(tsstr *input, uint8_t *out, uint64_t capacity) {
  tsbyte_decode result = {0};
  if (input->len & 1) {
    result.error = hex_error;
    return result;
  }
  while (result.read < input->len && result.written < capacity) {
    int a = hex_value(input->units[result.read]);
    int b = hex_value(input->units[result.read + 1]);
    if (a < 0 || b < 0) {
      result.error = hex_error;
      break;
    }
    out[result.written++] = (uint8_t)((a << 4) | b);
    result.read += 2;
  }
  return result;
}

static int base64_value(uint16_t ch, bool url) {
  if (ch >= 'A' && ch <= 'Z')
    return ch - 'A';
  if (ch >= 'a' && ch <= 'z')
    return ch - 'a' + 26;
  if (ch >= '0' && ch <= '9')
    return ch - '0' + 52;
  if (ch == (url ? '-' : '+'))
    return 62;
  return ch == (url ? '_' : '/') ? 63 : -1;
}

static uint64_t skip_base64_space(tsstr *input, uint64_t i, uint64_t end) {
  while (i < end) {
    uint16_t ch = input->units[i];
    if (ch != '\t' && ch != '\n' && ch != '\r' && ch != '\f' && ch != ' ')
      break;
    i++;
  }
  return i;
}

static bool base64_padding_end(tsstr *input, uint64_t i, uint64_t end) {
  i = skip_base64_space(input, i, end);
  if (i < end && input->units[i] == '=')
    i = skip_base64_space(input, i + 1, end);
  return i == end;
}

static bool base64_final(tsbyte_decode *result, uint8_t *out, uint64_t capacity,
                         unsigned bits, unsigned count, bool strict) {
  unsigned unused = count == 2 ? 4 : 2;
  if (strict && (bits & ((1u << unused) - 1))) {
    result->error = base64_extra_bits;
    return false;
  }
  if (capacity - result->written < count - 1)
    return false;
  bits >>= unused;
  out[result->written++] = (uint8_t)(count == 2 ? bits : bits >> 8);
  if (count == 3)
    out[result->written++] = (uint8_t)bits;
  return true;
}

static tsbyte_decode decode_base64(tsstr *input, uint8_t *out,
                                   uint64_t capacity,
                                   tsbase64_options options) {
  tsbyte_decode result = {0};
  if (!capacity)
    return result;
  uint64_t i = 0;
  unsigned bits = 0, count = 0;
  for (;;) {
    i = skip_base64_space(input, i, input->len);
    if (i == input->len) {
      if (count && options.last == BASE64_STOP)
        break;
      if (count == 1 || (count && options.last == BASE64_STRICT)) {
        result.error = base64_incomplete;
        break;
      }
      if (!count || base64_final(&result, out, capacity, bits, count, false))
        result.read = i;
      break;
    }
    uint16_t ch = input->units[i++];
    if (ch == '=') {
      if (count == 1) {
        // The bounded Node decoder can diagnose a one-character remainder
        // at the end of its first scan before examining the rest of the input.
        uint64_t scan = capacity / 3 * 4;
        bool remainder = base64_padding_end(input, i, input->len) ||
                         (i <= scan && scan < input->len &&
                          base64_padding_end(input, i, scan));
        result.error = remainder ? base64_incomplete : base64_invalid;
        break;
      }
      i = skip_base64_space(input, i, input->len);
      if (count == 2 && i == input->len) {
        if (options.last != BASE64_STOP)
          result.error = options.last == BASE64_STRICT ? base64_incomplete
                                                       : base64_invalid;
        break;
      }
      if (count == 2 && i < input->len && input->units[i] == '=')
        i = skip_base64_space(input, i + 1, input->len);
      else if (count != 3) {
        result.error = base64_invalid;
        break;
      }
      if (i != input->len) {
        result.error = base64_invalid;
        break;
      }
      if (base64_final(&result, out, capacity, bits, count,
                       options.last == BASE64_STRICT))
        result.read = i;
      break;
    }
    int value = base64_value(ch, options.url);
    if (value < 0) {
      result.error = base64_invalid;
      break;
    }
    bits = (bits << 6) | (unsigned)value;
    if (++count == 4) {
      // Node validates a complete chunk before reporting a full destination.
      if (capacity - result.written < 3)
        break;
      out[result.written++] = (uint8_t)(bits >> 16);
      out[result.written++] = (uint8_t)(bits >> 8);
      out[result.written++] = (uint8_t)bits;
      result.read = i;
      bits = count = 0;
    }
  }
  return result;
}

static bool codec_matches(tsv value, const char *word) {
  return is_str(value) && str_eq(as_str(value), ascii(word));
}

static bool codec_invalid_option(tsv value) {
  PROPERTY_ERROR(ascii("invalid option "), is_object(value)
                                               ? ascii("[object Object]")
                                               : diagnostic_value(value));
  return false;
}

static bool read_base64_options(tsv input, bool encode, tsbase64_options *out) {
  if (input == TSV_UNDEFINED)
    return true;
  if (!is_object(input)) {
    type_error("invalid_argument");
    return false;
  }
  tsv alphabet = get_property(input, ascii("alphabet"));
  if (alphabet == TSV_EXCEPTION)
    return false;
  if (codec_matches(alphabet, "base64url"))
    out->url = true;
  else if (alphabet != TSV_UNDEFINED && !codec_matches(alphabet, "base64"))
    return codec_invalid_option(alphabet);
  tsv option =
      get_property(input, ascii(encode ? "omitPadding" : "lastChunkHandling"));
  if (option == TSV_EXCEPTION)
    return false;
  if (encode) {
    out->omit_padding = truthy(option);
  } else if (codec_matches(option, "strict")) {
    out->last = BASE64_STRICT;
  } else if (codec_matches(option, "stop-before-partial")) {
    out->last = BASE64_STOP;
  } else if (option != TSV_UNDEFINED && !codec_matches(option, "loose")) {
    return codec_invalid_option(option);
  }
  return true;
}

static bool codec_receiver(tsv value, const char *name) {
  if (binary_brand(value, TSV_HEAP_TYPED_ARRAY)) {
    if (((tsview *)as_object(value))->type == BIN_UINT8)
      return true;
    value = TSV_UNDEFINED;
  }
  PROPERTY_ERROR(ascii("Method Uint8Array.prototype."), ascii(name),
                 ascii(" called on incompatible receiver "),
                 diagnostic_value(value));
  return false;
}

static bool codec_length(tsv receiver, uint64_t *length, const char *name) {
  tsview *view = (tsview *)as_object(receiver);
  if (view_byte_length(view, length))
    return true;
  PROPERTY_ERROR(ascii("Cannot perform Uint8Array.prototype."), ascii(name),
                 ascii(" on a detached or out-of-bounds ArrayBuffer"));
  return false;
}

static tsv codec_decode(tsv receiver, tsv input, tsv options_arg, bool base64,
                        bool into, const char *name) {
  if (into && !codec_receiver(receiver, name))
    return TSV_EXCEPTION;
  if (!is_str(input))
    return binary_type_error("input argument must be a string");
  tsbase64_options options = {0};
  if (base64 && !read_base64_options(options_arg, false, &options))
    return TSV_EXCEPTION;
  tsstr *string = as_str(input);
  // A byte never consumes fewer than one input code unit.
  uint64_t capacity = string->len;
  uint8_t *out;
  if (into) {
    if (!codec_length(receiver, &capacity, name))
      return TSV_EXCEPTION;
    out = typed_array_address((tsview *)as_object(receiver), 0);
  } else {
    out = xrealloc(NULL, capacity ? capacity : 1);
  }
  tsbyte_decode decoded = base64 ? decode_base64(string, out, capacity, options)
                                 : decode_hex(string, out, capacity);
  if (decoded.error) {
    if (!into)
      free(out);
    tsllvm_rt_throw_error("SyntaxError", 11, decoded.error,
                          strlen(decoded.error));
    return TSV_EXCEPTION;
  }
  if (!into) {
    tsv result = typed_array_allocate(binary_array_prototypes[BIN_UINT8],
                                      BIN_UINT8, decoded.written);
    if (result != TSV_EXCEPTION && decoded.written)
      memcpy(typed_array_address((tsview *)as_object(result), 0), out,
             decoded.written);
    free(out);
    return result;
  }
  tsv result = object_new(object_prototype, TSV_HEAP_OBJECT);
  define(as_object(result), ascii("read"), from_d((double)decoded.read),
         DATA_PROPERTY);
  define(as_object(result), ascii("written"), from_d((double)decoded.written),
         DATA_PROPERTY);
  return result;
}

static tsv codec_encode(tsv receiver, tsv input, bool base64,
                        const char *name) {
  if (!codec_receiver(receiver, name))
    return TSV_EXCEPTION;
  tsbase64_options options = {0};
  if (base64 && !read_base64_options(input, true, &options))
    return TSV_EXCEPTION;
  uint64_t length;
  if (!codec_length(receiver, &length, name))
    return TSV_EXCEPTION;
  uint64_t remainder = length % 3;
  uint64_t size = base64 ? ((length + 2) / 3) * 4 : length * 2;
  if (base64 && options.omit_padding && remainder)
    size -= 3 - remainder;
  if (size > (1u << 29) - 24)
    return binary_range_error("Invalid string length");
  tsstr *out = str_alloc((uint32_t)size);
  const uint8_t *bytes = typed_array_address((tsview *)as_object(receiver), 0);
  if (!base64) {
    for (uint64_t i = 0; i < length; i++) {
      out->units[i * 2] = hex_alphabet[bytes[i] >> 4];
      out->units[i * 2 + 1] = hex_alphabet[bytes[i] & 15];
    }
    return from_str(out);
  }
  const char *alphabet = base64_alphabets[options.url];
  uint64_t i = 0, j = 0;
  while (length - i >= 3) {
    uint32_t bits = ((uint32_t)bytes[i] << 16) | ((uint32_t)bytes[i + 1] << 8) |
                    bytes[i + 2];
    for (unsigned shift = 24; shift; shift -= 6)
      out->units[j++] = alphabet[(bits >> (shift - 6)) & 63];
    i += 3;
  }
  if (remainder) {
    uint32_t bits = (uint32_t)bytes[i] << 8;
    if (remainder == 2)
      bits |= bytes[i + 1];
    out->units[j++] = alphabet[(bits >> 10) & 63];
    out->units[j++] = alphabet[(bits >> 4) & 63];
    if (remainder == 2)
      out->units[j++] = alphabet[(bits << 2) & 63];
    while (j < size)
      out->units[j++] = '=';
  }
  return from_str(out);
}

#define CODEC_DECODE(entry, base64, into)                                      \
  BINARY_NATIVE(u8_##entry) {                                                  \
    return codec_decode(receiver, array_argument(args, n, 0),                  \
                        array_argument(args, n, 1), base64, into, #entry);     \
  }
CODEC_DECODE(fromHex, false, false)
CODEC_DECODE(fromBase64, true, false)
CODEC_DECODE(setFromHex, false, true)
CODEC_DECODE(setFromBase64, true, true)
#undef CODEC_DECODE

#define CODEC_ENCODE(entry, base64)                                            \
  BINARY_NATIVE(u8_##entry) {                                                  \
    return codec_encode(receiver, array_argument(args, n, 0), base64, #entry); \
  }
CODEC_ENCODE(toHex, false)
CODEC_ENCODE(toBase64, true)
#undef CODEC_ENCODE
