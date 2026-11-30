// Included by the intrinsic registry after shared property and call dispatch.

typedef enum {
  DISPOSER_RECEIVER,
  DISPOSER_ARGUMENT,
  DISPOSER_SYNC_SCOPE,
  DISPOSER_SYNC_FALLBACK,
} tsdisposer_mode;

typedef struct tsdisposable_resource {
  struct tsdisposable_resource *previous;
  tsv value, method;
  tsdisposer_mode mode;
} tsdisposable_resource;

typedef struct {
  tsobject object;
  tsdisposable_resource *resources;
  bool disposed;
} tsdisposable_stack;

static tsdisposable_stack *disposable_stack_new_kind(tsv prototype,
                                                     tsheapkind kind) {
  tsdisposable_stack *stack =
      heap_alloc_layout(sizeof *stack, HEAP_DISPOSABLE_STACK);
  *stack =
      (tsdisposable_stack){.object = {.header = {0, 0, kind},
                                      .properties = {.prototype = prototype}}};
  return stack;
}

static tsdisposable_stack *disposable_stack_new(tsv prototype) {
  return disposable_stack_new_kind(prototype, TSV_HEAP_DISPOSABLE_STACK);
}

static tsdisposable_stack *require_disposable_stack(tsv value, tsheapkind kind,
                                                    const char *method,
                                                    bool pending) {
  if (!has_object_kind(value, kind)) {
    PROPERTY_ERROR(ascii("Method "), ascii(method),
                   ascii(" called on incompatible receiver "),
                   call_diagnostic_value(value));
    return NULL;
  }
  tsdisposable_stack *stack = (tsdisposable_stack *)as_object(value);
  if (pending && stack->disposed) {
    tsstr *message = str_concat(
        ascii("Cannot call "),
        str_concat(ascii(method),
                   ascii(" on an already-disposed DisposableStack")));
    throw_boxed_error(REFERENCE_ERROR, from_str(message));
    return NULL;
  }
  return stack;
}

static void add_disposable_resource(tsdisposable_resource **resources,
                                    tsv value, tsv method,
                                    tsdisposer_mode mode) {
  tsdisposable_resource *resource =
      heap_alloc_layout(sizeof *resource, HEAP_DISPOSABLE_RESOURCE);
  *resource = (tsdisposable_resource){*resources, value, method, mode};
  *resources = resource;
}

static tsv call_disposer(const tsdisposable_resource *resource) {
  return resource->mode == DISPOSER_ARGUMENT
             ? call_js(resource->method, TSV_UNDEFINED, &resource->value, 1)
             : call_js(resource->method, resource->value, NULL, 0);
}

static tsv append_disposal_error(tsv error, tsv current) {
  if (error == TSV_HOLE)
    return current;
  tsv args[] = {current, error,
                from_str(ascii("An error was suppressed during disposal"))};
  return make_suppressed_error(args, 3);
}

static tsv disposable_callback(tsdisposable_stack *stack, tsv value,
                               tsv callback, tsdisposer_mode mode) {
  if (!is_function(callback))
    return PROPERTY_ERROR(call_diagnostic_value(callback),
                          ascii(" is not a function"));
  add_disposable_resource(&stack->resources, value, callback, mode);
  return value;
}

static tsv move_disposable_stack(tsdisposable_stack *stack, tsv prototype) {
  tsdisposable_stack *moved =
      disposable_stack_new_kind(prototype, stack->object.header.kind);
  moved->resources = stack->resources;
  stack->resources = NULL;
  stack->disposed = true;
  return boxed_object(moved);
}

static tsv sync_dispose_method(tsv value) {
  if (nullish(value))
    return TSV_UNDEFINED;
  if (!is_object(value))
    return type_error("An object is expected with `using` declarations");
  tsv method = get_property(value, well_known_dispose());
  if (method == TSV_EXCEPTION || is_function(method))
    return method;
  return type_error("Symbol(Symbol.dispose) is not a function");
}

// A hole represents the absence of a throw completion. A JS throw can carry
// undefined and must still combine with errors from earlier registrations.
static tsv dispose_resources_sync(tsdisposable_resource *resource, tsv error) {
#ifndef TSLLVM_CONSOLE_COMPILER
  tsheap_roots records, pending;
  tsllvm_rt_heap_push_roots(&records, &resource, 1, HEAP_ROOT_RAW);
  tsllvm_rt_heap_push_roots(&pending, &error, 1, HEAP_ROOT_BOXED);
#endif
  bool failed = false;
  while (resource) {
    tsv result = call_disposer(resource);
    resource = resource->previous;
    if (result != TSV_EXCEPTION)
      continue;
    failed = true;
    error = append_disposal_error(error, tsllvm_rt_take_exception());
  }
#ifndef TSLLVM_CONSOLE_COMPILER
  tsllvm_rt_heap_pop_roots(&pending);
  tsllvm_rt_heap_pop_roots(&records);
#endif
  if (!failed)
    return TSV_UNDEFINED;
  tsllvm_rt_raise(error);
  return TSV_EXCEPTION;
}

