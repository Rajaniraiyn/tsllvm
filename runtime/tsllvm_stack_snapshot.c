// Only source records cross the lifetime of the native activation. A private
// slot keeps the data hidden even after a program copies the stack accessor.
struct tsstack_trace {
  tsv formatted;
  size_t count;
  const uint8_t *sites[];
};

STATIC_STR(stack_key, "stack")
STATIC_STR(stack_private_key, "[[ErrorStackData]]")
STATIC_STR(stack_accessor_key, "[[ErrorStackAccessor]]")

static tsprivate *own_stack_slot(tsobject *object) {
  return find_private(object->private_elements, TSV_UNDEFINED,
                      stack_private_key());
}

static tsstack_trace *find_stack_trace(tsv receiver, tsv *holder) {
  // A private lookup follows ordinary prototypes without invoking traps.
  while (is_object(receiver) && !is_proxy(receiver)) {
    tsobject *object = as_object(receiver);
    tsprivate *slot = own_stack_slot(object);
    if (slot) {
      *holder = receiver;
      return slot->stack_trace;
    }
    receiver = object->properties.prototype;
  }
  return NULL;
}

static tsv format_stack_trace(tsv holder, const tsstack_trace *trace) {
  tsv header = stack_error_header(holder);
  if (header == TSV_EXCEPTION || !trace->count)
    return header;

  tsstr_builder text = {0};
  str_builder_append_string(&text, as_str(header));
  for (size_t i = 0; i < trace->count; ++i) {
    uint16_t newline = '\n';
    tsstr *frame = as_str(tsllvm_rt_stack_format_frame(trace->sites[i]));
    if (!str_builder_append(&text, &newline, 1)) {
      range_error("Invalid string length");
      break;
    }
    if (!str_builder_append_string(&text, frame))
      break;
  }
  tsv result = text.length <= TSLLVM_MAX_STRING_LENGTH
                   ? from_str(str_copy_units(text.units, text.length))
                   : TSV_EXCEPTION;
  free(text.units);
  return result;
}

static tsv stack_get(tsv self, tsv receiver, const tsv *args, uint64_t count,
                     NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  tsv holder = TSV_UNDEFINED;
  tsstack_trace *trace = find_stack_trace(receiver, &holder);
  if (!trace)
    return TSV_UNDEFINED;
  if (trace->formatted != TSV_HOLE)
    return trace->formatted;
  tsv result = format_stack_trace(holder, trace);
  if (result != TSV_EXCEPTION)
    trace->formatted = result;
  return result;
}

static tsv stack_set(tsv self, tsv receiver, const tsv *args, uint64_t count,
                     NATIVE_NEW_TARGET) {
  (void)self;
  tsv holder = TSV_UNDEFINED;
  tsstack_trace *trace = find_stack_trace(receiver, &holder);
  if (trace)
    trace->formatted = tsllvm_rt_arg(args, count, 0);
  return TSV_UNDEFINED;
}

static tsaccessor stack_accessors(tsv constructor) {
  tsprivate **slots = &as_object(constructor)->private_elements;
  tsstr *key = stack_accessor_key();
  tsprivate *slot = find_private(*slots, TSV_UNDEFINED, key);
  if (!slot) {
    slot =
        add_private(slots, TSV_UNDEFINED, key, PRIVATE_ACCESSOR, TSV_UNDEFINED);
    slot->accessor =
        (tsaccessor){native(stack_get, "", 0), native(stack_set, "", 1)};
  }
  return slot->accessor;
}

static tsv stack_limit(tsv current) {
  while (is_object(current) && !is_proxy(current)) {
    tsobject *object = object_storage(current);
    uint64_t slot = own_slot(object, key_stack_trace_limit());
    if (slot != MISSING_SLOT)
      return slot_flags(object, slot) & ACCESSOR
                 ? TSV_UNDEFINED
                 : get_own(object, slot, current);
    current = object->properties.prototype;
  }
  return TSV_UNDEFINED;
}

static const tsstack_frame *first_captured_frame(tsv skip) {
  if (!is_function(skip) || is_proxy(skip))
    return stack_top;
  for (const tsstack_frame *frame = stack_top; frame; frame = frame->caller)
    if (frame->identity == skip)
      return frame->caller;
  return NULL;
}

static tsstack_trace *snapshot_stack(tsv limit, tsv skip) {
  bool enabled = is_num(limit);
  double remaining = enabled ? trunc(to_d(limit)) : 0;
  const tsstack_frame *first =
      remaining > 0 ? first_captured_frame(skip) : NULL;
  size_t count = 0;
  for (const tsstack_frame *frame = first; frame && remaining > 0;
       frame = frame->caller, --remaining)
    ++count;

  if (count > (SIZE_MAX - sizeof(tsstack_trace)) / sizeof(const uint8_t *))
    abort();
  tsstack_trace *trace = heap_alloc_layout(
      sizeof *trace + count * sizeof trace->sites[0], HEAP_STACK_TRACE);
  trace->formatted = enabled ? TSV_HOLE : TSV_UNDEFINED;
  trace->count = count;
  const tsstack_frame *frame = first;
  for (size_t i = 0; i < count; ++i, frame = frame->caller)
    trace->sites[i] = frame->site;
  return trace;
}

tsv tsllvm_rt_stack_capture(tsv target, tsv skip) {
  if (!is_object(target) || is_proxy(target)) {
    type_error("invalid_argument");
    return TSV_EXCEPTION;
  }
  tsobject *object = object_storage(target);
  tsstr *key = stack_key();
  if (object->properties.nonextensible)
    return define_error(key, DEFINE_NOT_EXTENSIBLE);
  tsv constructor = error_constructor(ERROR);
  tsaccessor accessor = stack_accessors(constructor);
  requested_descriptor desc = {
      .present = ENUMERABLE | CONFIGURABLE | HAS_GET | HAS_SET,
      .flags = CONFIGURABLE,
      .get = accessor.get,
      .set = accessor.set,
  };
  if (define_own_or_throw(target, key, desc) == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  tsstack_trace *trace = snapshot_stack(stack_limit(constructor), skip);
  tsprivate *slot = own_stack_slot(object);
  if (!slot)
    slot = add_private(&object->private_elements, TSV_UNDEFINED,
                       stack_private_key(), PRIVATE_STACK_TRACE, TSV_UNDEFINED);
  slot->stack_trace = trace;
  return TSV_UNDEFINED;
}
