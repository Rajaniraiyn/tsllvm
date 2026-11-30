// The realm keeps these identities even if the corresponding property is
// replaced or deleted. Their storage is independent of the active JS frames.
#define CONSOLE(name, formatter, args, effects, specialization)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)

static void heap_mark_static_roots(tsheap_marker *marker) {
  static const tsv *const slots[] = {
      &realm_global,
      &realm_console,
      &realm_eval,
      &object_prototype,
      &function_prototype,
      &array_prototype,
      &array_constructor,
      &builtin_ObjectPrototype,
      &builtin_FunctionPrototype,
      &builtin_BooleanPrototype,
      &builtin_NumberPrototype,
      &builtin_StringPrototype,
      &builtin_SymbolPrototype,
      &builtin_BigIntPrototype,
      &builtin_DatePrototype,
      &builtin_RegExpPrototype,
      &builtin_RegExpStringIteratorPrototype,
      &builtin_Iterator,
      &builtin_IteratorPrototype,
      &builtin_WrappedIteratorPrototype,
      &builtin_IteratorHelperPrototype,
      &array_iterator_prototype,
      &string_iterator_prototype,
      &builtin_MapPrototype,
      &builtin_SetPrototype,
      &builtin_WeakMapPrototype,
      &builtin_WeakSetPrototype,
      &builtin_WeakRefPrototype,
      &builtin_FinalizationRegistryPrototype,
      &builtin_MapIteratorPrototype,
      &builtin_SetIteratorPrototype,
      &generator_prototype,
      &generator_function_prototype,
      &generator_function_constructor,
      &async_generator_prototype,
      &async_generator_function_prototype,
      &async_generator_function_constructor,
      &async_iterator_prototype,
      &async_function_prototype,
      &async_function_constructor,
      &promise_constructor,
      &promise_prototype,
      &aggregate_error_constructor,
      &aggregate_error_prototype,
      &builtin_TypedArray,
      &builtin_TypedArrayPrototype,
      &builtin_ArrayBufferPrototype,
      &builtin_SharedArrayBufferPrototype,
      &builtin_DataViewPrototype,
      &builtin_Int8ArrayPrototype,
      &builtin_Uint8ArrayPrototype,
      &builtin_Uint8ClampedArrayPrototype,
      &builtin_Int16ArrayPrototype,
      &builtin_Uint16ArrayPrototype,
      &builtin_Int32ArrayPrototype,
      &builtin_Uint32ArrayPrototype,
      &builtin_Float16ArrayPrototype,
      &builtin_Float32ArrayPrototype,
      &builtin_Float64ArrayPrototype,
      &builtin_BigInt64ArrayPrototype,
      &builtin_BigUint64ArrayPrototype,
      &array_buffer_proto,
      &shared_buffer_proto,
      &data_view_proto,
      &typed_array_proto,
      &typed_array_constructor,
      &timeout_prototype,
      &immediate_prototype,
      &host_process,
#define CONSTRUCTOR(name, arity, call, construct, effects) &builtin_##name,
#define TIMER_FUNCTION(name, arity, entry) &original_##name,
#include "tsllvm_intrinsics.def"
#undef TIMER_FUNCTION
#undef CONSTRUCTOR
  };
  for (size_t i = 0; i < sizeof slots / sizeof *slots; ++i)
    heap_mark_boxed(marker, *slots[i]);
  for (size_t i = 0; i < ERROR_COUNT; ++i) {
    heap_mark_boxed(marker, error_constructors[i]);
    heap_mark_boxed(marker, error_prototypes[i]);
  }
  for (size_t i = 0; i < BIN_TYPE_COUNT; ++i) {
    heap_mark_boxed(marker, binary_array_prototypes[i]);
    heap_mark_boxed(marker, binary_array_constructors[i]);
  }
  for (size_t i = 0; i < sizeof binary_buffer_constructors /
                             sizeof *binary_buffer_constructors;
       ++i)
    heap_mark_boxed(marker, binary_buffer_constructors[i]);
  for (size_t i = 0; i < INTRINSIC_COUNT; ++i) {
    heap_mark_boxed(marker, intrinsics[i].function);
    heap_mark_raw(marker, intrinsics[i].slot.key);
  }
  for (size_t i = 0; i < ARRAY_INTR_COUNT; ++i) {
    heap_mark_boxed(marker, array_intrinsics[i].method.value);
    heap_mark_raw(marker, array_intrinsics[i].lookup.key);
  }
  heap_mark_raw(marker, symbol_registry);
  for (const console_count *count = console_counts; count; count = count->next)
    heap_mark_raw(marker, count->label);
  for (const count_warning *warning = warning_head; warning;
       warning = warning->next)
    heap_mark_raw(marker, warning->label);
}

static void heap_mark_builtin_module(tsheap_marker *marker,
                                     const tsbuiltin_module *module) {
  heap_mark_boxed(marker, module->object);
  heap_mark_boxed(marker, module->error);
  if (module->cells) {
    heap_mark_raw(marker, module->cells);
    for (size_t i = 0; i < module->count; ++i) {
      heap_mark_raw(marker, module->cells[i].key);
      heap_mark_boxed(marker, module->cells[i].value);
    }
  }
}

static void heap_mark_builtin_modules(tsheap_marker *marker) {
#define CONSTRUCTOR(name, arity, call, construct, effects)
#define BUILTIN_MODULE(name, load, mode)                                       \
  heap_mark_builtin_module(marker, &builtin_module_##name);
#include "tsllvm_intrinsics.def"
#undef BUILTIN_MODULE
#undef CONSTRUCTOR
}

#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSOLE
