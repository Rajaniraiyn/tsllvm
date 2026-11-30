// The frame is owned by the branded iterator. A state is consumed before
// entering the compiled resume function, including during reentrant calls.
enum { RESUME_NEXT, RESUME_RETURN, RESUME_THROW };
enum { FRAME_RUNNING = -1, FRAME_COMPLETED = -2 };

typedef struct {
  tsrealm *realm;
  int64_t state;
  bool forwarded_result;
} tsresume_frame;

typedef tsv (*tsresume)(tsresume_frame *, uint64_t, uint64_t, tsv);

static tsv resume_in_realm(tsresume resume, tsresume_frame *frame,
                           uint64_t state, uint64_t kind, tsv input) {
  tsrealm *saved = active_realm;
  if (RT_LINKED(TSLLVM_LINK_REALMS))
    active_realm = frame->realm;
  tsv result = resume(frame, state, kind, input);
  active_realm = saved;
  return result;
}

typedef struct {
  tsobject object;
  tsresume resume;
  tsresume_frame frame;
} tsgenerator;

static tsv generator_resume(tsv receiver, const tsv *args, uint64_t count,
                            uint64_t kind) {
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

  // A negative token represents an activation with no parked successor.
  frame->state = FRAME_RUNNING;
  tsv result = resume_in_realm(generator->resume, frame, (uint64_t)previous,
                               kind, input);
  if (frame->state == FRAME_RUNNING) {
    frame->state = FRAME_COMPLETED;
    return result == TSV_EXCEPTION ? result : iterator_result(result, true);
  }
  return frame->forwarded_result ? result : iterator_result(result, false);
}

#define GENERATOR_RESUME_METHOD(name, kind, arity, key)                        \
  static tsv generator_##name(tsv self __attribute__((unused)), tsv receiver,  \
                              const tsv *args, uint64_t count,                 \
                              tsv new_target __attribute__((unused))) {        \
    return generator_resume(receiver, args, count, kind);                      \
  }

#include "tsllvm_intrinsics.def"
#undef GENERATOR_RESUME_METHOD

static RT_COLD void install_generator_methods(tsv prototype, tscode code_next,
                                              tscode code_return,
                                              tscode code_throw) {
#define GENERATOR_RESUME_METHOD(name, kind, arity, key)                        \
  define(as_object(prototype), key, native(code_##name, #name, arity),         \
         WRITABLE | CONFIGURABLE);
#include "tsllvm_intrinsics.def"
#undef GENERATOR_RESUME_METHOD
}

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
  install_generator_methods(generator_prototype, generator_next,
                            generator_return, generator_throw);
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

tsv tsllvm_rt_frame_create(tsv function, tsresume resume, uint64_t slots) {
  tsv prototype = get_property(function, key_prototype());
  if (!is_object(prototype))
    prototype = generator_prototype;
  tsgenerator *generator =
      heap_alloc(sizeof *generator + slots * sizeof(uint64_t));
  *generator = (tsgenerator){.object = {.header = {0, 0, TSV_HEAP_GENERATOR},
                                        .properties = {.prototype = prototype}},
                             .resume = resume,
                             .frame.realm = current_realm()};
  tsv result = (uintptr_t)generator;
#if !TSV_USE_JSC
  result |= TSV_NANBOX_OBJECT;
#endif
  return result;
}

tsresume_frame *tsllvm_rt_frame_ref(tsv generator) {
  return &((tsgenerator *)as_object(generator))->frame;
}

uint64_t tsllvm_rt_frame_load(tsresume_frame *frame, uint64_t slot) {
  return ((uint64_t *)(frame + 1))[slot];
}

void tsllvm_rt_frame_store(tsresume_frame *frame, uint64_t slot,
                           uint64_t value) {
  ((uint64_t *)(frame + 1))[slot] = value;
}

tsv tsllvm_rt_frame_suspend(tsresume_frame *frame, uint64_t state, tsv value,
                            uint64_t forwarded_result) {
  frame->state = state;
  frame->forwarded_result = forwarded_result;
  return value;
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
  if (!is_function(method)) {
    array_callback_error(method);
    return TSV_EXCEPTION;
  }
  tsv result = enter_callable(method, iterator, &value, 1, TSV_UNDEFINED);
  if (result == TSV_EXCEPTION)
    return result;
  if (!is_object(result))
    return PROPERTY_ERROR(ascii("Iterator result "), diagnostic_value(result),
                          ascii(" is not an object"));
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

double tsllvm_rt_number_unbox(tsv value) { return to_d(value); }
tsv tsllvm_rt_number_box(double value) { return from_d(value); }
