// Included by the registry after the ordinary object operations.

static tsv builtin_BooleanPrototype, builtin_NumberPrototype;
static tsv builtin_StringPrototype, builtin_SymbolPrototype;
static tsv builtin_BigIntPrototype;

static tsv primitive_prototype(tsv value) {
  init_intrinsics();
  if (is_str(value))
    return builtin_StringPrototype;
  if (is_symbol(value))
    return builtin_SymbolPrototype;
  if (is_num(value))
    return builtin_NumberPrototype;
  if (is_bigint(value))
    return builtin_BigIntPrototype;
  if (value == TSV_TRUE || value == TSV_FALSE)
    return builtin_BooleanPrototype;
  return TSV_UNDEFINED;
}

static tsstr *string_slice(tsstr *str, uint32_t begin, uint32_t end) {
  if (!begin && end == str->len)
    return str;
  tsstr *slice = str_alloc(end - begin);
  memcpy(slice->units, str->units + begin, (end - begin) * sizeof(uint16_t));
  return slice;
}

static tsv new_box(tsv value, tsv proto) {
  if (proto == TSV_UNDEFINED) {
    type_error("Cannot convert undefined or null to object");
    return TSV_EXCEPTION;
  }
  tsv box = object_new(proto, TSV_HEAP_OBJECT);
  tsobject *obj = as_object(box);
  obj->wrapped = value;
  obj->has_wrapped = true;
  if (is_str(value)) {
    tsstr *text = as_str(value);
    for (uint32_t i = 0; i < text->len; i++)
      define(obj, num_to_str(i), from_str(string_slice(text, i, i + 1)),
             ENUMERABLE);
    define(obj, key_length(), from_d(text->len), 0);
  }
  return box;
}

static tsv box_primitive(tsv value) {
  return new_box(value, primitive_prototype(value));
}

static tsv box_primitive_prototype(tsv value) {
  return new_box(value, object_prototype);
}

static tsv to_object(tsv value) {
  return is_object(value) ? value : box_primitive(value);
}

static tsv object_call(tsv self, tsv receiver, const tsv *args, uint64_t n,
                       NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  if (new_target != TSV_UNDEFINED && new_target != self) {
    tsv prototype = get_property(new_target, key_prototype());
    if (prototype == TSV_EXCEPTION)
      return prototype;
    return object_new(is_object(prototype) ? prototype : object_prototype,
                      TSV_HEAP_OBJECT);
  }
  tsv value = tsllvm_rt_arg(args, n, 0);
  return nullish(value) ? tsllvm_rt_object_new() : to_object(value);
}

static tsv boolean_call(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return from_bool(truthy(tsllvm_rt_arg(args, n, 0)));
}

static tsv number_call(tsv self, tsv receiver, const tsv *args, uint64_t n,
                       NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  if (!n)
    return from_d(0);
  tsv value = tsllvm_rt_unary_tonumeric(args[0]);
  return is_bigint(value) ? from_d(bigint_to_double(value)) : value;
}

static tsv string_call(tsv self, tsv receiver, const tsv *args, uint64_t n,
                       NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  if (!n)
    return from_str(empty_string());
  if (is_symbol(args[0])) {
    tsstr *text = symbol_description_string(as_str(args[0]));
    return text ? from_str(text) : TSV_EXCEPTION;
  }
  return tsllvm_rt_unary_tostring(args[0]);
}

static tsv primitive_construct(tsv self, tsv receiver, const tsv *args,
                               uint64_t n, NATIVE_NEW_TARGET) {
  tsv value = as_function(self)->code(self, receiver, args, n, TSV_UNDEFINED);
  if (value == TSV_EXCEPTION)
    return value;
  tsv prototype = get_property(new_target, key_prototype());
  if (prototype == TSV_EXCEPTION)
    return prototype;
  return new_box(value,
                 is_object(prototype) ? prototype : primitive_prototype(value));
}