tsdisposable_resource **
tsllvm_rt_disposal_scope_open(tsdisposable_resource **storage) {
  if (!storage)
    storage = heap_alloc_layout(sizeof *storage, HEAP_DISPOSAL_SCOPE);
  *storage = NULL;
  return storage;
}

tsv tsllvm_rt_disposal_scope_add(tsdisposable_resource **storage, tsv value) {
  tsv method = sync_dispose_method(value);
  if (method == TSV_EXCEPTION)
    return method;
  if (method != TSV_UNDEFINED)
    add_disposable_resource(storage, value, method, DISPOSER_SYNC_SCOPE);
  return TSV_UNDEFINED;
}

tsv tsllvm_rt_disposal_scope_close(tsdisposable_resource **storage, tsv error,
                                   uint64_t has_error, uint64_t persistent) {
  (void)persistent;
  tsdisposable_resource *resources = *storage;
  *storage = NULL;
  return dispose_resources_sync(resources, has_error ? error : TSV_HOLE);
}

#define DISPOSABLE_NATIVE(name)                                                \
  static tsv disposable_stack_##name(                                          \
      tsv self __attribute__((unused)), tsv receiver __attribute__((unused)),  \
      const tsv *args __attribute__((unused)),                                 \
      uint64_t count __attribute__((unused)), NATIVE_NEW_TARGET)

DISPOSABLE_NATIVE(call) {
  return type_error("Constructor DisposableStack requires 'new'");
}

DISPOSABLE_NATIVE(construct) {
  tsv prototype =
      CONSTRUCTOR_PROTOTYPE(new_target, builtin_DisposableStackPrototype);
  if (prototype == TSV_EXCEPTION)
    return prototype;
  return boxed_object(disposable_stack_new(prototype));
}

DISPOSABLE_NATIVE(use) {
  tsdisposable_stack *stack =
      require_disposable_stack(receiver, TSV_HEAP_DISPOSABLE_STACK,
                               "DisposableStack.prototype.use", true);
  if (!stack)
    return TSV_EXCEPTION;
  tsv value = tsllvm_rt_arg(args, count, 0);
  tsv method = sync_dispose_method(value);
  if (method == TSV_EXCEPTION)
    return method;
  // A getter can dispose or move the stack during method lookup.
  if (method != TSV_UNDEFINED && !stack->disposed)
    add_disposable_resource(&stack->resources, value, method,
                            DISPOSER_RECEIVER);
  return value;
}

DISPOSABLE_NATIVE(dispose) {
  tsdisposable_stack *stack =
      require_disposable_stack(receiver, TSV_HEAP_DISPOSABLE_STACK,
                               "DisposableStack.prototype.dispose", false);
  if (!stack)
    return TSV_EXCEPTION;
  if (stack->disposed)
    return TSV_UNDEFINED;
  stack->disposed = true;
  tsdisposable_resource *resources = stack->resources;
  stack->resources = NULL;
  return dispose_resources_sync(resources, TSV_HOLE);
}

DISPOSABLE_NATIVE(adopt) {
  tsdisposable_stack *stack =
      require_disposable_stack(receiver, TSV_HEAP_DISPOSABLE_STACK,
                               "DisposableStack.prototype.adopt", true);
  if (!stack)
    return TSV_EXCEPTION;
  tsv value = tsllvm_rt_arg(args, count, 0);
  tsv callback = tsllvm_rt_arg(args, count, 1);
  return disposable_callback(stack, value, callback, DISPOSER_ARGUMENT);
}

DISPOSABLE_NATIVE(defer) {
  tsdisposable_stack *stack =
      require_disposable_stack(receiver, TSV_HEAP_DISPOSABLE_STACK,
                               "DisposableStack.prototype.defer", true);
  if (!stack)
    return TSV_EXCEPTION;
  tsv callback = tsllvm_rt_arg(args, count, 0);
  return disposable_callback(stack, TSV_UNDEFINED, callback, DISPOSER_RECEIVER);
}

DISPOSABLE_NATIVE(move) {
  tsdisposable_stack *stack =
      require_disposable_stack(receiver, TSV_HEAP_DISPOSABLE_STACK,
                               "DisposableStack.prototype.move", true);
  return stack ? move_disposable_stack(stack, builtin_DisposableStackPrototype)
               : TSV_EXCEPTION;
}

DISPOSABLE_NATIVE(disposed) {
  tsdisposable_stack *stack =
      require_disposable_stack(receiver, TSV_HEAP_DISPOSABLE_STACK,
                               "get DisposableStack.prototype.disposed", false);
  return stack ? from_bool(stack->disposed) : TSV_EXCEPTION;
}

#undef DISPOSABLE_NATIVE
