typedef struct {
  tsobject object;
  tsresume_frame frame;
} tsgenerator;

#ifndef TSLLVM_CONSOLE_COMPILER
STATIC_STR(generator_stack_name_key, "[[GeneratorStackName]]")

static tsv generator_stack_type(tsv receiver) {
  tsprivate *name = find_private(as_object(receiver)->private_elements,
                                 TSV_UNDEFINED, generator_stack_name_key());
  return name ? name->value : from_str(ascii("Generator"));
}
#endif

static tsv generator_resume(tsv self, tsv receiver, const tsv *args,
                            uint64_t count, uint64_t kind, bool certified) {
  if (!is_plain_object(receiver) ||
      as_object(receiver)->header.kind != TSV_HEAP_GENERATOR) {
    const char *method = kind == RESUME_NEXT    ? "next"
                         : kind == RESUME_THROW ? "throw"
                                                : "return";
    return PROPERTY_ERROR(ascii("Method [Generator].prototype."), ascii(method),
                          ascii(" called on incompatible receiver "),
                          is_array(receiver) ? ascii("[object Array]")
                                             : diagnostic_value(receiver));
  }
  tsgenerator *generator = (tsgenerator *)as_object(receiver);
  tsresume_frame *frame = &generator->frame;
  int64_t previous = frame->state;
  if (previous == FRAME_RUNNING) {
    type_error("Generator is already running");
    return TSV_EXCEPTION;
  }
  tsv input = tsllvm_rt_arg(args, count, 0);
  if (previous == FRAME_COMPLETED || (!previous && kind != RESUME_NEXT)) {
    frame->state = FRAME_COMPLETED;
    if (kind == RESUME_THROW) {
      tsllvm_rt_raise(input);
      return TSV_EXCEPTION;
    }
    return iterator_result(kind == RESUME_RETURN ? input : TSV_UNDEFINED, true);
  }

  tsv result;
#ifndef TSLLVM_CONSOLE_COMPILER
  tsstack_frame scope;
  if (RT_LINKED(TSLLVM_LINK_STACKS)) {
    const void *site = kind == RESUME_NEXT ? (const void *)&node_generator_next
                       : kind == RESUME_THROW
                           ? (const void *)&node_generator_throw
                           : (const void *)&node_generator_return;
    tsllvm_rt_stack_enter_with_receiver(&scope, site, self, receiver);
  }
#else
  (void)self;
#endif
  bool completed =
      frame_resume_managed(frame, generator, kind, input, &result, certified);
#ifndef TSLLVM_CONSOLE_COMPILER
  if (RT_LINKED(TSLLVM_LINK_STACKS))
    tsllvm_rt_stack_leave(&scope);
#endif
  if (completed)
    return result == TSV_EXCEPTION ? result : iterator_result(result, true);
  return frame->forwarded_result ? result : iterator_result(result, false);
}

#define GENERATOR_METHOD(name, kind)                                           \
  static tsv generator_##name(tsv self, tsv receiver, const tsv *args,         \
                              uint64_t count,                                  \
                              tsv new_target __attribute__((unused))) {        \
    return generator_resume(self, receiver, args, count, kind, false);         \
  }

GENERATOR_METHOD(next, RESUME_NEXT)
GENERATOR_METHOD(return, RESUME_RETURN)
GENERATOR_METHOD(throw, RESUME_THROW)
#undef GENERATOR_METHOD

#ifndef TSLLVM_CONSOLE_COMPILER
tsv tsllvm_rt_invoke_generator_resume(tsv callee, tsv receiver, const tsv *args,
                                      uint64_t count, const uint8_t *label,
                                      int64_t length) {
  if (!is_function(callee) || !is_plain_object(receiver) ||
      as_object(receiver)->header.kind != TSV_HEAP_GENERATOR)
    return invoke_checked(callee, receiver, args, count, label, length);

  tsfunction *function = as_function(callee);
  uint64_t kind;
  if (function->code == generator_next)
    kind = RESUME_NEXT;
  else if (function->code == generator_return)
    kind = RESUME_RETURN;
  else if (function->code == generator_throw)
    kind = RESUME_THROW;
  else
    return call_js(callee, receiver, args, count);

  tsrealm *saved = enter_realm(function->realm);
  tsv result = generator_resume(callee, receiver, args, count, kind, true);
  leave_realm(saved);
  return result;
}
#endif