static tsv string_construct(tsv self, tsv receiver, const tsv *args, uint64_t n,
                            NATIVE_NEW_TARGET) {
  if (n && is_symbol(args[0]))
    return tsllvm_rt_unary_tostring(args[0]);
  return primitive_construct(self, receiver, args, n, new_target);
}

static tsv unbox(tsv receiver) {
  if (!is_object(receiver))
    return receiver;
  tsobject *obj = as_object(receiver);
  return obj->has_wrapped ? obj->wrapped : TSV_UNDEFINED;
}

static tsv builtin_receiver_error(tsv self, const char *owner) {
  tsstr *name = as_str(as_function(self)->name);
  char ascii_name[32];
  for (uint32_t i = 0; i < name->len; i++)
    ascii_name[i] = (char)name->units[i];
  ascii_name[name->len] = 0;
  char message[144];
  snprintf(message, sizeof message,
           "%s.prototype.%s requires that 'this' be a %s", owner, ascii_name,
           owner);
  type_error(message);
  return TSV_EXCEPTION;
}

static tsv boolean_value(tsv self, tsv receiver, const tsv *args, uint64_t n,
                         NATIVE_NEW_TARGET) {
  (void)args;
  (void)n;
  tsv value = unbox(receiver);
  return value == TSV_TRUE || value == TSV_FALSE
             ? value
             : builtin_receiver_error(self, "Boolean");
}

static tsv boolean_string(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          NATIVE_NEW_TARGET) {
  tsv value = boolean_value(self, receiver, args, n, TSV_UNDEFINED);
  return value == TSV_EXCEPTION ? value : tsllvm_rt_unary_tostring(value);
}

static tsv number_value(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        NATIVE_NEW_TARGET) {
  (void)args;
  (void)n;
  tsv value = unbox(receiver);
  return is_num(value) ? value : builtin_receiver_error(self, "Number");
}

#include "tsllvm_bigint_builtins.c"
#include "tsllvm_number_builtins.inc"

static tsv number_string(tsv self, tsv receiver, const tsv *args, uint64_t n,
                         NATIVE_NEW_TARGET) {
  tsv value = number_value(self, receiver, NULL, 0, TSV_UNDEFINED);
  if (value == TSV_EXCEPTION)
    return value;
  tsv radix = tsllvm_rt_arg(args, n, 0);
  if (radix != TSV_UNDEFINED) {
    radix = tsllvm_rt_unary_plus(radix);
    if (radix == TSV_EXCEPTION)
      return radix;
    double r = trunc(to_d(radix));
    if (!(r >= 2 && r <= 36)) {
      const char msg[] = "toString() radix argument must be between 2 and 36";
      tsllvm_rt_throw_error("RangeError", 10, msg, sizeof msg - 1);
      return TSV_EXCEPTION;
    }
    if (r != 10 && isfinite(to_d(value)) && to_d(value) != 0) {
      // NumberToString radix conversion is supplied by the numeric formatter.
      return number_radix_string(to_d(value), (unsigned)r);
    }
  }
  return tsllvm_rt_unary_tostring(value);
}

static tsv string_value(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        NATIVE_NEW_TARGET) {
  (void)args;
  (void)n;
  tsv value = unbox(receiver);
  return is_str(value) ? value : builtin_receiver_error(self, "String");
}

static tsv function_has_instance(tsv self, tsv receiver, const tsv *args,
                                 uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  return ordinary_has_instance(tsllvm_rt_arg(args, n, 0), receiver);
}

#define NUMBER_TEST(name, condition)                                           \
  static tsv number_is_##name(tsv self, tsv this, const tsv *args, uint64_t n, \
                              NATIVE_NEW_TARGET) {                             \
    (void)self;                                                                \
    (void)this;                                                                \
    tsv value = tsllvm_rt_arg(args, n, 0);                                     \
    if (!is_num(value))                                                        \
      return TSV_FALSE;                                                        \
    double x = to_d(value);                                                    \
    return from_bool(condition);                                               \
  }
