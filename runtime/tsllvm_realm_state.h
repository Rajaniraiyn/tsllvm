// Realm-local mutable state. Frozen specifications, native bodies and isolate
// resources live outside this record.
typedef struct tswatchpoint tswatchpoint;

struct tswatchlink {
  tswatchlink *next;
  tswatchpoint *point;
};

struct tswatchpoint {
  tswatchlink first;
  tsstr *key;
  bool valid;
};

#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
enum {
#define ERROR_CONSTRUCTOR(name, kind) kind,
#include "tsllvm_intrinsics.def"
#undef ERROR_CONSTRUCTOR
  ERROR_COUNT
};

#undef CONSOLE
#undef CONSTRUCTOR
#undef METHOD
#undef ALIAS
#undef WELL_KNOWN

typedef struct tsrealm_lexical {
  struct tsrealm_lexical *next;
  tsstr *name;
  tsv value;
  bool constant;
} tsrealm_lexical;

typedef struct tsrealm {
  tsrealm_lexical *lexicals;
  tsv state_object_prototype, state_function_prototype;
  tsv state_error_constructors[ERROR_COUNT],
      state_error_prototypes[ERROR_COUNT];
  tsv state_array_prototype, state_array_constructor;
  tsv state_array_buffer_proto, state_shared_buffer_proto,
      state_data_view_proto, state_typed_array_proto,
      state_typed_array_constructor;
  tsv state_binary_array_prototypes[BIN_TYPE_COUNT];
  tsv state_binary_array_constructors[BIN_TYPE_COUNT];
  tsv state_binary_buffer_constructors[2];
  tsv state_builtin_BooleanPrototype, state_builtin_NumberPrototype;
  tsv state_builtin_StringPrototype, state_builtin_SymbolPrototype;
  tsv state_builtin_BigIntPrototype;
  tsv state_builtin_ObjectPrototype, state_builtin_FunctionPrototype;
  tsv state_builtin_TypedArray, state_builtin_TypedArrayPrototype;
  tsv state_builtin_ArrayBufferPrototype,
      state_builtin_SharedArrayBufferPrototype, state_builtin_DataViewPrototype;
  tsv state_builtin_Int8ArrayPrototype, state_builtin_Uint8ArrayPrototype,
      state_builtin_Uint8ClampedArrayPrototype,
      state_builtin_Int16ArrayPrototype, state_builtin_Uint16ArrayPrototype,
      state_builtin_Int32ArrayPrototype, state_builtin_Uint32ArrayPrototype,
      state_builtin_Float16ArrayPrototype, state_builtin_Float32ArrayPrototype,
      state_builtin_Float64ArrayPrototype, state_builtin_BigInt64ArrayPrototype,
      state_builtin_BigUint64ArrayPrototype;
  tsv state_builtin_MapPrototype, state_builtin_SetPrototype,
      state_builtin_WeakMapPrototype, state_builtin_WeakSetPrototype,
      state_builtin_WeakRefPrototype,
      state_builtin_FinalizationRegistryPrototype,
      state_builtin_MapIteratorPrototype, state_builtin_SetIteratorPrototype;
  tswatchpoint state_map_iterator_next_cell, state_set_iterator_next_cell;
  tswatchpoint state_map_iterator_absent_return,
      state_set_iterator_absent_return;
  tsv state_builtin_DatePrototype;
  tsv state_builtin_RegExpPrototype;
  tsv state_builtin_RegExpStringIteratorPrototype;
  tsv state_builtin_IteratorPrototype, state_array_iterator_prototype,
      state_string_iterator_prototype;
  tswatchpoint state_array_iterable, state_array_iterator_next,
      state_iterator_identity_cell;
  tswatchpoint state_array_iterator_absent_return;
  tsv state_builtin_Iterator, state_builtin_WrappedIteratorPrototype,
      state_builtin_IteratorHelperPrototype;
  tsv state_generator_prototype, state_generator_function_prototype;
  tsv state_generator_function_constructor;
  tswatchpoint state_generator_next_cell;
  tsv state_async_iterator_prototype;
  tsv state_async_generator_prototype, state_async_generator_function_prototype,
      state_async_generator_function_constructor;
  tsv state_async_function_prototype, state_async_function_constructor;
  tsv state_promise_constructor, state_promise_prototype;
  tswatchpoint state_promise_then_cell, state_promise_constructor_cell;
  tsv state_aggregate_error_constructor, state_aggregate_error_prototype;
  tsv state_realm_eval;
  tsv state_realm_global, state_realm_console;
  tswatchpoint state_console_binding, state_math_binding;
  tswatchpoint state_json_record_to_json;
  tsv constructors[INTRINSIC_COUNT];
  tswatchpoint state_namespace_binding_JSON;
  tswatchpoint state_namespace_binding_Reflect;
  struct tsintrinsic *state_intrinsics;
  struct tsarray_intrinsic *array_methods;
} tsrealm;

