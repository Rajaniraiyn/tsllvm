// Included by the intrinsic registry after shared property and call dispatch.

typedef struct tsdisposable_resource {
  struct tsdisposable_resource *previous;
  tsv value, method;
  bool pass_value;
} tsdisposable_resource;

typedef struct {
  tsobject object;
  tsdisposable_resource *resources;
  bool disposed;
} tsdisposable_stack;

static tsdisposable_stack *disposable_stack_new(tsv prototype) {
  tsdisposable_stack *stack =
      heap_alloc_layout(sizeof *stack, HEAP_DISPOSABLE_STACK);
  *stack = (tsdisposable_stack){
      .object = {.header = {0, 0, TSV_HEAP_DISPOSABLE_STACK},
                 .properties = {.prototype = prototype}}};
  return stack;
}

static tsdisposable_stack *
require_disposable_stack(tsv value, const char *method, bool pending) {
  if (!has_object_kind(value, TSV_HEAP_DISPOSABLE_STACK)) {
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
                                    tsv value, tsv method, bool pass_value) {
  tsdisposable_resource *resource = xrealloc(NULL, sizeof *resource);
  heap_charge_allocation(sizeof *resource);
  *resource = (tsdisposable_resource){*resources, value, method, pass_value};
  *resources = resource;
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
  bool failed = false;
  while (resource) {
    tsdisposable_resource next = *resource;
    free(resource);
    resource = next.previous;
    tsv result = next.pass_value
                     ? call_js(next.method, TSV_UNDEFINED, &next.value, 1)
                     : call_js(next.method, next.value, NULL, 0);
    if (result != TSV_EXCEPTION)
      continue;
    failed = true;
    tsv current = tsllvm_rt_take_exception();
    if (error == TSV_HOLE) {
      error = current;
    } else {
      tsv args[] = {current, error,
                    from_str(ascii("An error was suppressed during disposal"))};
      error = make_suppressed_error(args, 3);
    }
  }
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
    add_disposable_resource(storage, value, method, false);
  return TSV_UNDEFINED;
}

tsv tsllvm_rt_disposal_scope_close(tsdisposable_resource **storage, tsv error,
                                   uint64_t has_error, uint64_t persistent) {
  tsdisposable_resource *resources = *storage;
  if (persistent)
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
      require_disposable_stack(receiver, "DisposableStack.prototype.use", true);
  if (!stack)
    return TSV_EXCEPTION;
  tsv value = tsllvm_rt_arg(args, count, 0);
  tsv method = sync_dispose_method(value);
  if (method == TSV_EXCEPTION)
    return method;
  // A getter can dispose or move the stack during method lookup.
  if (method != TSV_UNDEFINED && !stack->disposed)
    add_disposable_resource(&stack->resources, value, method, false);
  return value;
}

DISPOSABLE_NATIVE(dispose) {
  tsdisposable_stack *stack = require_disposable_stack(
      receiver, "DisposableStack.prototype.dispose", false);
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
  tsdisposable_stack *stack = require_disposable_stack(
      receiver, "DisposableStack.prototype.adopt", true);
  if (!stack)
    return TSV_EXCEPTION;
  tsv value = tsllvm_rt_arg(args, count, 0);
  tsv callback = tsllvm_rt_arg(args, count, 1);
  if (!is_function(callback))
    return PROPERTY_ERROR(call_diagnostic_value(callback),
                          ascii(" is not a function"));
  add_disposable_resource(&stack->resources, value, callback, true);
  return value;
}

DISPOSABLE_NATIVE(defer) {
  tsdisposable_stack *stack = require_disposable_stack(
      receiver, "DisposableStack.prototype.defer", true);
  if (!stack)
    return TSV_EXCEPTION;
  tsv callback = tsllvm_rt_arg(args, count, 0);
  if (!is_function(callback))
    return PROPERTY_ERROR(call_diagnostic_value(callback),
                          ascii(" is not a function"));
  add_disposable_resource(&stack->resources, TSV_UNDEFINED, callback, false);
  return TSV_UNDEFINED;
}

DISPOSABLE_NATIVE(move) {
  tsdisposable_stack *stack = require_disposable_stack(
      receiver, "DisposableStack.prototype.move", true);
  if (!stack)
    return TSV_EXCEPTION;
  tsdisposable_stack *moved =
      disposable_stack_new(builtin_DisposableStackPrototype);
  moved->resources = stack->resources;
  stack->resources = NULL;
  stack->disposed = true;
  return boxed_object(moved);
}

DISPOSABLE_NATIVE(disposed) {
  tsdisposable_stack *stack = require_disposable_stack(
      receiver, "get DisposableStack.prototype.disposed", false);
  return stack ? from_bool(stack->disposed) : TSV_EXCEPTION;
}

#undef DISPOSABLE_NATIVE
