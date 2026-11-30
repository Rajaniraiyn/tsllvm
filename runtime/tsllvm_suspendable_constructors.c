// Empty dynamic bodies use the same resume ABI as AOT-compiled bodies.
static tsv empty_resume(tsresume_frame *frame, uint64_t state, uint64_t kind,
                        tsv value) {
  (void)frame;
  (void)state;
  (void)kind;
  (void)value;
  return TSV_UNDEFINED;
}

#define SUSPENDABLE_CONSTRUCTOR(kind, name, prefix, init, run_empty)           \
  static tsv empty_##kind(tsv self, tsv receiver, const tsv *args,             \
                          uint64_t count, NATIVE_NEW_TARGET) {                 \
    (void)self;                                                                \
    (void)receiver;                                                            \
    (void)args;                                                                \
    (void)count;                                                               \
    return run_empty;                                                          \
  }                                                                            \
  static tsv create_##kind(tsv self, tsv receiver, const tsv *args,            \
                           uint64_t count, tsv new_target) {                   \
    (void)receiver;                                                            \
    if (count)                                                                 \
      return reject_dynamic_function(args, count);                             \
    tsv prototype =                                                            \
        dynamic_function_prototype(self, new_target, kind##_prototype);        \
    if (prototype == TSV_EXCEPTION)                                            \
      return prototype;                                                        \
    tsv source = from_str(ascii(prefix " anonymous(\n) {\n\n}"));              \
    tsv function = tsllvm_rt_closure(                                          \
        empty_##kind, from_str(ascii("anonymous")), source, 0, false, 0);      \
    tsllvm_rt_##kind(function);                                                \
    as_object(function)->properties.prototype = prototype;                     \
    return function;                                                           \
  }                                                                            \
  static tsv make_##kind##_constructor(tsv prototype) {                        \
    tsv constructor = builtin_constructor_with_attrs(                          \
        create_##kind, create_##kind, #name, 1, prototype, CONFIGURABLE);      \
    as_object(constructor)->properties.prototype = builtin_Function;           \
    return constructor;                                                        \
  }                                                                            \
  static tsv kind##_constructor_value(const tsv *args, uint64_t count) {       \
    (void)args;                                                                \
    (void)count;                                                               \
    init();                                                                    \
    return kind##_constructor;                                                 \
  }

SUSPENDABLE_CONSTRUCTOR(generator_function, GeneratorFunction, "function*",
                        init_generator_intrinsics,
                        tsllvm_rt_frame_create(self, empty_resume, 0))
SUSPENDABLE_CONSTRUCTOR(async_function, AsyncFunction, "async function",
                        init_async_function,
                        tsllvm_rt_async_run(tsllvm_rt_async_frame(empty_resume,
                                                                  0)))
SUSPENDABLE_CONSTRUCTOR(async_generator_function, AsyncGeneratorFunction,
                        "async function*", init_async_generator,
                        tsllvm_rt_async_generator_create(self, empty_resume, 0))

#undef SUSPENDABLE_CONSTRUCTOR