static void init_generator_intrinsics(void) {
  if (generator_prototype)
    return;
  init_iterator_intrinsics();
  generator_function_prototype =
      object_new(function_prototype, TSV_HEAP_OBJECT);
  generator_prototype = object_new(builtin_IteratorPrototype, TSV_HEAP_OBJECT);
  define(as_object(generator_function_prototype), key_prototype(),
         generator_prototype, CONFIGURABLE);
  define(as_object(generator_prototype), key_constructor(),
         generator_function_prototype, CONFIGURABLE);
  define(as_object(generator_function_prototype), well_known_toStringTag(),
         from_str(ascii("GeneratorFunction")), CONFIGURABLE);
#ifndef TSLLVM_CONSOLE_COMPILER
  generator_function_constructor =
      make_generator_function_constructor(generator_function_prototype);
#endif
  define(as_object(generator_prototype), well_known_toStringTag(),
         from_str(ascii("Generator")), CONFIGURABLE);
#define GENERATOR_PROTOTYPE_METHODS
#define METHOD(owner, name, arity, entry, effects)                             \
  install_builtin_method(generator_prototype, #name, entry, arity);
#include "../abi/tsllvm_intrinsics.def"
#undef GENERATOR_PROTOTYPE_METHODS
  watch_property(as_object(generator_prototype), key_next(),
                 &generator_next_cell);
}

tsv tsllvm_rt_generator_function(tsv value) {
  init_generator_intrinsics();
  init_function(value);
  tsobject *function = as_object(value);
  function->properties.prototype = generator_function_prototype;
  define(function, key_prototype(),
         object_new(generator_prototype, TSV_HEAP_OBJECT), WRITABLE);
  return value;
}

tsv tsllvm_rt_frame_create(tsv function, tsresume resume, uint64_t slots,
                           const uint8_t *edges) {
  tsv prototype = get_property(function, key_prototype());
  if (!is_object(prototype))
    prototype = generator_prototype;
  size_t bytes = frame_slot_bytes(slots, sizeof(tsgenerator));
  tsgenerator *generator =
      heap_alloc_layout(sizeof *generator + bytes, HEAP_GENERATOR);
  *generator =
      (tsgenerator){.object = {.header = {0, 0, TSV_HEAP_GENERATOR},
                               .properties = {.prototype = prototype}}};
  frame_init(&generator->frame, resume, edges, bytes);
#ifndef TSLLVM_CONSOLE_COMPILER
  if (RT_LINKED(TSLLVM_LINK_STACKS) && is_function(function) &&
      !is_proxy(function)) {
    tsv name = as_function(function)->name;
    if (is_str(name) && as_str(name)->len)
      add_private(&generator->object.private_elements, TSV_UNDEFINED,
                  generator_stack_name_key(), PRIVATE_FIELD, name);
  }
#endif
  tsv result = (uintptr_t)generator;
#if !TSV_USE_JSC
  result |= TSV_NANBOX_OBJECT;
#endif
  return result;
}

tsresume_frame *tsllvm_rt_frame_ref(tsv generator) {
  return &((tsgenerator *)as_object(generator))->frame;
}

tsv tsllvm_rt_delegate_step(tsiterator_record *record, uint64_t kind,
                            tsv value) {
  tsv iterator = record->iterator;
  tsv method = record->next;
  if (kind != RESUME_NEXT) {
    method = get_property(iterator, kind == RESUME_RETURN ? key_return()
                                                          : ascii("throw"));
    if (method == TSV_EXCEPTION)
      return method;
    if (nullish(method)) {
      if (kind == RESUME_RETURN) {
        record->done = true;
        return iterator_result(value, true);
      }
      tsv closed = iterator_close(record);
      if (closed == TSV_EXCEPTION)
        return closed;
      type_error("The iterator does not provide a 'throw' method.");
      return TSV_EXCEPTION;
    }
  }
  tsv result =
      iterator_require_result(iterator_call(method, iterator, &value, 1));
  if (result == TSV_EXCEPTION)
    return result;
  tsv done = get_property(result, key_done());
  if (done == TSV_EXCEPTION)
    return done;
  record->done = truthy(done);
  return result;
}

tsv tsllvm_rt_generator_fold_guard(tsv function, tsv accumulator, tsv limit) {
  if (!is_num(accumulator) || !is_num(limit) || !generator_next_cell.valid ||
      !iterator_identity_cell.valid)
    return TSV_FALSE;
  // Generator functions have a non-configurable own data property named
  // "prototype". The known-callee proof makes reading it here nonobservable.
  tsv prototype = get_property(function, key_prototype());
  if (!is_object(prototype))
    prototype = generator_prototype;
  uint64_t slot;
  return from_bool(lookup(prototype, key_next(), &slot) ==
                       as_object(generator_prototype) &&
                   lookup(prototype, well_known_iterator(), &slot) ==
                       as_object(builtin_IteratorPrototype));
}

__attribute__((const)) double tsllvm_rt_number_unbox(tsv value) {
  return to_d(value);
}
tsv tsllvm_rt_number_box(double value) { return from_d(value); }
