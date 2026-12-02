// UTF-8 TextDecoder keeps at most three unfinished bytes across calls.
#ifndef TSLLVM_SCALAR_TEXT
#include "tsllvm_simdutf.h"
#endif

#define TEXT_DECODER_NATIVE(name)                                              \
  static tsv text_decoder_##name(                                              \
      tsv self __attribute__((unused)), tsv receiver __attribute__((unused)),  \
      const tsv *args __attribute__((unused)),                                 \
      uint64_t n __attribute__((unused)), NATIVE_NEW_TARGET)

enum {
  DECODER_FATAL = 1 << 0,
  DECODER_IGNORE_BOM = 1 << 1,
  DECODER_REPORTED_FATAL = 1 << 2,
  DECODER_REPORTED_IGNORE_BOM = 1 << 3,
  DECODER_BOM_SEEN = 1 << 4,
  DECODER_TAIL_LENGTH_SHIFT = 5,
  DECODER_TAIL_SHIFT = 8,
};
STATIC_STR(text_decoder_state_key, "#TextDecoder")
STATIC_STR(text_decoder_utf8, "utf-8")
STATIC_STR(text_decoder_fatal_key, "fatal")
STATIC_STR(text_decoder_ignore_bom_key, "ignoreBOM")
STATIC_STR(text_decoder_stream_key, "stream")

static tsv text_decoder_constructor(void);

static void init_text_decoder(void) { text_decoder_constructor(); }

static tsprivate *text_decoder_state(tsv receiver) {
  tsprivate *state = is_object(receiver)
                         ? find_private(as_object(receiver)->private_elements,
                                        REALM_STATE(text_decoder_constructor),
                                        text_decoder_state_key())
                         : NULL;
  if (!state)
    node_error_ascii("TypeError", "ERR_INVALID_THIS",
                     "Value of \"this\" must be of type TextDecoder");
  return state;
}

static bool text_decoder_options(tsv options) {
  if (is_object(options) || nullish(options))
    return true;
  node_invalid_named_type("options", "argument", "of type object", options);
  return false;
}

static bool text_decoder_space(uint16_t unit) {
  return unit == ' ' || unit == '\t' || unit == '\n' || unit == '\f' ||
         unit == '\r';
}

static bool text_decoder_utf8_label(tsstr *label) {
  static const char *const labels[] = {
      "utf-8",         "utf8",          "unicode-1-1-utf-8",
      "unicode11utf8", "unicode20utf8", "x-unicode20utf8",
  };
  uint32_t start = 0, end = label->len;
  while (start < end && text_decoder_space(label->units[start]))
    start++;
  while (start < end && text_decoder_space(label->units[end - 1]))
    end--;
  for (size_t i = 0; i < sizeof labels / sizeof *labels; i++) {
    const char *word = labels[i];
    if (strlen(word) != end - start)
      continue;
    uint32_t j = start;
    while (j < end) {
      uint16_t unit = label->units[j];
      if (unit >= 'A' && unit <= 'Z')
        unit += 'a' - 'A';
      if (unit != (uint8_t)word[j - start])
        break;
      j++;
    }
    if (j == end)
      return true;
  }
  return false;
}

TEXT_DECODER_NATIVE(call) {
  return type_error(
      "Class constructor TextDecoder cannot be invoked without 'new'");
}

TEXT_DECODER_NATIVE(construct) {
  tsv proto = LAZY_CONSTRUCTOR_PROTOTYPE(new_target, text_decoder_prototype,
                                         init_text_decoder);
  if (proto == TSV_EXCEPTION)
    return proto;
  tsv encoding = array_argument(args, n, 0);
  tsstr *label =
      encoding == TSV_UNDEFINED ? text_decoder_utf8() : to_string(encoding);
  tsv options = array_argument(args, n, 1);
  if (!label || !text_decoder_options(options))
    return TSV_EXCEPTION;
  if (!text_decoder_utf8_label(label)) {
    CONSOLE_LINE(line);
    put_cstr(&line, "The \"");
    put_str(&line, label);
    put_cstr(&line, "\" encoding is not supported");
    tsv result = node_error("RangeError", "ERR_ENCODING_NOT_SUPPORTED", &line);
    dispose_line(&line);
    return result;
  }

  uint32_t flags = 0;
  if (is_object(options)) {
    // Node reads the exposed flags separately from its UTF-8 fast path flags.
    tsstr *const keys[] = {
        text_decoder_fatal_key(), text_decoder_ignore_bom_key(),
        text_decoder_ignore_bom_key(), text_decoder_fatal_key()};
    const uint32_t bits[] = {DECODER_REPORTED_FATAL,
                             DECODER_REPORTED_IGNORE_BOM, DECODER_IGNORE_BOM,
                             DECODER_FATAL};
    for (unsigned i = 0; i < sizeof bits / sizeof *bits; i++) {
      tsv option = get_property(options, keys[i]);
      if (option == TSV_EXCEPTION)
        return option;
      if (truthy(option))
        flags |= bits[i];
    }
  }
  tsv value = object_new(proto, TSV_HEAP_OBJECT);
  add_private(&as_object(value)->private_elements, self,
              text_decoder_state_key(), PRIVATE_FIELD, from_d(flags));
  return value;
}

