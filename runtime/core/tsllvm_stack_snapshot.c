// Source records outlive the native frames that published them.
struct tsstack_snapshot {
  tsv formatted;
  size_t count;
  const uint8_t *sites[];
};

STATIC_STR(snapshot_stack_key, "stack")
STATIC_STR(snapshot_private_key, "[[ErrorStackData]]")
STATIC_STR(snapshot_accessors_key, "[[ErrorStackAccessors]]")
STATIC_STR(snapshot_newline, "\n")
STATIC_STR(snapshot_prepare_key, "prepareStackTrace")

tsv tsllvm_rt_realm_global(void);

static _Thread_local bool formatting_stack;

static tsprivate *own_stack_slot(tsobject *object) {
  return find_private(object->private_elements, TSV_UNDEFINED,
                      snapshot_private_key());
}

static tsstack_snapshot *find_stack_snapshot(tsv receiver, tsv *holder) {
  while (is_object(receiver) && !is_proxy(receiver)) {
    tsobject *object = as_object(receiver);
    tsprivate *slot = own_stack_slot(object);
    if (slot) {
      *holder = receiver;
      return slot->stack;
    }
    receiver = object->properties.prototype;
  }
  return NULL;
}

static tsv invoke_empty_stack_hook(tsv holder) {
  tsv global = tsllvm_rt_realm_global();
  tsv key = from_str(snapshot_prepare_key());
  tsv constructor = get_property(global, error_name());
  if (constructor == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  tsv hook = nullish(constructor)
                 ? TSV_UNDEFINED
                 : tsllvm_rt_object_get(constructor, key, NULL);
  if (hook == TSV_EXCEPTION)
    return TSV_EXCEPTION;

  const char *label = "globalThis.Error.prepareStackTrace";
  if (is_function(hook)) {
    constructor = get_property(global, error_name());
    if (constructor == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  } else {
    tsrealm *saved = enter_realm(&primary_realm);
    constructor = error_constructor(ERROR);
    leave_realm(saved);
    hook = tsllvm_rt_object_get(constructor, key, NULL);
    if (hook == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    if (!is_function(hook))
      return stack_error_header(holder);
    label = "MainContextError.prepareStackTrace";
  }

  // Node checks the member's type, then does a fresh lookup for the call.
  hook = tsllvm_rt_object_get(constructor, key, NULL);
  if (hook == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  tsv args[] = {holder, tsllvm_rt_array_new()};
  return tsllvm_rt_invoke(hook, constructor, args, 2, (const uint8_t *)label,
                          strlen(label));
}

static tsv format_stack_snapshot(tsv holder, const tsstack_snapshot *stack) {
  if (!stack->count && !formatting_stack) {
    formatting_stack = true;
    tsv result = invoke_empty_stack_hook(holder);
    formatting_stack = false;
    return result;
  }
  tsv header = stack_error_header(holder);
  if (header == TSV_EXCEPTION || !stack->count)
    return header;

  tsstr_builder text = {0};
  bool success = str_builder_append_string(&text, as_str(header));
  for (size_t i = 0; success && i < stack->count; ++i) {
    tsv frame = tsllvm_rt_stack_format_frame(stack->sites[i], false);
    success = str_builder_append_string(&text, snapshot_newline()) &&
              str_builder_append_string(&text, as_str(frame));
  }
  return str_builder_finish(&text, success);
}

static tsv stack_snapshot_get(tsv self, tsv receiver, const tsv *args,
                              uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  tsv holder = TSV_UNDEFINED;
  tsstack_snapshot *stack = find_stack_snapshot(receiver, &holder);
  if (!stack)
    return TSV_UNDEFINED;
  if (stack->formatted != TSV_HOLE)
    return stack->formatted;

  // Header formatting can invoke getters that replace the snapshot.
  tsheap_roots holder_root, stack_root;
  tsllvm_rt_heap_push_roots(&holder_root, &holder, 1, HEAP_ROOT_BOXED);
  tsllvm_rt_heap_push_roots(&stack_root, &stack, 1, HEAP_ROOT_RAW);
  tsv result = format_stack_snapshot(holder, stack);
  if (result != TSV_EXCEPTION)
    stack->formatted = result;
  tsllvm_rt_heap_pop_roots(&stack_root);
  tsllvm_rt_heap_pop_roots(&holder_root);
  return result;
}

static tsv stack_snapshot_set(tsv self, tsv receiver, const tsv *args,
                              uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  tsv holder = TSV_UNDEFINED;
  tsstack_snapshot *stack = find_stack_snapshot(receiver, &holder);
  if (stack)
    stack->formatted = tsllvm_rt_arg(args, count, 0);
  return TSV_UNDEFINED;
}

static tsaccessor stack_snapshot_accessors(tsv constructor) {
  tsprivate **slots = &as_object(constructor)->private_elements;
  tsstr *key = snapshot_accessors_key();
  tsprivate *slot = find_private(*slots, TSV_UNDEFINED, key);
  if (!slot) {
    slot =
        add_private(slots, TSV_UNDEFINED, key, PRIVATE_ACCESSOR, TSV_UNDEFINED);
    slot->accessor.get = native(stack_snapshot_get, "", 0);
    slot->accessor.set = native(stack_snapshot_set, "", 1);
  }
  return slot->accessor;
}

static tsv stack_capture_limit(tsv constructor) {
  for (tsv current = constructor; is_object(current) && !is_proxy(current);) {
    tsobject *object = object_storage(current);
    uint64_t slot = own_slot(object, key_stack_trace_limit());
    if (slot != MISSING_SLOT)
      return slot_flags(object, slot) & (ACCESSOR | NAMESPACE_EXPORT)
                 ? TSV_UNDEFINED
                 : get_own(object, slot, current);
    current = object->properties.prototype;
  }
  return TSV_UNDEFINED;
}

static const tsstack_frame *first_stack_frame(tsv skip) {
  if (!is_function(skip) || is_proxy(skip) ||
      bound_target(skip) != TSV_UNDEFINED)
    return stack_top;
  for (const tsstack_frame *frame = stack_top; frame; frame = frame->caller)
    if (frame->identity == skip)
      return frame->caller;
  return NULL;
}

static tsstack_snapshot *snapshot_active_stack(tsv limit, tsv skip) {
  bool enabled = is_num(limit);
  double remaining = enabled ? trunc(to_d(limit)) : 0;
  const tsstack_frame *first = remaining > 0 ? first_stack_frame(skip) : NULL;
  size_t count = 0;
  for (const tsstack_frame *frame = first; frame && remaining > 0;
       frame = frame->caller) {
    if (frame->site) {
      ++count;
      --remaining;
    }
  }

  if (count > (SIZE_MAX - sizeof(tsstack_snapshot)) / sizeof(const uint8_t *))
    abort();
  tsstack_snapshot *stack = heap_alloc_layout(
      sizeof *stack + count * sizeof stack->sites[0], HEAP_STACK_SNAPSHOT);
  stack->formatted = enabled ? TSV_HOLE : TSV_UNDEFINED;
  stack->count = count;
  size_t i = 0;
  for (const tsstack_frame *frame = first; i < count; frame = frame->caller)
    if (frame->site)
      stack->sites[i++] = frame->site;
  return stack;
}

tsv tsllvm_rt_stack_capture(tsv target, tsv skip) {
  if (!is_object(target) || is_proxy(target)) {
    type_error("invalid_argument");
    return TSV_EXCEPTION;
  }
  tsobject *object = object_storage(target);
  tsstr *key = snapshot_stack_key();
  if (object->properties.nonextensible)
    return define_error(key, DEFINE_NOT_EXTENSIBLE);

  tsv constructor = error_constructor(ERROR);
  tsaccessor accessor = stack_snapshot_accessors(constructor);
  requested_descriptor desc = {
      .present = ENUMERABLE | CONFIGURABLE | HAS_GET | HAS_SET,
      .flags = CONFIGURABLE,
      .get = accessor.get,
      .set = accessor.set,
  };
  if (define_own_or_throw(target, key, desc) == TSV_EXCEPTION)
    return TSV_EXCEPTION;

  tsstack_snapshot *stack =
      snapshot_active_stack(stack_capture_limit(constructor), skip);
  tsprivate *slot = own_stack_slot(object);
  if (!slot)
    slot = add_private(&object->private_elements, TSV_UNDEFINED,
                       snapshot_private_key(), PRIVATE_STACK, TSV_UNDEFINED);
  slot->stack = stack;
  return TSV_UNDEFINED;
}