NUMBER_TEST(finite, isfinite(x))
NUMBER_TEST(nan, isnan(x))
NUMBER_TEST(integer, isfinite(x) && trunc(x) == x)
NUMBER_TEST(safe_integer, fabs(x) <= 9007199254740991.0 && trunc(x) == x)
#undef NUMBER_TEST

#include "tsllvm_object_builtins.inc"
#include "tsllvm_string_builtins.inc"
#include "tsllvm_symbol_builtins.inc"

#include "tsllvm_function_builtins.inc"
#include "tsllvm_reflect.inc"

static tsv builtin_ObjectPrototype, builtin_FunctionPrototype;
static tsv builtin_TypedArray, builtin_TypedArrayPrototype;
static tsv builtin_ArrayBufferPrototype, builtin_SharedArrayBufferPrototype,
    builtin_DataViewPrototype;
static tsv builtin_Int8ArrayPrototype, builtin_Uint8ArrayPrototype,
    builtin_Uint8ClampedArrayPrototype, builtin_Int16ArrayPrototype,
    builtin_Uint16ArrayPrototype, builtin_Int32ArrayPrototype,
    builtin_Uint32ArrayPrototype, builtin_Float16ArrayPrototype,
    builtin_Float32ArrayPrototype, builtin_Float64ArrayPrototype,
    builtin_BigInt64ArrayPrototype, builtin_BigUint64ArrayPrototype;
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)          \
  static tsv builtin_##name;
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#include "tsllvm_intrinsics.def"
#undef WELL_KNOWN
#undef ALIAS
#undef CONSOLE
#undef CONSTRUCTOR
#undef METHOD

#include "tsllvm_regexp_protocol.inc"

#include "tsllvm_collections.c"
#include "tsllvm_date.c"
#include "tsllvm_iterator_helpers.c"

#include "tsllvm_intrinsic_array_results.inc"

#include "tsllvm_dynamic_code.inc"

static tsv builtin_constructor_with_attrs(tscode call, tscode construct,
                                          const char *name, uint64_t arity,
                                          tsv prototype,
                                          unsigned constructor_attrs) {
  tsv fn = native(call, name, arity);
  as_function(fn)->construct = construct;
  init_function(fn);
  define(as_object(fn), key_prototype(), prototype, 0);
  define(as_object(prototype), key_constructor(), fn, constructor_attrs);
  return fn;
}

static tsv builtin_constructor(tscode call, tscode construct, const char *name,
                               uint64_t arity, tsv prototype) {
  return builtin_constructor_with_attrs(call, construct, name, arity, prototype,
                                        WRITABLE | CONFIGURABLE);
}