static tsrealm primary_realm;
static tsrealm *active_realm = &primary_realm;

#define current_realm()                                                        \
  (RT_LINKED(TSLLVM_LINK_REALMS) ? active_realm : &primary_realm)

// Null means that multi-realm switching has been linked out.
static inline tsrealm *capture_realm(void) {
  return RT_LINKED(TSLLVM_LINK_REALMS) ? active_realm : NULL;
}

static inline tsrealm *enter_realm(tsrealm *realm) {
  tsrealm *saved = capture_realm();
  if (RT_LINKED(TSLLVM_LINK_REALMS) && realm)
    active_realm = realm;
  return saved;
}

static inline void leave_realm(tsrealm *saved) {
  if (RT_LINKED(TSLLVM_LINK_REALMS))
    active_realm = saved;
}

#define object_prototype (current_realm()->state_object_prototype)
#define function_prototype (current_realm()->state_function_prototype)
#define error_constructors (current_realm()->state_error_constructors)
#define error_prototypes (current_realm()->state_error_prototypes)
#define array_prototype (current_realm()->state_array_prototype)
#define array_constructor (current_realm()->state_array_constructor)
#define array_buffer_proto (current_realm()->state_array_buffer_proto)
#define shared_buffer_proto (current_realm()->state_shared_buffer_proto)
#define data_view_proto (current_realm()->state_data_view_proto)
#define typed_array_proto (current_realm()->state_typed_array_proto)
#define typed_array_constructor (current_realm()->state_typed_array_constructor)
#define binary_array_prototypes (current_realm()->state_binary_array_prototypes)
#define binary_array_constructors                                              \
  (current_realm()->state_binary_array_constructors)
#define binary_buffer_constructors                                             \
  (current_realm()->state_binary_buffer_constructors)
#define builtin_BooleanPrototype                                               \
  (current_realm()->state_builtin_BooleanPrototype)
#define builtin_NumberPrototype (current_realm()->state_builtin_NumberPrototype)
#define builtin_StringPrototype (current_realm()->state_builtin_StringPrototype)
#define builtin_SymbolPrototype (current_realm()->state_builtin_SymbolPrototype)
#define builtin_BigIntPrototype (current_realm()->state_builtin_BigIntPrototype)
#define builtin_ObjectPrototype (current_realm()->state_builtin_ObjectPrototype)
#define builtin_FunctionPrototype                                              \
  (current_realm()->state_builtin_FunctionPrototype)
#define builtin_TypedArray (current_realm()->state_builtin_TypedArray)
#define builtin_TypedArrayPrototype                                            \
  (current_realm()->state_builtin_TypedArrayPrototype)
#define builtin_ArrayBufferPrototype                                           \
  (current_realm()->state_builtin_ArrayBufferPrototype)
#define builtin_SharedArrayBufferPrototype                                     \
  (current_realm()->state_builtin_SharedArrayBufferPrototype)
#define builtin_DataViewPrototype                                              \
  (current_realm()->state_builtin_DataViewPrototype)
#define builtin_Int8ArrayPrototype                                             \
  (current_realm()->state_builtin_Int8ArrayPrototype)
#define builtin_Uint8ArrayPrototype                                            \
  (current_realm()->state_builtin_Uint8ArrayPrototype)
