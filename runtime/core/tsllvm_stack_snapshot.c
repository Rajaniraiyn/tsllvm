struct tsstack_snapshot {
  tsv formatted;
  size_t count;
  tsstack_snapshot_frame frames[];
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

static tsv format_default_stack(tsv holder, const tsstack_snapshot *stack);

static tsv call_stack_hook(tsv holder, const tsstack_snapshot *stack,
                           tsv constructor, tsv hook, const char *label) {
  tsprivate *prototype_slot = stack->count ? call_site_prototype_slot() : NULL;
  bool default_hook =
      !label || (is_function(hook) && !is_proxy(hook) &&
                 as_function(hook)->code == error_prepare_stack_trace);
  // The default formatter can consume PCs directly while the CallSite
  // prototype is unobservable. A prior hook may have customized coercion.
  if (default_hook && !prototype_slot)
    return format_default_stack(holder, stack);

  tsv rooted[] = {constructor, hook, holder, TSV_UNDEFINED};
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, rooted, 4, HEAP_ROOT_BOXED);
  rooted[3] = tsllvm_rt_array_new();
  if (stack->count) {
    tsv prototype =
        prototype_slot ? prototype_slot->value : make_call_site_prototype();
    for (size_t i = 0; i < stack->count; ++i) {
      tsv frame = make_call_site(prototype, &stack->frames[i]);
      if (tsllvm_rt_array_append(rooted[3], frame) == TSV_EXCEPTION) {
        tsllvm_rt_heap_pop_roots(&roots);
        return TSV_EXCEPTION;
      }
    }
  }
  tsv result = label ? tsllvm_rt_invoke(rooted[1], rooted[0], rooted + 2, 2,
                                        (const uint8_t *)label, strlen(label))
                     : error_prepare_stack_trace(TSV_UNDEFINED, TSV_UNDEFINED,
                                                 rooted + 2, 2, TSV_UNDEFINED);
  tsllvm_rt_heap_pop_roots(&roots);
  return result;
}

static tsv invoke_stack_hook(tsv holder, const tsstack_snapshot *stack) {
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
      return call_stack_hook(holder, stack, TSV_UNDEFINED, TSV_UNDEFINED, NULL);
    label = "MainContextError.prepareStackTrace";
  }

  // Node checks the member's type, then does a fresh lookup for the call.
  hook = tsllvm_rt_object_get(constructor, key, NULL);
  if (hook == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  return call_stack_hook(holder, stack, constructor, hook, label);
}

static tsv format_default_stack(tsv holder, const tsstack_snapshot *stack) {
  tsv header = stack_error_header(holder);
  if (header == TSV_EXCEPTION || !stack->count)
    return header;

  tsstr_builder text = {0};
  bool success = str_builder_append_string(&text, as_str(header));
  for (size_t i = 0; success && i < stack->count; ++i) {
    const tsstack_snapshot_frame *entry = &stack->frames[i];
    tsv name = entry->name == TSV_UNDEFINED ? stack_site_name(entry->site)
                                            : entry->name;
    tsv frame =
        entry->promise_index == UINT32_MAX
            ? stack_format_source_frame(entry->site, name, entry->type,
                                        entry->method, false)
            : format_promise_frame(entry->site, entry->promise_index, false);
    success = frame != TSV_EXCEPTION &&
              str_builder_append_string(&text, snapshot_newline()) &&
              str_builder_append_string(&text, as_str(frame));
  }
  return str_builder_finish(&text, success);
}

static tsv format_stack_snapshot(tsv holder, const tsstack_snapshot *stack) {
  if (formatting_stack)
    return format_default_stack(holder, stack);
  formatting_stack = true;
  tsv result = invoke_stack_hook(holder, stack);
  formatting_stack = false;
  return result;
}