TEXT_DECODER_NATIVE(encoding) {
  return text_decoder_state(receiver) ? from_str(text_decoder_utf8())
                                      : TSV_EXCEPTION;
}

TEXT_DECODER_NATIVE(fatal) {
  tsprivate *state = text_decoder_state(receiver);
  return state
             ? from_bool((uint32_t)to_d(state->value) & DECODER_REPORTED_FATAL)
             : TSV_EXCEPTION;
}

TEXT_DECODER_NATIVE(ignore_bom) {
  tsprivate *state = text_decoder_state(receiver);
  return state ? from_bool((uint32_t)to_d(state->value) &
                           DECODER_REPORTED_IGNORE_BOM)
               : TSV_EXCEPTION;
}

// A suffix is pending only if its lead and all available continuations can
// still form a Unicode scalar. Invalid bytes go through the decoder now.
static unsigned text_decoder_tail(const uint8_t *bytes, size_t length) {
  unsigned trailing = 0;
  while (trailing < 2 && trailing < length &&
         (bytes[length - trailing - 1] & 0xC0) == 0x80)
    trailing++;
  if (trailing == length)
    return 0;
  uint8_t lead = bytes[length - trailing - 1];
  if (lead < 0xC2 || lead > 0xF4)
    return 0;
  unsigned needed = lead < 0xE0 ? 1 : lead < 0xF0 ? 2 : 3;
  if (trailing >= needed)
    return 0;
  if (trailing) {
    uint8_t first = bytes[length - trailing];
    uint8_t lower = lead == 0xE0 ? 0xA0 : lead == 0xF0 ? 0x90 : 0x80;
    uint8_t upper = lead == 0xED ? 0x9F : lead == 0xF4 ? 0x8F : 0xBF;
    if (first < lower || first > upper)
      return 0;
  }
  return trailing + 1;
}

static bool text_decoder_bytes(tsv input, const uint8_t **bytes, size_t *length,
                               bool native_input) {
  if (input == TSV_UNDEFINED)
    return true;
  if (binary_brand(input, TSV_HEAP_BUFFER)) {
    tsbuffer *buffer = (tsbuffer *)as_object(input);
    if (!buffer->detached) {
      *bytes = buffer->bytes;
      *length = buffer->length;
    }
    return true;
  }
  if (binary_brand(input, TSV_HEAP_TYPED_ARRAY) ||
      binary_brand(input, TSV_HEAP_DATA_VIEW)) {
    tsview *view = (tsview *)as_object(input);
    uint64_t size;
    if (view_byte_length(view, &size)) {
      if (is_typed_array(as_object(input)))
        size = typed_array_length(view) << binary_elements[view->type].shift;
      if (size)
        *bytes = view_buffer(view)->bytes + view->offset;
      *length = size;
    }
    return true;
  }
  if (native_input)
    node_error_ascii("TypeError", "ERR_INVALID_ARG_TYPE",
                     "The \"list\" argument must be an instance of "
                     "SharedArrayBuffer, ArrayBuffer or ArrayBufferView.");
  else
    node_invalid_named_type("input", "argument",
                            "an instance of ArrayBuffer or ArrayBufferView",
                            input);
  return false;
}

static uint32_t text_decoder_units(const uint8_t *bytes, size_t length,
                                   uint16_t *units, bool fatal_input) {
#ifdef TSLLVM_SCALAR_TEXT
  return decode_utf8_units(bytes, length, units, fatal_input);
#else
  size_t written = tsllvm_simdutf_decode(bytes, length, units);
  return written || fatal_input
             ? written
             : decode_utf8_units(bytes, length, units, false);
#endif
}