#define builtin_Uint8ClampedArrayPrototype                                     \
  (current_realm()->state_builtin_Uint8ClampedArrayPrototype)
#define builtin_Int16ArrayPrototype                                            \
  (current_realm()->state_builtin_Int16ArrayPrototype)
#define builtin_Uint16ArrayPrototype                                           \
  (current_realm()->state_builtin_Uint16ArrayPrototype)
#define builtin_Int32ArrayPrototype                                            \
  (current_realm()->state_builtin_Int32ArrayPrototype)
#define builtin_Uint32ArrayPrototype                                           \
  (current_realm()->state_builtin_Uint32ArrayPrototype)
#define builtin_Float16ArrayPrototype                                          \
  (current_realm()->state_builtin_Float16ArrayPrototype)
#define builtin_Float32ArrayPrototype                                          \
  (current_realm()->state_builtin_Float32ArrayPrototype)
#define builtin_Float64ArrayPrototype                                          \
  (current_realm()->state_builtin_Float64ArrayPrototype)
#define builtin_BigInt64ArrayPrototype                                         \
  (current_realm()->state_builtin_BigInt64ArrayPrototype)
#define builtin_BigUint64ArrayPrototype                                        \
  (current_realm()->state_builtin_BigUint64ArrayPrototype)
#define builtin_MapPrototype (current_realm()->state_builtin_MapPrototype)
#define builtin_SetPrototype (current_realm()->state_builtin_SetPrototype)
#define builtin_WeakMapPrototype                                               \
  (current_realm()->state_builtin_WeakMapPrototype)
#define builtin_WeakSetPrototype                                               \
  (current_realm()->state_builtin_WeakSetPrototype)
#define builtin_WeakRefPrototype                                               \
  (current_realm()->state_builtin_WeakRefPrototype)
#define builtin_FinalizationRegistryPrototype                                  \
  (current_realm()->state_builtin_FinalizationRegistryPrototype)
#define builtin_MapIteratorPrototype                                           \
  (current_realm()->state_builtin_MapIteratorPrototype)
#define builtin_SetIteratorPrototype                                           \
  (current_realm()->state_builtin_SetIteratorPrototype)
#define map_iterator_next_cell (current_realm()->state_map_iterator_next_cell)
#define set_iterator_next_cell (current_realm()->state_set_iterator_next_cell)
#define map_iterator_absent_return                                             \
  (current_realm()->state_map_iterator_absent_return)
#define set_iterator_absent_return                                             \
  (current_realm()->state_set_iterator_absent_return)
#define builtin_DatePrototype (current_realm()->state_builtin_DatePrototype)
#define builtin_RegExpPrototype (current_realm()->state_builtin_RegExpPrototype)
#define builtin_RegExpStringIteratorPrototype                                  \
  (current_realm()->state_builtin_RegExpStringIteratorPrototype)
#define builtin_IteratorPrototype                                              \
  (current_realm()->state_builtin_IteratorPrototype)
#define array_iterator_prototype                                               \
  (current_realm()->state_array_iterator_prototype)
#define string_iterator_prototype                                              \
  (current_realm()->state_string_iterator_prototype)
#define array_iterable (current_realm()->state_array_iterable)
#define array_iterator_next (current_realm()->state_array_iterator_next)
#define iterator_identity_cell (current_realm()->state_iterator_identity_cell)
#define array_iterator_absent_return                                           \
  (current_realm()->state_array_iterator_absent_return)
#define builtin_Iterator (current_realm()->state_builtin_Iterator)
#define builtin_WrappedIteratorPrototype                                       \
  (current_realm()->state_builtin_WrappedIteratorPrototype)
#define builtin_IteratorHelperPrototype                                        \
  (current_realm()->state_builtin_IteratorHelperPrototype)
#define generator_prototype (current_realm()->state_generator_prototype)
#define generator_function_prototype                                           \
  (current_realm()->state_generator_function_prototype)
#define generator_function_constructor                                         \
  (current_realm()->state_generator_function_constructor)
#define generator_next_cell (current_realm()->state_generator_next_cell)
#define async_iterator_prototype                                               \
  (current_realm()->state_async_iterator_prototype)