static tsv format_holder_stack(tsv holder, tsstack_snapshot *stack) {
  if (stack->formatted != TSV_HOLE)
    return stack->formatted;

  // Header formatting can invoke getters that replace the snapshot.
  tsheap_roots holder_root, stack_root;
  tsllvm_rt_heap_push_roots(&holder_root, &holder, 1, HEAP_ROOT_BOXED);
  tsllvm_rt_heap_push_roots(&stack_root, &stack, 1, HEAP_ROOT_RAW);
  tsv result = format_stack_snapshot(holder, stack);
  if (result != TSV_EXCEPTION) {
    // The hook can recapture the holder. Cache on its current snapshot.
    tsprivate *slot = own_stack_slot(as_object(holder));
    slot->stack->formatted = result;
  }
  tsllvm_rt_heap_pop_roots(&stack_root);
  tsllvm_rt_heap_pop_roots(&holder_root);
  return result;
}

static tsv stack_snapshot_get(tsv self, tsv receiver, const tsv *args,
                              uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  tsv holder = TSV_UNDEFINED;
  tsstack_snapshot *stack = find_stack_snapshot(receiver, &holder);
  return stack ? format_holder_stack(holder, stack) : TSV_UNDEFINED;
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

static const tsstack_frame *first_stack_frame(tsv skip, tspromise **async) {
  if (!is_function(skip) || is_proxy(skip) ||
      bound_target(skip) != TSV_UNDEFINED)
    return stack_top;
  for (const tsstack_frame *frame = stack_top; frame; frame = frame->caller)
    if (frame->values[STACK_FUNCTION] == skip)
      return frame->caller;
  *async = NULL;
  return NULL;
}

typedef struct {
  const tsstack_frame *sync;
  const uint8_t *const *entry;
  tspromise *async;
  tspromise *cycle;
} tsstack_cursor;

static const uint8_t *next_stack_site(tsstack_cursor *cursor,
                                      tsstack_snapshot_frame *values) {
  if (values) {
    values->function = values->receiver = TSV_UNDEFINED;
    values->promise_index = UINT32_MAX;
  }
  while (cursor->sync) {
    const tsstack_frame *frame = cursor->sync;
    const uint8_t *site = cursor->sync->site;
    cursor->sync = cursor->sync->caller;
    if (site) {
      if (!cursor->sync && !cursor->async)
        cursor->entry = node_entry_frames(site);
      if (values) {
        values->function = frame->values[STACK_FUNCTION];
        values->receiver = frame->values[STACK_RECEIVER];
      }
      return site;
    }
  }
  if (cursor->entry && *cursor->entry)
    return *cursor->entry++;
  const uint8_t *site = next_async_stack_site(
      &cursor->async, values ? &values->promise_index : NULL);
  if (cursor->cycle && next_async_stack_site(&cursor->cycle, NULL))
    next_async_stack_site(&cursor->cycle, NULL);
  if (cursor->async == cursor->cycle)
    cursor->async = NULL;
  return site;
}

static tsv stack_receiver_type(tsv receiver) {
  uint64_t slot;
  tsobject *object = lookup(receiver, key_constructor(), &slot);
  if (object && !(slot_flags(object, slot) &
                  (ACCESSOR | NATIVE_PROPERTY | NAMESPACE_EXPORT))) {
    tsv constructor = get_own(object, slot, receiver);
    if (is_function(constructor) && !is_proxy(constructor)) {
      tsv name = as_function(constructor)->name;
      if (is_str(name) && as_str(name)->len)
        return name;
    }
  }
  return from_str(ascii("Object"));
}

static void capture_frame_names(tsstack_snapshot_frame *frame) {
  frame->name = frame->type = frame->method = TSV_UNDEFINED;
  uint32_t frame_flags =
      tsllvm_source_read_u32(frame->site + TSLLVM_STACK_FLAGS);
  if (frame_flags & TSLLVM_STACK_EVAL_BUILTIN) {
    frame->function = TSV_UNDEFINED;
    return;
  }
  if (frame_flags & TSLLVM_STACK_COMMONJS_ENTRY) {
    frame->type = from_str(ascii("Object"));
    return;
  }
  for (size_t i = 0;
       i < sizeof node_loader_methods / sizeof node_loader_methods[0]; ++i) {
    if (frame->site == node_loader_methods[i].site) {
      frame->type = from_str(ascii(node_loader_methods[i].type));
      frame->method = from_str(ascii(node_loader_methods[i].method));
      return;
    }
  }
  if (frame->site == (const uint8_t *)&node_process_timers ||
      frame->site == (const uint8_t *)&node_process_immediate ||
      frame->site == (const uint8_t *)&node_process_ticks) {
    frame->type = from_str(ascii("process"));
    frame->function = TSV_UNDEFINED;
    return;
  }
  if (frame->site == (const uint8_t *)&node_list_timeout) {
    frame->function = TSV_UNDEFINED;
    return;
  }
  tsv receiver = frame->receiver;
  if (!*stack_site_file(frame->site) && is_plain_object(receiver) &&
      as_object(receiver)->header.kind == TSV_HEAP_GENERATOR) {
    frame->name = frame->method = stack_site_name(frame->site);
    frame->type = generator_stack_type(receiver);
    return;
  }
  if (!is_function(frame->function) || is_proxy(frame->function))
    return;

  tsv name = stack_site_name(frame->site);
  if (!is_str(name)) {
    name = as_function(frame->function)->name;
    if (!is_str(name) || !as_str(name)->len)
      return;
  }
  frame->name = name;
  if (!is_object(receiver) || is_proxy(receiver) || receiver == realm_global ||
      (tsllvm_source_read_u32(frame->site + TSLLVM_STACK_FLAGS) &
       TSLLVM_STACK_CONSTRUCTOR))
    return;

  tsstr *key = as_str(name);
  bool accessor = stack_accessor_name(key);
  bool setter = accessor && key->units[0] == 's';
  if (accessor)
    key = str_copy_units(key->units + 4, key->len - 4);

  uint64_t slot;
  tsobject *object = lookup(receiver, key, &slot);
  if (!object)
    return;
  uint8_t flags = slot_flags(object, slot);
  if (flags & (NATIVE_PROPERTY | NAMESPACE_EXPORT))
    return;

  tsv method;
  if (flags & ACCESSOR) {
    tsaccessor pair = own_accessors(object, slot);
    method = setter ? pair.set : pair.get;
  } else {
    method = get_own(object, slot, receiver);
  }
  if (method == frame->function) {
    frame->method = from_str(key);
    frame->type = stack_receiver_type(receiver);
  }
}

static void capture_timer_callback_name(tsstack_snapshot_frame *frame,
                                        const tsstack_frame *caller) {
  if (!caller || !is_function(frame->function) ||
      frame->function != caller->values[STACK_FUNCTION])
    return;
  if (caller->site == (const uint8_t *)&node_list_timeout) {
    frame->type = from_str(ascii("Timeout"));
    frame->method = from_str(ascii("_onTimeout"));
  } else if (caller->site == (const uint8_t *)&node_process_immediate) {
    frame->type = from_str(ascii("Immediate"));
    frame->method = from_str(stack_immediate_method());
  }
}

static tsstack_snapshot *snapshot_active_stack(tsv limit, tsv skip) {
  bool enabled = is_num(limit);
  double remaining = enabled ? trunc(to_d(limit)) : 0;
  tsstack_cursor first = {.async = active_async_stack_result()};
  if (remaining > 0)
    first.sync = first_stack_frame(skip, &first.async);
  first.cycle = first.async;
  size_t count = 0;
  for (tsstack_cursor cursor = first;
       remaining > 0 && next_stack_site(&cursor, NULL);) {
    ++count;
    --remaining;
  }

  if (count >
      (SIZE_MAX - sizeof(tsstack_snapshot)) / sizeof(tsstack_snapshot_frame))
    abort();
  tsstack_snapshot *stack = heap_alloc_layout(
      sizeof *stack + count * sizeof stack->frames[0], HEAP_STACK_SNAPSHOT);
  stack->formatted = enabled ? TSV_HOLE : TSV_UNDEFINED;
  stack->count = count;
  bool strict = false;
  for (size_t i = 0; i < count; ++i) {
    tsstack_snapshot_frame *frame = &stack->frames[i];
    frame->site = next_stack_site(&first, frame);
    capture_frame_names(frame);
    capture_timer_callback_name(frame, first.sync);
    uint32_t flags = tsllvm_source_read_u32(frame->site + TSLLVM_STACK_FLAGS);
    frame->toplevel =
        !(flags & (TSLLVM_STACK_CONSTRUCTOR | TSLLVM_STACK_COMBINATOR)) &&
        frame->type == TSV_UNDEFINED &&
        (nullish(frame->receiver) || frame->receiver == realm_global);
    strict |= (flags & TSLLVM_STACK_STRICT) != 0;
    if (strict)
      frame->function = frame->receiver = TSV_UNDEFINED;
  }
  return stack;
}

static void store_stack_snapshot(tsobject *object, tsv constructor, tsv skip) {
  tsstack_snapshot *stack =
      snapshot_active_stack(stack_capture_limit(constructor), skip);
  tsprivate *slot = own_stack_slot(object);
  if (!slot)
    slot = add_private(&object->private_elements, TSV_UNDEFINED,
                       snapshot_private_key(), PRIVATE_STACK, TSV_UNDEFINED);
  slot->stack = stack;
}

// Error.prototype.stack follows the Error stack accessor proposal: instances
// carry the snapshot in an internal slot and have no own "stack" property.
static tsv error_stack_get(tsv self, tsv receiver, const tsv *args,
                           uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  if (!is_object(receiver))
    return type_error("get Error.prototype.stack called on non-object");
  if (!is_error(receiver))
    return TSV_UNDEFINED;
  tsprivate *slot = own_stack_slot(as_object(receiver));
  if (!slot)
    return stack_error_header(receiver);
  return format_holder_stack(receiver, slot->stack);
}

static tsv error_stack_set(tsv self, tsv receiver, const tsv *args,
                           uint64_t count, NATIVE_NEW_TARGET) {
  tsrealm *realm = get_function_realm(self);
  if (!realm)
    return TSV_EXCEPTION;
  tsv value = tsllvm_rt_arg(args, count, 0);
  tsv home = REALM_STORAGE(realm, error_prototypes)[ERROR];
  const char *message =
      !is_object(receiver) ? "set Error.prototype.stack called on non-object"
      : !is_str(value)     ? "Error stack must be a string"
      : receiver == home   ? "Cannot assign to read only property 'stack' "
                             "of object 'Error.prototype'"
                           : NULL;
  if (message) {
    tsrealm *saved = enter_realm(realm);
    type_error(message);
    leave_realm(saved);
    return TSV_EXCEPTION;
  }
  // SetterThatIgnoresPrototypeProperties(this, %Error.prototype%, "stack", v)
  tsstr *key = snapshot_stack_key();
  tsv found = own_descriptor(receiver, key, NULL, NULL);
  if (found == TSV_EXCEPTION)
    return found;
  tsv result =
      found == TSV_TRUE
          ? tsllvm_rt_object_set(receiver, from_str(key), value, true)
          : define_own_or_throw(
                receiver, key,
                (requested_descriptor){.value = value,
                                       .flags = DATA_PROPERTY,
                                       .present = DATA_PROPERTY | HAS_VALUE});
  return result == TSV_EXCEPTION ? result : TSV_UNDEFINED;
}

static void define_error_prototype_stack(tsv prototype) {
  builtin_accessor(prototype, snapshot_stack_key(),
                   native(error_stack_get, "get stack", 0),
                   native(error_stack_set, "set stack", 1));
}

static void capture_error_stack(tsv error) {
  store_stack_snapshot(as_object(error), error_constructor(ERROR),
                       TSV_UNDEFINED);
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

  store_stack_snapshot(object, constructor, skip);
  return TSV_UNDEFINED;
}

static tsv error_capture_stack_trace(tsv self, tsv receiver, const tsv *args,
                                     uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return tsllvm_rt_stack_capture(tsllvm_rt_arg(args, count, 0),
                                 tsllvm_rt_arg(args, count, 1));
}

static tsv make_error_capture_stack_trace(void) {
  if (!RT_LINKED(TSLLVM_LINK_STACKS))
    return TSV_UNDEFINED;
  return native(error_capture_stack_trace, "captureStackTrace", 2);
}
