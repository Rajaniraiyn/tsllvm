// Realm-local mutable state. Frozen specifications, native bodies and isolate
// resources live outside this record.
typedef struct tswatchpoint tswatchpoint;
typedef struct tsaccessor *tsaccessor_ptr;

struct tswatchlink {
  tswatchlink *next;
  tswatchpoint *point;
};

// A watchpoint covers one key, or with `indices` every array index key.
struct tswatchpoint {
  tswatchlink first;
  tsstr *key;
  bool valid;
  bool indices;
};

#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
enum {
#define ERROR_CONSTRUCTOR(name, kind) kind,
#include "../abi/tsllvm_intrinsics.def"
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
  struct tsrealm *next;
  tsrealm_lexical *lexicals;
#define REALM_FIELD(type, name, suffix) type state_##name suffix;
#include "tsllvm_realm_state.def"
  struct tsintrinsic *state_intrinsics;
  struct tsarray_intrinsic *array_methods;
} tsrealm;

// The console compiler compiles out some fields' users but keeps their
// primary storage.
#define REALM_FIELD(type, name, suffix)                                        \
  static type primary_##name suffix __attribute__((unused));
#include "tsllvm_realm_state.def"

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

// Keep primary fields as independent globals so the linker can drop families
// and specialize their addresses before optimizing ordinary executables.
#define REALM_STORAGE(realm, name)                                             \
  (*((realm) == &primary_realm ? &primary_##name : &(realm)->state_##name))
#define REALM_STATE(name) REALM_STORAGE(current_realm(), name)

#define object_prototype REALM_STATE(object_prototype)
#define function_prototype REALM_STATE(function_prototype)
#define error_constructors REALM_STATE(error_constructors)
#define error_prototypes REALM_STATE(error_prototypes)
#define array_prototype REALM_STATE(array_prototype)
#define array_constructor REALM_STATE(array_constructor)
#define array_buffer_proto REALM_STATE(array_buffer_proto)
#define shared_buffer_proto REALM_STATE(shared_buffer_proto)
#define data_view_proto REALM_STATE(data_view_proto)
#define typed_array_proto REALM_STATE(typed_array_proto)
#define typed_array_constructor REALM_STATE(typed_array_constructor)
#define binary_array_prototypes REALM_STATE(binary_array_prototypes)
#define binary_array_constructors REALM_STATE(binary_array_constructors)
#define binary_buffer_constructors REALM_STATE(binary_buffer_constructors)
#define builtin_BooleanPrototype REALM_STATE(builtin_BooleanPrototype)
#define builtin_NumberPrototype REALM_STATE(builtin_NumberPrototype)
#define builtin_StringPrototype REALM_STATE(builtin_StringPrototype)
#define builtin_SymbolPrototype REALM_STATE(builtin_SymbolPrototype)
#define builtin_BigIntPrototype REALM_STATE(builtin_BigIntPrototype)
#define builtin_ObjectPrototype REALM_STATE(builtin_ObjectPrototype)
#define builtin_FunctionPrototype REALM_STATE(builtin_FunctionPrototype)
#define builtin_TypedArray REALM_STATE(builtin_TypedArray)
#define builtin_TypedArrayPrototype REALM_STATE(builtin_TypedArrayPrototype)
#define builtin_ArrayBufferPrototype REALM_STATE(builtin_ArrayBufferPrototype)
#define builtin_SharedArrayBufferPrototype                                     \
  REALM_STATE(builtin_SharedArrayBufferPrototype)
#define builtin_DataViewPrototype REALM_STATE(builtin_DataViewPrototype)
#define builtin_Int8ArrayPrototype REALM_STATE(builtin_Int8ArrayPrototype)
#define builtin_Uint8ArrayPrototype REALM_STATE(builtin_Uint8ArrayPrototype)
#define builtin_Uint8ClampedArrayPrototype                                     \
  REALM_STATE(builtin_Uint8ClampedArrayPrototype)
#define builtin_Int16ArrayPrototype REALM_STATE(builtin_Int16ArrayPrototype)
#define builtin_Uint16ArrayPrototype REALM_STATE(builtin_Uint16ArrayPrototype)
#define builtin_Int32ArrayPrototype REALM_STATE(builtin_Int32ArrayPrototype)
#define builtin_Uint32ArrayPrototype REALM_STATE(builtin_Uint32ArrayPrototype)
#define builtin_Float16ArrayPrototype REALM_STATE(builtin_Float16ArrayPrototype)
#define builtin_Float32ArrayPrototype REALM_STATE(builtin_Float32ArrayPrototype)
#define builtin_Float64ArrayPrototype REALM_STATE(builtin_Float64ArrayPrototype)
#define builtin_BigInt64ArrayPrototype                                         \
  REALM_STATE(builtin_BigInt64ArrayPrototype)
#define builtin_BigUint64ArrayPrototype                                        \
  REALM_STATE(builtin_BigUint64ArrayPrototype)
#define builtin_MapPrototype REALM_STATE(builtin_MapPrototype)
#define builtin_SetPrototype REALM_STATE(builtin_SetPrototype)
#define builtin_WeakMapPrototype REALM_STATE(builtin_WeakMapPrototype)
#define builtin_WeakSetPrototype REALM_STATE(builtin_WeakSetPrototype)
#define builtin_WeakRefPrototype REALM_STATE(builtin_WeakRefPrototype)
#define builtin_FinalizationRegistryPrototype                                  \
  REALM_STATE(builtin_FinalizationRegistryPrototype)
#define builtin_MapIteratorPrototype REALM_STATE(builtin_MapIteratorPrototype)
#define builtin_SetIteratorPrototype REALM_STATE(builtin_SetIteratorPrototype)
#define map_iterator_next_cell REALM_STATE(map_iterator_next_cell)
#define set_iterator_next_cell REALM_STATE(set_iterator_next_cell)
#define map_iterator_absent_return REALM_STATE(map_iterator_absent_return)
#define set_iterator_absent_return REALM_STATE(set_iterator_absent_return)
#define builtin_DatePrototype REALM_STATE(builtin_DatePrototype)
#define builtin_DisposableStackPrototype                                       \
  REALM_STATE(builtin_DisposableStackPrototype)
#define builtin_RegExpPrototype REALM_STATE(builtin_RegExpPrototype)
#define builtin_RegExpStringIteratorPrototype                                  \
  REALM_STATE(builtin_RegExpStringIteratorPrototype)
#define builtin_IteratorPrototype REALM_STATE(builtin_IteratorPrototype)
#define array_iterator_prototype REALM_STATE(array_iterator_prototype)
#define string_iterator_prototype REALM_STATE(string_iterator_prototype)
#define array_iterable REALM_STATE(array_iterable)
#define array_iterator_next REALM_STATE(array_iterator_next)
#define array_prototypes_index_free REALM_STATE(array_prototypes_index_free)
#define iterator_identity_cell REALM_STATE(iterator_identity_cell)
#define array_iterator_absent_return REALM_STATE(array_iterator_absent_return)
#define builtin_Iterator REALM_STATE(builtin_Iterator)
#define builtin_WrappedIteratorPrototype                                       \
  REALM_STATE(builtin_WrappedIteratorPrototype)
#define builtin_IteratorHelperPrototype                                        \
  REALM_STATE(builtin_IteratorHelperPrototype)
#define generator_prototype REALM_STATE(generator_prototype)
#define generator_function_prototype REALM_STATE(generator_function_prototype)
#define generator_function_constructor                                         \
  REALM_STATE(generator_function_constructor)
#define generator_next_cell REALM_STATE(generator_next_cell)
#define async_iterator_prototype REALM_STATE(async_iterator_prototype)
#define async_generator_prototype REALM_STATE(async_generator_prototype)
#define async_generator_function_prototype                                     \
  REALM_STATE(async_generator_function_prototype)
#define async_generator_function_constructor                                   \
  REALM_STATE(async_generator_function_constructor)
#define async_function_prototype REALM_STATE(async_function_prototype)
#define async_function_constructor REALM_STATE(async_function_constructor)
#define promise_constructor REALM_STATE(promise_constructor)
#define async_disposable_stack_constructor                                     \
  REALM_STATE(async_disposable_stack_constructor)
#define async_disposable_stack_prototype                                       \
  REALM_STATE(async_disposable_stack_prototype)
#define promise_prototype REALM_STATE(promise_prototype)
#define promise_then_cell REALM_STATE(promise_then_cell)
#define promise_constructor_cell REALM_STATE(promise_constructor_cell)
#define aggregate_error_constructor REALM_STATE(aggregate_error_constructor)
#define aggregate_error_prototype REALM_STATE(aggregate_error_prototype)
#define realm_eval REALM_STATE(realm_eval)
#define realm_global REALM_STATE(realm_global)
#define realm_console REALM_STATE(realm_console)
#define console_binding REALM_STATE(console_binding)
#define math_binding REALM_STATE(math_binding)
#define json_record_to_json REALM_STATE(json_record_to_json)
#define namespace_binding_JSON REALM_STATE(namespace_binding_JSON)
#define namespace_binding_Reflect REALM_STATE(namespace_binding_Reflect)
#define namespace_binding_Atomics REALM_STATE(namespace_binding_Atomics)
#define builtin_Object REALM_STATE(builtin_Object)
#define builtin_Boolean REALM_STATE(builtin_Boolean)
#define builtin_Number REALM_STATE(builtin_Number)
#define builtin_String REALM_STATE(builtin_String)
#define builtin_Symbol REALM_STATE(builtin_Symbol)
#define builtin_RegExp REALM_STATE(builtin_RegExp)
#define builtin_BigInt REALM_STATE(builtin_BigInt)
#define builtin_Map REALM_STATE(builtin_Map)
#define builtin_Set REALM_STATE(builtin_Set)
#define builtin_WeakMap REALM_STATE(builtin_WeakMap)
#define builtin_WeakSet REALM_STATE(builtin_WeakSet)
#define builtin_WeakRef REALM_STATE(builtin_WeakRef)
#define builtin_ArrayBuffer REALM_STATE(builtin_ArrayBuffer)
#define builtin_DataView REALM_STATE(builtin_DataView)
#define builtin_Int8Array REALM_STATE(builtin_Int8Array)
#define builtin_Uint8Array REALM_STATE(builtin_Uint8Array)
#define builtin_Int16Array REALM_STATE(builtin_Int16Array)
#define builtin_Uint16Array REALM_STATE(builtin_Uint16Array)
#define builtin_Int32Array REALM_STATE(builtin_Int32Array)
#define builtin_Uint32Array REALM_STATE(builtin_Uint32Array)
#define builtin_Float16Array REALM_STATE(builtin_Float16Array)
#define builtin_Float32Array REALM_STATE(builtin_Float32Array)
#define builtin_Float64Array REALM_STATE(builtin_Float64Array)
#define builtin_Function REALM_STATE(builtin_Function)
#define builtin_Date REALM_STATE(builtin_Date)
#define builtin_DisposableStack REALM_STATE(builtin_DisposableStack)
#define builtin_Proxy REALM_STATE(builtin_Proxy)
#define builtin_FinalizationRegistry REALM_STATE(builtin_FinalizationRegistry)
#define builtin_SharedArrayBuffer REALM_STATE(builtin_SharedArrayBuffer)
#define builtin_Uint8ClampedArray REALM_STATE(builtin_Uint8ClampedArray)
#define builtin_BigInt64Array REALM_STATE(builtin_BigInt64Array)
#define builtin_BigUint64Array REALM_STATE(builtin_BigUint64Array)