#define async_generator_prototype                                              \
  (current_realm()->state_async_generator_prototype)
#define async_generator_function_prototype                                     \
  (current_realm()->state_async_generator_function_prototype)
#define async_generator_function_constructor                                   \
  (current_realm()->state_async_generator_function_constructor)
#define async_function_prototype                                               \
  (current_realm()->state_async_function_prototype)
#define async_function_constructor                                             \
  (current_realm()->state_async_function_constructor)
#define promise_constructor (current_realm()->state_promise_constructor)
#define promise_prototype (current_realm()->state_promise_prototype)
#define promise_then_cell (current_realm()->state_promise_then_cell)
#define promise_constructor_cell                                               \
  (current_realm()->state_promise_constructor_cell)
#define aggregate_error_constructor                                            \
  (current_realm()->state_aggregate_error_constructor)
#define aggregate_error_prototype                                              \
  (current_realm()->state_aggregate_error_prototype)
#define realm_eval (current_realm()->state_realm_eval)
#define realm_global (current_realm()->state_realm_global)
#define realm_console (current_realm()->state_realm_console)
#define console_binding (current_realm()->state_console_binding)
#define math_binding (current_realm()->state_math_binding)
#define json_record_to_json (current_realm()->state_json_record_to_json)
#define namespace_binding_JSON (current_realm()->state_namespace_binding_JSON)
#define namespace_binding_Reflect                                              \
  (current_realm()->state_namespace_binding_Reflect)
#define builtin_Object (current_realm()->constructors[INTR_Object])
#define builtin_Boolean (current_realm()->constructors[INTR_Boolean])
#define builtin_Number (current_realm()->constructors[INTR_Number])
#define builtin_String (current_realm()->constructors[INTR_String])
#define builtin_Symbol (current_realm()->constructors[INTR_Symbol])
#define builtin_RegExp (current_realm()->constructors[INTR_RegExp])
#define builtin_BigInt (current_realm()->constructors[INTR_BigInt])
#define builtin_Map (current_realm()->constructors[INTR_Map])
#define builtin_Set (current_realm()->constructors[INTR_Set])
#define builtin_WeakMap (current_realm()->constructors[INTR_WeakMap])
#define builtin_WeakSet (current_realm()->constructors[INTR_WeakSet])
#define builtin_WeakRef (current_realm()->constructors[INTR_WeakRef])
#define builtin_FinalizationRegistry                                           \
  (current_realm()->constructors[INTR_FinalizationRegistry])
#define builtin_ArrayBuffer (current_realm()->constructors[INTR_ArrayBuffer])
#define builtin_SharedArrayBuffer                                              \
  (current_realm()->constructors[INTR_SharedArrayBuffer])
#define builtin_DataView (current_realm()->constructors[INTR_DataView])
#define builtin_Int8Array (current_realm()->constructors[INTR_Int8Array])
#define builtin_Uint8Array (current_realm()->constructors[INTR_Uint8Array])
#define builtin_Uint8ClampedArray                                              \
  (current_realm()->constructors[INTR_Uint8ClampedArray])
#define builtin_Int16Array (current_realm()->constructors[INTR_Int16Array])
#define builtin_Uint16Array (current_realm()->constructors[INTR_Uint16Array])
#define builtin_Int32Array (current_realm()->constructors[INTR_Int32Array])
#define builtin_Uint32Array (current_realm()->constructors[INTR_Uint32Array])
#define builtin_Float16Array (current_realm()->constructors[INTR_Float16Array])
#define builtin_Float32Array (current_realm()->constructors[INTR_Float32Array])
#define builtin_Float64Array (current_realm()->constructors[INTR_Float64Array])
#define builtin_BigInt64Array                                                  \
  (current_realm()->constructors[INTR_BigInt64Array])
#define builtin_BigUint64Array                                                 \
  (current_realm()->constructors[INTR_BigUint64Array])
#define builtin_Function (current_realm()->constructors[INTR_Function])
#define builtin_Date (current_realm()->constructors[INTR_Date])
#define builtin_Proxy (current_realm()->constructors[INTR_Proxy])
