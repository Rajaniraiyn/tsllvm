// Node's UTF-8 TextEncoder. Its receiver brand is a private element, shared
// by the encoding getter and both methods.
#ifdef TSLLVM_SCALAR_TEXT
#include "tsllvm_utf8.h"
#define TEXT_ENCODED_LENGTH tsllvm_utf8_encoded_length
#define TEXT_ENCODE tsllvm_utf8_encode_prefix
#else
#include "tsllvm_simdutf.h"
#define TEXT_ENCODED_LENGTH tsllvm_simdutf_encoded_length
#define TEXT_ENCODE tsllvm_simdutf_encode
#endif

#define TEXT_ENCODER_NATIVE(name)                                              \
  static tsv text_encoder_##name(                                              \
      tsv self __attribute__((unused)), tsv receiver __attribute__((unused)),  \
      const tsv *args __attribute__((unused)),                                 \
      uint64_t n __attribute__((unused)), NATIVE_NEW_TARGET)

static tsv text_encoder_constructor(void);

static void init_text_encoder(void) { text_encoder_constructor(); }

STATIC_STR(text_encoder_brand_key, "#encoding")
STATIC_STR(text_encoder_encoding_name, "utf-8")

static bool text_encoder_branded(tsv value) {
  return is_object(value) && find_private(as_object(value)->private_elements,
                                          REALM_STATE(text_encoder_constructor),
                                          text_encoder_brand_key());
}

TEXT_ENCODER_NATIVE(call) {
  return type_error(
      "Class constructor TextEncoder cannot be invoked without 'new'");
}

TEXT_ENCODER_NATIVE(construct) {
  tsv proto = LAZY_CONSTRUCTOR_PROTOTYPE(new_target, text_encoder_prototype,
                                         init_text_encoder);
  if (proto == TSV_EXCEPTION)
    return proto;
  tsv value = object_new(proto, TSV_HEAP_OBJECT);
  add_private(&as_object(value)->private_elements, self,
              text_encoder_brand_key(), PRIVATE_FIELD,
              from_str(text_encoder_encoding_name()));
  return value;
}

static tsv text_encoder_receiver_error(tsv receiver, tsstr *key,
                                       const char *message) {
  if (nullish(receiver))
    return property_type_error(receiver, key, "Cannot read properties of ",
                               " (reading '");
  return type_error(message);
}

TEXT_ENCODER_NATIVE(encoding) {
  if (!text_encoder_branded(receiver))
    return text_encoder_receiver_error(
        receiver, text_encoder_brand_key(),
        "Cannot read private member #encoding from an object whose class did "
        "not declare it");
  return from_str(text_encoder_encoding_name());
}

TEXT_ENCODER_NATIVE(encode) {
  if (!text_encoder_branded(receiver))
    return text_encoder_receiver_error(
        receiver, ascii("TextEncoder"),
        "Receiver must be an instance of class TextEncoder");
  tsv input = array_argument(args, n, 0);
  tsstr *str = input == TSV_UNDEFINED ? empty_string() : to_string(input);
  if (!str)
    return TSV_EXCEPTION;
  size_t length = TEXT_ENCODED_LENGTH(str->units, str->len);
  tsv result = typed_array_allocate(binary_array_prototypes[BIN_UINT8],
                                    BIN_UINT8, length);
  if (result == TSV_EXCEPTION || length == 0)
    return result;
  tsview *view = (tsview *)as_object(result);
  size_t written;
  TEXT_ENCODE(str->units, str->len, view_buffer(view)->bytes, length, &written);
  return result;
}

TEXT_ENCODER_NATIVE(encode_into) {
  tsv input = array_argument(args, n, 0);
  tsv dest = array_argument(args, n, 1);
  if (!is_str(input))
    return node_invalid_named_type("src", "argument", "of type string", input);
  if (!binary_brand(dest, TSV_HEAP_TYPED_ARRAY) ||
      ((tsview *)as_object(dest))->type != BIN_UINT8)
    return node_invalid_named_type("dest", "argument",
                                   "an instance of Uint8Array", dest);
  if (!text_encoder_branded(receiver))
    return text_encoder_receiver_error(
        receiver, ascii("TextEncoder"),
        "Receiver must be an instance of class TextEncoder");
  tsview *view = (tsview *)as_object(dest);
  uint64_t capacity;
  size_t read = 0, written = 0;
  if (view_byte_length(view, &capacity) && capacity != 0) {
    tsstr *str = as_str(input);
    read = TEXT_ENCODE(str->units, str->len,
                       view_buffer(view)->bytes + view->offset, capacity,
                       &written);
  }
  tsv result = tsllvm_rt_object_new();
  define(as_object(result), ascii("read"), from_d(read), DATA_PROPERTY);
  define(as_object(result), ascii("written"), from_d(written), DATA_PROPERTY);
  return result;
}

static tsv text_encoder_constructor(void) {
  if (REALM_STATE(text_encoder_constructor))
    return REALM_STATE(text_encoder_constructor);
  tsv proto = object_new(object_prototype, TSV_HEAP_OBJECT);
  tsv ctor = builtin_constructor(text_encoder_call, text_encoder_construct,
                                 "TextEncoder", 0, proto);
  REALM_STATE(text_encoder_constructor) = ctor;
  REALM_STATE(text_encoder_prototype) = proto;
  define(as_object(proto), well_known_toStringTag(),
         from_str(ascii("TextEncoder")), CONFIGURABLE);
  define(as_object(proto), ascii("encode"),
         native(text_encoder_encode, "encode", 0), DATA_PROPERTY);
  define(as_object(proto), ascii("encodeInto"),
         native(text_encoder_encode_into, "encodeInto", 2), DATA_PROPERTY);
  builtin_accessor_with_attrs(proto, ascii("encoding"),
                              native(text_encoder_encoding, "get encoding", 0),
                              TSV_UNDEFINED, ENUMERABLE | CONFIGURABLE);
  return ctor;
}

#undef TEXT_ENCODER_NATIVE

#undef TEXT_ENCODE
#undef TEXT_ENCODED_LENGTH
