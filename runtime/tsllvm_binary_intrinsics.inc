// Binary constructors share the intrinsic TypedArray prototype and the
// constructor table used by species and typed-array allocation.

static RT_COLD void init_binary_prototypes(void) {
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
#define TYPED_ARRAY_INTRINSIC(name, kind, shift)                               \
  builtin_##name##Prototype = binary_array_prototypes[kind] =                  \
      object_new(typed_array_proto, TSV_HEAP_OBJECT);
#include "tsllvm_typed_array_intrinsics.def"
#undef TYPED_ARRAY_INTRINSIC
}

static RT_COLD void finish_binary_prototypes(void) {
  binary_buffer_constructors[false] = builtin_ArrayBuffer;
  binary_buffer_constructors[true] = builtin_SharedArrayBuffer;
#define TYPED_ARRAY_INTRINSIC(name, kind, shift)                               \
  binary_array_constructors[kind] = builtin_##name;
#include "tsllvm_typed_array_intrinsics.def"
#undef TYPED_ARRAY_INTRINSIC

  for (unsigned i = 0; i < BIN_TYPE_COUNT; i++) {
    tsv ctor = binary_array_constructors[i];
    as_object(ctor)->properties.prototype = typed_array_constructor;
    tsstr *size = ascii("BYTES_PER_ELEMENT");
    tsv bytes = from_d(binary_element_size(i));
    define(as_object(ctor), size, bytes, 0);
    define(as_object(binary_array_prototypes[i]), size, bytes, 0);
  }
  // The secondary realm owns the native descriptor for the shared method.
  if (current_realm() != &primary_realm)
    tsllvm_rt_array_constructor();
  define(as_object(typed_array_proto), key_tostring(),
         (uintptr_t)&realm_array_intrinsics()[ARRAY_INTR_toString].method,
         WRITABLE | CONFIGURABLE | NATIVE_PROPERTY);
}
