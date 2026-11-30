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
}

static RT_COLD void finish_binary_prototypes(void) {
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
  // The secondary realm owns the native descriptor for the shared method.
  if (current_realm() != &primary_realm)
    tsllvm_rt_array_constructor();
  define(as_object(typed_array_proto), key_tostring(),
         (uintptr_t)&realm_array_intrinsics()[ARRAY_INTR_toString].method,
         WRITABLE | CONFIGURABLE | NATIVE_PROPERTY);
}