static void init_core_intrinsics(void) {
  builtin_ObjectPrototype = object_prototype;
  builtin_FunctionPrototype = function_prototype;
  builtin_BooleanPrototype = box_primitive_prototype(TSV_FALSE);
  builtin_NumberPrototype = box_primitive_prototype(from_d(0));
  builtin_StringPrototype = box_primitive_prototype(from_str(empty_string()));
  builtin_SymbolPrototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  builtin_RegExpPrototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  builtin_IteratorPrototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  init_collection_prototypes();
  builtin_WrappedIteratorPrototype =
      object_new(builtin_IteratorPrototype, TSV_HEAP_OBJECT);
  builtin_IteratorHelperPrototype =
      object_new(builtin_IteratorPrototype, TSV_HEAP_OBJECT);
  builtin_RegExpStringIteratorPrototype =
      object_new(builtin_IteratorPrototype, TSV_HEAP_OBJECT);
  builtin_ArrayBufferPrototype = array_buffer_proto =
      object_new(object_prototype, TSV_HEAP_OBJECT);
  builtin_SharedArrayBufferPrototype = shared_buffer_proto =
      object_new(object_prototype, TSV_HEAP_OBJECT);
  builtin_DataViewPrototype = data_view_proto =
      object_new(object_prototype, TSV_HEAP_OBJECT);
  builtin_TypedArrayPrototype = typed_array_proto =
      object_new(object_prototype, TSV_HEAP_OBJECT);
  builtin_TypedArray = typed_array_constructor = builtin_constructor(
      ta_abstract_call, ta_abstract_call, "TypedArray", 0, typed_array_proto);
  builtin_Int8ArrayPrototype = binary_array_prototypes[BIN_INT8] =
      object_new(typed_array_proto, TSV_HEAP_OBJECT);
  builtin_Uint8ArrayPrototype = binary_array_prototypes[BIN_UINT8] =
      object_new(typed_array_proto, TSV_HEAP_OBJECT);
  builtin_Uint8ClampedArrayPrototype =
      binary_array_prototypes[BIN_UINT8_CLAMPED] =
          object_new(typed_array_proto, TSV_HEAP_OBJECT);
  builtin_Int16ArrayPrototype = binary_array_prototypes[BIN_INT16] =
      object_new(typed_array_proto, TSV_HEAP_OBJECT);
  builtin_Uint16ArrayPrototype = binary_array_prototypes[BIN_UINT16] =
      object_new(typed_array_proto, TSV_HEAP_OBJECT);
  builtin_Int32ArrayPrototype = binary_array_prototypes[BIN_INT32] =
      object_new(typed_array_proto, TSV_HEAP_OBJECT);
  builtin_Uint32ArrayPrototype = binary_array_prototypes[BIN_UINT32] =
      object_new(typed_array_proto, TSV_HEAP_OBJECT);
  builtin_Float16ArrayPrototype = binary_array_prototypes[BIN_FLOAT16] =
      object_new(typed_array_proto, TSV_HEAP_OBJECT);
  builtin_Float32ArrayPrototype = binary_array_prototypes[BIN_FLOAT32] =
      object_new(typed_array_proto, TSV_HEAP_OBJECT);
  builtin_Float64ArrayPrototype = binary_array_prototypes[BIN_FLOAT64] =
      object_new(typed_array_proto, TSV_HEAP_OBJECT);
  builtin_BigInt64ArrayPrototype = binary_array_prototypes[BIN_BIGINT64] =
      object_new(typed_array_proto, TSV_HEAP_OBJECT);
  builtin_BigUint64ArrayPrototype = binary_array_prototypes[BIN_BIGUINT64] =
      object_new(typed_array_proto, TSV_HEAP_OBJECT);
  builtin_BigIntPrototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  builtin_DatePrototype = object_new(object_prototype, TSV_HEAP_OBJECT);
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)          \
  builtin_##name = builtin_constructor(handler, construct_handler, #name,      \
                                       arity, builtin_##name##Prototype);