TEXT_DECODER_NATIVE(decode) {
  tsprivate *state = text_decoder_state(receiver);
  tsv options = array_argument(args, n, 1);
  if (!state || !text_decoder_options(options))
    return TSV_EXCEPTION;
  tsv mode = is_object(options)
                 ? get_property(options, text_decoder_stream_key())
                 : TSV_UNDEFINED;
  if (mode == TSV_EXCEPTION)
    return mode;
  bool stream = truthy(mode);
  uint32_t saved = (uint32_t)to_d(state->value);
  uint32_t flags = saved;
  unsigned pending = (flags >> DECODER_TAIL_LENGTH_SHIFT) & 3;
  bool ignore_bom = flags & (DECODER_IGNORE_BOM | DECODER_BOM_SEEN);
  flags &= (1 << DECODER_TAIL_LENGTH_SHIFT) - 1;
  if (!stream) {
    flags &= ~DECODER_BOM_SEEN;
    state->value = from_d(saved & ~DECODER_BOM_SEEN);
  }

  const uint8_t *bytes = NULL;
  size_t length = 0;
  if (!text_decoder_bytes(array_argument(args, n, 0), &bytes, &length,
                          !stream && !pending))
    return TSV_EXCEPTION;
  if (!length && stream)
    return from_str(empty_string());

  uint8_t prefix[6];
  unsigned prefix_length = pending;
  if (pending) {
    for (unsigned i = 0; i < pending; i++)
      prefix[i] = saved >> (DECODER_TAIL_SHIFT + 8 * i);
    // A short chunk can fit entirely in the prefix. Otherwise stop before
    // the next scalar, keeping the rest of the input contiguous for SIMD.
    if (length < 3) {
      for (size_t i = 0; i < length; i++)
        prefix[prefix_length++] = bytes[i];
      length = 0;
    } else {
      for (unsigned i = 1; i <= 3; i++) {
        prefix[pending + i - 1] = bytes[i - 1];
        unsigned tail = text_decoder_tail(prefix, pending + i);
        if (tail <= i) {
          unsigned added = i - tail;
          prefix_length += added;
          bytes += added;
          length -= added;
          break;
        }
      }
    }
  }

  unsigned tail = 0;
  if (stream) {
    const uint8_t *last = length ? bytes : prefix;
    tail = text_decoder_tail(last, length ? length : prefix_length);
    if (tail) {
      flags |= tail << DECODER_TAIL_LENGTH_SHIFT;
      size_t end = length ? length : prefix_length;
      for (unsigned i = 0; i < tail; i++)
        flags |= (uint32_t)last[end - tail + i] << (DECODER_TAIL_SHIFT + 8 * i);
      if (length)
        length -= tail;
      else
        prefix_length -= tail;
    }
  }
  state->value = from_d(flags);
  if (!prefix_length && !length)
    return from_str(empty_string());

  unsigned prefix_skip = 0;
  if (!ignore_bom && prefix_length >= 3 && !memcmp(prefix, "\xef\xbb\xbf", 3))
    prefix_skip = 3;
  // Node decodes a merged prefix and the remaining bytes separately. Its
  // native decoder only honors a boolean true for the ignore-BOM argument,
  // so the prefix itself does not suppress BOM removal in the second call.
  if (!ignore_bom && length >= 3 && !memcmp(bytes, "\xef\xbb\xbf", 3)) {
    bytes += 3;
    length -= 3;
  }
  prefix_length -= prefix_skip;
  if (length + prefix_length > TSLLVM_MAX_STRING_LENGTH)
    return range_error("Invalid string length");
  tsstr *result = str_alloc((uint32_t)(length + prefix_length));
  bool fatal_input = flags & DECODER_FATAL;
  uint32_t first = prefix_length
                       ? text_decoder_units(prefix + prefix_skip, prefix_length,
                                            result->units, fatal_input)
                       : 0;
  uint32_t rest = length
                      ? text_decoder_units(bytes, length, result->units + first,
                                           fatal_input)
                      : 0;
  if ((prefix_length && !first) || (length && !rest)) {
    state->value = from_d(flags & ((1 << DECODER_TAIL_LENGTH_SHIFT) - 1));
    return node_error_ascii(
        "TypeError", "ERR_ENCODING_INVALID_ENCODED_DATA",
        "The encoded data was not valid for encoding utf-8");
  }
  if (stream)
    state->value = from_d(flags | DECODER_BOM_SEEN);
  result->len = first + rest;
  return from_str(result);
}

static tsv text_decoder_constructor(void) {
  if (REALM_STATE(text_decoder_constructor))
    return REALM_STATE(text_decoder_constructor);
  tsv proto = object_new(object_prototype, TSV_HEAP_OBJECT);
  tsv ctor = builtin_constructor(text_decoder_call, text_decoder_construct,
                                 "TextDecoder", 0, proto);
  REALM_STATE(text_decoder_constructor) = ctor;
  REALM_STATE(text_decoder_prototype) = proto;
  define(as_object(proto), well_known_toStringTag(),
         from_str(ascii("TextDecoder")), CONFIGURABLE);
  define(as_object(proto), ascii("decode"),
         native(text_decoder_decode, "decode", 0), DATA_PROPERTY);
  builtin_accessor_with_attrs(proto, ascii("encoding"),
                              native(text_decoder_encoding, "get encoding", 0),
                              TSV_UNDEFINED, ENUMERABLE | CONFIGURABLE);
  builtin_accessor_with_attrs(proto, text_decoder_fatal_key(),
                              native(text_decoder_fatal, "get fatal", 0),
                              TSV_UNDEFINED, ENUMERABLE | CONFIGURABLE);
  builtin_accessor_with_attrs(
      proto, text_decoder_ignore_bom_key(),
      native(text_decoder_ignore_bom, "get ignoreBOM", 0), TSV_UNDEFINED,
      ENUMERABLE | CONFIGURABLE);
  return ctor;
}

#undef TEXT_DECODER_NATIVE