#define METHOD(owner, name, arity, handler, effects)                           \
  define(as_object(builtin_##owner), ascii(#name),                             \
         native(handler, #name, arity), WRITABLE | CONFIGURABLE);
#define LAZY_METHOD(owner, name, arity, handler, effects)                      \
  do {                                                                         \
    static tsnative_method method = {#name, arity, handler, 0};                \
    define(as_object(builtin_##owner), ascii(#name), (uintptr_t)&method,       \
           WRITABLE | CONFIGURABLE | NATIVE_PROPERTY);                         \
  } while (0);
#define ALIAS(owner, name, target)                                             \
  define(as_object(builtin_##owner), ascii(#name),                             \
         get_property(builtin_##owner, ascii(#target)),                        \
         WRITABLE | CONFIGURABLE);
#define SYMBOL_METHOD(owner, name, arity, handler, effects, flags)             \
  define(as_object(builtin_##owner), well_known_##name(),                      \
         native(handler, "[Symbol." #name "]", arity), flags);
#define SYMBOL_ALIAS(owner, symbol, target)                                    \
  define(as_object(builtin_##owner), well_known_##symbol(),                    \
         get_property(builtin_##owner, ascii(#target)),                        \
         WRITABLE | CONFIGURABLE);
#define INTRINSIC_TAG(owner, tag)                                              \
  define(as_object(builtin_##owner), well_known_toStringTag(),                 \
         from_str(ascii(tag)), CONFIGURABLE);
#define NUMBER_CONSTANT(name, value)                                           \
  define(as_object(builtin_Number), ascii(#name), from_d(value), 0);
#define ACCESSOR(owner, name, get, set, effects)                               \
  builtin_accessor(builtin_##owner, ascii(#name),                              \
                   native(get, "get " #name, 0),                               \
                   native(set, "set " #name, 1));
#define SYMBOL_ACCESSOR(owner, name, get, set, effects)                        \
  builtin_accessor(builtin_##owner, well_known_##name(),                       \
                   native(get, "get [Symbol." #name "]", 0),                   \
                   native(set, "set [Symbol." #name "]", 1));
#define GETTER(owner, name, handler, effects)                                  \
  builtin_getter(builtin_##owner, ascii(#name), handler, "get " #name);
#define SYMBOL_GETTER(owner, name, handler, effects)                           \
  builtin_getter(builtin_##owner, well_known_##name(), handler,                \
                 "get [Symbol." #name "]");
#define WELL_KNOWN(name)                                                       \
  define(as_object(builtin_Symbol), ascii(#name),                              \
         from_key(well_known_##name()), 0);
#include "tsllvm_intrinsics.def"
#undef LAZY_METHOD
#undef NUMBER_CONSTANT
#undef SYMBOL_ACCESSOR
#undef ACCESSOR
#undef INTRINSIC_TAG
#undef SYMBOL_ALIAS
#undef SYMBOL_GETTER
#undef GETTER
#undef SYMBOL_METHOD
#undef WELL_KNOWN
#undef ALIAS
#undef CONSOLE
#undef CONSTRUCTOR
#undef METHOD
  watch_collection_iterators();
  binary_buffer_constructors[false] = builtin_ArrayBuffer;
  binary_buffer_constructors[true] = builtin_SharedArrayBuffer;
  binary_array_constructors[BIN_INT8] = builtin_Int8Array;
  binary_array_constructors[BIN_UINT8] = builtin_Uint8Array;
  binary_array_constructors[BIN_UINT8_CLAMPED] = builtin_Uint8ClampedArray;
  binary_array_constructors[BIN_INT16] = builtin_Int16Array;
  binary_array_constructors[BIN_UINT16] = builtin_Uint16Array;
  binary_array_constructors[BIN_INT32] = builtin_Int32Array;
  binary_array_constructors[BIN_UINT32] = builtin_Uint32Array;
  binary_array_constructors[BIN_FLOAT16] = builtin_Float16Array;
  binary_array_constructors[BIN_FLOAT32] = builtin_Float32Array;
  binary_array_constructors[BIN_FLOAT64] = builtin_Float64Array;
  binary_array_constructors[BIN_BIGINT64] = builtin_BigInt64Array;
  binary_array_constructors[BIN_BIGUINT64] = builtin_BigUint64Array;

  for (unsigned i = 0; i < BIN_TYPE_COUNT; i++) {
    tsv ctor = binary_array_constructors[i];
    as_object(ctor)->properties.prototype = typed_array_constructor;
    tsstr *size = ascii("BYTES_PER_ELEMENT");
    tsv bytes = from_d(binary_element_size(i));
    define(as_object(ctor), size, bytes, 0);
    define(as_object(binary_array_prototypes[i]), size, bytes, 0);
  }
  define(as_object(typed_array_proto), key_tostring(),
         (uintptr_t)&array_intrinsics[ARRAY_INTR_toString].method,
         WRITABLE | CONFIGURABLE | NATIVE_PROPERTY);
  watch_property(as_object(builtin_IteratorPrototype), well_known_iterator(),
                 &iterator_identity_cell);
}
