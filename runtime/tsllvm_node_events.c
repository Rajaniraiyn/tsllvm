// An emitter's listener table is the observable _events object. A dispatch
// snapshots only a multi-listener slot so mutation remains visible to reentry.
#define NODE_EVENT_NATIVE(name)                                                \
  static tsv node_event_##name(                                                \
      tsv self __attribute__((unused)), tsv receiver __attribute__((unused)),  \
      const tsv *args __attribute__((unused)),                                 \
      uint64_t n __attribute__((unused)), NATIVE_NEW_TARGET)

static tsv event_emitter_constructor, event_emitter_proto;
static tsstr *event_error_monitor, *event_capture;
static double event_default_max = 10;
static bool event_capture_default;

static void activate_dynamic_dispatcher(void);
static void enqueue_warning(const char *name, tsstr *message);
static void enqueue_callback(tsjobs *queue, tsv fn, const tsv *args,
                             uint64_t count);

static tsv emitter_field(tsv emitter, const char *name) {
  return tsllvm_rt_object_get(emitter, from_str(ascii(name)), NULL);
}

static tsv emitter_set(tsv emitter, const char *name, tsv value) {
  return tsllvm_rt_object_set(emitter, from_str(ascii(name)), value, true);
}

static tsv emitter_initialize(tsv emitter) {
  if (emitter_set(emitter, "_events", object_new(TSV_NULL, TSV_HEAP_OBJECT)) ==
          TSV_EXCEPTION ||
      emitter_set(emitter, "_eventsCount", from_d(0)) == TSV_EXCEPTION ||
      emitter_set(emitter, "_maxListeners", TSV_UNDEFINED) == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  return emitter;
}

static tsv event_slot(tsv events, tsv key) {
  return events == TSV_UNDEFINED ? TSV_UNDEFINED
                                 : tsllvm_rt_object_get(events, key, NULL);
}

static tsv event_call_method(tsv receiver, const char *name, const tsv *args,
                             uint64_t count) {
  tsv method = emitter_field(receiver, name);
  if (method == TSV_EXCEPTION)
    return method;
  if (!is_function(method)) {
    char message[90];
    snprintf(message, sizeof message, "this.%s is not a function", name);
    return type_error(message);
  }
  return call_js(method, receiver, args, count);
}

static tsv event_wrapped_listener(tsv callback) {
  tsv original = emitter_field(callback, "listener");
  return original == TSV_EXCEPTION || truthy(original) ? original : callback;
}

static tsv event_invalid_listener(tsv callback) {
  return node_invalid_type("The \"listener\" argument must be of type function",
                           callback);
}

static tsv event_unhandled(tsv reason) {
  if (is_error(reason)) {
    tsllvm_rt_raise(reason);
    return TSV_EXCEPTION;
  }
  CONSOLE_LINE(message);
  put_cstr(&message, "Unhandled error. (");
  put_inspect(&message, reason);
  put_unit(&message, ')');
  node_error("Error", "ERR_UNHANDLED_ERROR", &message);
  dispose_line(&message);
  tsv error = tsllvm_rt_take_exception();
  define(as_object(error), ascii("context"), reason, DATA_PROPERTY);
  tsllvm_rt_raise(error);
  return TSV_EXCEPTION;
}

static tsv event_emit_with_type(tsv emitter, tsv event, const tsv *args,
                                uint64_t n) {
  tsv *forwarded = xrealloc(NULL, (n + 1) * sizeof *forwarded);
  forwarded[0] = event;
  if (n)
    memcpy(forwarded + 1, args, n * sizeof *forwarded);
  tsv outcome = event_call_method(emitter, "emit", forwarded, n + 1);
  free(forwarded);
  return outcome;
}

static tsv event_rejection_symbol(void) {
  tsv name = from_str(ascii("nodejs.rejection"));
  return symbol_for(TSV_UNDEFINED, TSV_UNDEFINED, &name, 1, TSV_UNDEFINED);
}

NODE_EVENT_NATIVE(reject_tick) {
  tsv emitter = capture_slot(self, 0)->value;
  tsv reason = array_argument(args, n, 0);
  tsv hook = tsllvm_rt_object_get(emitter, event_rejection_symbol(), NULL);
  if (hook == TSV_EXCEPTION)
    return hook;
  if (is_function(hook)) {
    tsv arguments = capture_slot(self, 2)->value;
    uint64_t count;
    if (!array_length_of(arguments, &count, NULL))
      return TSV_EXCEPTION;
    tsv *forwarded = xrealloc(NULL, (count + 2) * sizeof *forwarded);
    forwarded[0] = reason;
    forwarded[1] = capture_slot(self, 1)->value;
    for (uint64_t i = 0; i < count; ++i)
      forwarded[i + 2] = indexed_get(arguments, i, false);
    tsv result = call_js(hook, emitter, forwarded, count + 2);
    free(forwarded);
    return result;
  }
  tsv key = from_key(event_capture);
  tsv saved = tsllvm_rt_object_get(emitter, key, NULL);
  if (saved == TSV_EXCEPTION ||
      tsllvm_rt_object_set(emitter, key, TSV_FALSE, true) == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  tsv result =
      event_emit_with_type(emitter, from_str(ascii("error")), &reason, 1);
  tspending_exception exception = result == TSV_EXCEPTION
                                      ? take_pending_exception()
                                      : (tspending_exception){TSV_HOLE, NULL};
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, &exception.value, 1, HEAP_ROOT_BOXED);
  tsv restored = tsllvm_rt_object_set(emitter, key, saved, true);
  tsllvm_rt_heap_pop_roots(&roots);
  if (restored == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  if (exception.value != TSV_HOLE)
    restore_pending_exception(exception);
  return result;
}

NODE_EVENT_NATIVE(reject_callback) {
  activate_dynamic_dispatcher();
  tsv reason = array_argument(args, n, 0);
  enqueue_callback(&next_ticks, capture_slot(self, 0)->value, &reason, 1);
  return TSV_UNDEFINED;
}

static tsv event_listen_for_rejection(tsv emitter, tsv type, const tsv *args,
                                      uint64_t n, tsv value) {
  if (!is_object(value) || !event_capture)
    return TSV_UNDEFINED;
  tsv captures = tsllvm_rt_object_get(emitter, from_key(event_capture), NULL);
  if (captures == TSV_EXCEPTION || !truthy(captures))
    return captures == TSV_EXCEPTION ? captures : TSV_UNDEFINED;
  tsv then = get_property(value, ascii("then"));
  if (then != TSV_EXCEPTION && !is_function(then))
    return TSV_UNDEFINED;
  if (then != TSV_EXCEPTION) {
    tsv recorded = tsllvm_rt_array_new();
    for (uint64_t i = 0; i < n; ++i)
      tsllvm_rt_array_append(recorded, args[i]);
    tsv delivery =
        tsllvm_rt_closure(node_event_reject_tick, from_str(empty_string()),
                          from_str(native_source()), 1, 0, 3);
    capture_slot(delivery, 0)->value = emitter;
    capture_slot(delivery, 1)->value = type;
    capture_slot(delivery, 2)->value = recorded;
    tsv callback =
        tsllvm_rt_closure(node_event_reject_callback, from_str(empty_string()),
                          from_str(native_source()), 1, 0, 1);
    capture_slot(callback, 0)->value = delivery;
    tsv handlers[] = {TSV_UNDEFINED, callback};
    if (call_js(then, value, handlers, 2) != TSV_EXCEPTION)
      return TSV_UNDEFINED;
  }
  tsv reason = tsllvm_rt_take_exception();
  return event_emit_with_type(emitter, from_str(ascii("error")), &reason, 1);
}

static tsv emit_native_event(tsv emitter, tsv key, const tsv *args,
                             uint64_t count) {
  tsv events = emitter_field(emitter, "_events");
  if (events == TSV_EXCEPTION)
    return events;
  bool error_event = codec_matches(key, "error");
  if (error_event && event_error_monitor) {
    tsv monitor_key = from_key(event_error_monitor);
    tsv monitor = event_slot(events, monitor_key);
    if (monitor == TSV_EXCEPTION)
      return monitor;
    if (monitor != TSV_UNDEFINED) {
      if (event_emit_with_type(emitter, monitor_key, args, count) ==
          TSV_EXCEPTION)
        return TSV_EXCEPTION;
      events = emitter_field(emitter, "_events");
      if (events == TSV_EXCEPTION)
        return events;
    }
  }
  tsv handler = event_slot(events, key);
  if (handler == TSV_EXCEPTION)
    return handler;
  if (handler == TSV_UNDEFINED)
    return error_event ? event_unhandled(array_argument(args, count, 0))
                       : TSV_FALSE;
  if (is_function(handler)) {
    tsv result = call_js(handler, emitter, args, count);
    if (result == TSV_EXCEPTION ||
        event_listen_for_rejection(emitter, key, args, count, result) ==
            TSV_EXCEPTION)
      return TSV_EXCEPTION;
    return TSV_TRUE;
  }
  uint64_t length;
  if (!array_length_of(handler, &length, NULL) ||
      length > SIZE_MAX / sizeof(tsv))
    return TSV_EXCEPTION;
  tsv *snapshot = xrealloc(NULL, (length ? length : 1) * sizeof *snapshot);
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, snapshot, 0, HEAP_ROOT_BOXED);
  tsv outcome = TSV_TRUE;
  for (uint64_t i = 0; i < length; ++i) {
    snapshot[i] = indexed_get(handler, i, false);
    if (snapshot[i] == TSV_EXCEPTION) {
      outcome = TSV_EXCEPTION;
      break;
    }
    ++roots.count;
  }
  if (outcome != TSV_EXCEPTION) {
    for (uint64_t i = 0; i < length; ++i) {
      tsv result = call_js(snapshot[i], emitter, args, count);
      if (result == TSV_EXCEPTION ||
          event_listen_for_rejection(emitter, key, args, count, result) ==
              TSV_EXCEPTION) {
        outcome = TSV_EXCEPTION;
        break;
      }
    }
  }
  tsllvm_rt_heap_pop_roots(&roots);
  free(snapshot);
  return outcome;
}

NODE_EVENT_NATIVE(emit) {
  tsv key = tsllvm_rt_property_key(array_argument(args, n, 0));
  if (key == TSV_EXCEPTION)
    return key;
  return emit_native_event(receiver, key, n ? args + 1 : NULL, n ? n - 1 : 0);
}

NODE_EVENT_NATIVE(getMaxListeners) {
  tsv value = emitter_field(receiver, "_maxListeners");
  return value == TSV_UNDEFINED ? from_d(event_default_max) : value;
}

static bool event_valid_max(tsv value) {
  if (is_num(value) && to_d(value) >= 0)
    return true;
  node_out_of_range("n", "a non-negative number", value);
  return false;
}

NODE_EVENT_NATIVE(setMaxListeners) {
  tsv value = array_argument(args, n, 0);
  if (!event_valid_max(value) ||
      emitter_set(receiver, "_maxListeners", value) == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  return receiver;
}

static tsv event_adjust_count(tsv emitter, int change) {
  tsv prior = emitter_field(emitter, "_eventsCount");
  double count;
  if (!numeric_value(prior, &count))
    return TSV_EXCEPTION;
  return emitter_set(emitter, "_eventsCount", from_d(count + change));
}

static tsv event_add_listener(tsv emitter, tsv event, tsv callback,
                              bool prepend) {
  if (!is_function(callback))
    return event_invalid_listener(callback);
  tsv key = tsllvm_rt_property_key(event);
  if (key == TSV_EXCEPTION)
    return key;
  tsv events = emitter_field(emitter, "_events");
  if (events == TSV_EXCEPTION)
    return events;
  if (events == TSV_UNDEFINED) {
    if (emitter_initialize(emitter) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    events = emitter_field(emitter, "_events");
    if (events == TSV_EXCEPTION)
      return events;
  }
  tsv meta = event_slot(events, from_str(ascii("newListener")));
  if (meta == TSV_EXCEPTION)
    return meta;
  if (meta != TSV_UNDEFINED) {
    tsv original = event_wrapped_listener(callback);
    if (original == TSV_EXCEPTION)
      return original;
    tsv arguments[] = {from_str(ascii("newListener")), event, original};
    if (event_call_method(emitter, "emit", arguments, 3) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    events = emitter_field(emitter, "_events");
    if (events == TSV_EXCEPTION)
      return events;
  }
  tsv existing = event_slot(events, key);
  if (existing == TSV_EXCEPTION)
    return existing;
  if (existing == TSV_UNDEFINED) {
    if (tsllvm_rt_object_set(events, key, callback, true) == TSV_EXCEPTION ||
        event_adjust_count(emitter, 1) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    return emitter;
  }
  tsv list = existing;
  if (is_function(existing)) {
    list = tsllvm_rt_array_new();
    tsllvm_rt_array_append(list, prepend ? callback : existing);
    tsllvm_rt_array_append(list, prepend ? existing : callback);
    if (tsllvm_rt_object_set(events, key, list, true) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  } else {
    tsv result = prepend ? array_unshift(TSV_UNDEFINED, list, &callback, 1,
                                         TSV_UNDEFINED)
                         : tsllvm_rt_array_append(list, callback);
    if (result == TSV_EXCEPTION)
      return result;
  }
  tsv limit = node_event_getMaxListeners(TSV_UNDEFINED, emitter, NULL, 0,
                                         TSV_UNDEFINED);
  uint64_t length;
  if (limit == TSV_EXCEPTION || !array_length_of(list, &length, NULL))
    return TSV_EXCEPTION;
  if (is_num(limit) && to_d(limit) > 0 && length > to_d(limit) &&
      !truthy(emitter_field(list, "warned"))) {
    if (emitter_set(list, "warned", TSV_TRUE) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    tsstr *name = to_string(event);
    if (!name)
      return TSV_EXCEPTION;
    CONSOLE_LINE(message);
    put_cstr(&message, "Possible EventEmitter memory leak detected. ");
    put_number(&message, (double)length);
    put_cstr(&message, " ");
    put_str(&message, name);
    put_cstr(&message, " listeners added to [EventEmitter]. MaxListeners is ");
    put_number(&message, to_d(limit));
    put_cstr(&message, ". Use emitter.setMaxListeners() to increase limit");
    activate_dynamic_dispatcher();
    enqueue_warning("MaxListenersExceededWarning",
                    node_text_from_units(&message));
  }
  return emitter;
}

NODE_EVENT_NATIVE(addListener) {
  return event_add_listener(receiver, array_argument(args, n, 0),
                            array_argument(args, n, 1), false);
}

NODE_EVENT_NATIVE(prependListener) {
  return event_add_listener(receiver, array_argument(args, n, 0),
                            array_argument(args, n, 1), true);
}

NODE_EVENT_NATIVE(once_wrapper) {
  if (capture_slot(self, 3)->value == TSV_TRUE)
    return TSV_UNDEFINED;
  tsv emitter = capture_slot(self, 0)->value;
  tsv input[] = {capture_slot(self, 1)->value, self};
  if (event_call_method(emitter, "removeListener", input, 2) == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  capture_slot(self, 3)->value = TSV_TRUE;
  return call_js(capture_slot(self, 2)->value, emitter, args, n);
}

static tsv event_add_once(tsv emitter, const tsv *args, uint64_t n,
                          bool prepend) {
  tsv type = array_argument(args, n, 0), listener = array_argument(args, n, 1);
  if (!is_function(listener))
    return event_invalid_listener(listener);
  tsv wrapper =
      tsllvm_rt_closure(node_event_once_wrapper, from_str(ascii("wrapper")),
                        from_str(native_source()), 0, 0, 4);
  capture_slot(wrapper, 0)->value = emitter;
  capture_slot(wrapper, 1)->value = type;
  capture_slot(wrapper, 2)->value = listener;
  capture_slot(wrapper, 3)->value = TSV_FALSE;
  define(as_object(wrapper), ascii("listener"), listener, DATA_PROPERTY);
  tsv method_args[] = {type, wrapper};
  tsv outcome = event_call_method(emitter, prepend ? "prependListener" : "on",
                                  method_args, 2);
  return outcome == TSV_EXCEPTION ? outcome : emitter;
}

NODE_EVENT_NATIVE(once) { return event_add_once(receiver, args, n, false); }
NODE_EVENT_NATIVE(prependOnceListener) {
  return event_add_once(receiver, args, n, true);
}

static tsv event_remove(tsv emitter, tsv event, tsv listener) {
  if (!is_function(listener))
    return event_invalid_listener(listener);
  tsv key = tsllvm_rt_property_key(event);
  if (key == TSV_EXCEPTION)
    return key;
  tsv events = emitter_field(emitter, "_events");
  if (events == TSV_EXCEPTION)
    return events;
  tsv existing = event_slot(events, key);
  if (existing == TSV_UNDEFINED || existing == TSV_EXCEPTION)
    return existing == TSV_UNDEFINED ? emitter : existing;
  tsv removed = TSV_UNDEFINED;
  if (is_function(existing)) {
    tsv original = event_wrapped_listener(existing);
    if (original == TSV_EXCEPTION)
      return original;
    if (existing != listener && original != listener)
      return emitter;
    removed = original;
    tsv count = event_adjust_count(emitter, -1);
    if (count == TSV_EXCEPTION)
      return count;
    if (strict_eq(count, from_d(0))) {
      if (emitter_set(emitter, "_events",
                      object_new(TSV_NULL, TSV_HEAP_OBJECT)) == TSV_EXCEPTION)
        return TSV_EXCEPTION;
    } else if (tsllvm_rt_object_delete(events, key, true) == TSV_EXCEPTION) {
      return TSV_EXCEPTION;
    }
  } else {
    uint64_t length;
    if (!array_length_of(existing, &length, NULL))
      return TSV_EXCEPTION;
    for (uint64_t i = length; i > 0; --i) {
      tsv candidate = indexed_get(existing, i - 1, false);
      if (candidate == TSV_EXCEPTION)
        return candidate;
      tsv original = event_wrapped_listener(candidate);
      if (original == TSV_EXCEPTION)
        return original;
      if (candidate != listener && original != listener)
        continue;
      removed = original;
      for (uint64_t j = i; j < length; ++j) {
        tsv next = indexed_get(existing, j, false);
        if (next == TSV_EXCEPTION ||
            tsllvm_rt_object_set(existing, from_d((double)j - 1), next, true) ==
                TSV_EXCEPTION)
          return TSV_EXCEPTION;
      }
      if (emitter_set(existing, "length", from_d((double)length - 1)) ==
          TSV_EXCEPTION)
        return TSV_EXCEPTION;
      if (length == 2 &&
          tsllvm_rt_object_set(events, key, indexed_get(existing, 0, false),
                               true) == TSV_EXCEPTION)
        return TSV_EXCEPTION;
      break;
    }
  }
  if (removed != TSV_UNDEFINED) {
    tsv meta = event_slot(events, from_str(ascii("removeListener")));
    if (meta == TSV_EXCEPTION)
      return meta;
    if (meta != TSV_UNDEFINED) {
      tsv inputs[] = {from_str(ascii("removeListener")), event, removed};
      if (event_call_method(emitter, "emit", inputs, 3) == TSV_EXCEPTION)
        return TSV_EXCEPTION;
    }
  }
  return emitter;
}

NODE_EVENT_NATIVE(removeListener) {
  return event_remove(receiver, array_argument(args, n, 0),
                      array_argument(args, n, 1));
}

static tsv event_slot_list(tsv emitter, tsv type) {
  tsv events = emitter_field(emitter, "_events");
  if (events == TSV_EXCEPTION || events == TSV_UNDEFINED)
    return events;
  tsv key = tsllvm_rt_property_key(type);
  return key == TSV_EXCEPTION ? key : event_slot(events, key);
}

static tsv event_listeners(tsv emitter, tsv type, bool raw) {
  tsv current = event_slot_list(emitter, type);
  if (current == TSV_EXCEPTION)
    return current;
  tsv result = tsllvm_rt_array_new();
  if (current == TSV_UNDEFINED)
    return result;
  uint64_t length = 1;
  bool singleton = is_function(current);
  if (!singleton && !array_length_of(current, &length, NULL))
    return TSV_EXCEPTION;
  for (uint64_t i = 0; i < length; ++i) {
    tsv callback = singleton ? current : indexed_get(current, i, false);
    if (callback == TSV_EXCEPTION)
      return callback;
    if (!raw)
      callback = event_wrapped_listener(callback);
    if (callback == TSV_EXCEPTION)
      return callback;
    tsllvm_rt_array_append(result, callback);
  }
  return result;
}

NODE_EVENT_NATIVE(listeners) {
  return event_listeners(receiver, array_argument(args, n, 0), false);
}

NODE_EVENT_NATIVE(rawListeners) {
  return event_listeners(receiver, array_argument(args, n, 0), true);
}

NODE_EVENT_NATIVE(listenerCount) {
  tsv list = event_slot_list(receiver, array_argument(args, n, 0));
  if (list == TSV_UNDEFINED || list == TSV_EXCEPTION)
    return list == TSV_EXCEPTION ? list : from_d(0);
  tsv wanted = array_argument(args, n, 1);
  uint64_t length = 1;
  bool singleton = is_function(list);
  if (!singleton && !array_length_of(list, &length, NULL))
    return TSV_EXCEPTION;
  if (!is_function(wanted))
    return from_d((double)length);
  uint64_t match = 0;
  for (uint64_t i = 0; i < length; ++i) {
    tsv candidate = singleton ? list : indexed_get(list, i, false);
    if (candidate == TSV_EXCEPTION)
      return candidate;
    tsv original = event_wrapped_listener(candidate);
    if (original == TSV_EXCEPTION)
      return original;
    match += wanted == candidate || wanted == original;
  }
  return from_d((double)match);
}

NODE_EVENT_NATIVE(eventNames) {
  tsv events = emitter_field(receiver, "_events");
  if (events == TSV_EXCEPTION)
    return events;
  tsv result = tsllvm_rt_array_new();
  if (events != TSV_UNDEFINED) {
    tskeylist list;
    if (!own_property_keys(events, &list))
      return TSV_EXCEPTION;
    for (uint32_t i = 0; i < list.count; ++i)
      tsllvm_rt_array_append(result, from_key(list.keys[i].key));
    free(list.keys);
  }
  return result;
}

static tsv remove_event_type(tsv emitter, tsv key) {
  tsv callbacks = event_listeners(emitter, key, true);
  if (callbacks == TSV_EXCEPTION)
    return callbacks;
  uint64_t length;
  if (!array_length_of(callbacks, &length, NULL))
    return TSV_EXCEPTION;
  while (length) {
    tsv args[] = {key, indexed_get(callbacks, --length, false)};
    if (event_call_method(emitter, "removeListener", args, 2) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  }
  return emitter;
}

NODE_EVENT_NATIVE(removeAllListeners) {
  tsv events = emitter_field(receiver, "_events");
  if (events == TSV_EXCEPTION || events == TSV_UNDEFINED)
    return events == TSV_EXCEPTION ? events : receiver;
  tsv meta_key = from_str(ascii("removeListener"));
  tsv meta = event_slot(events, meta_key);
  if (meta == TSV_EXCEPTION)
    return meta;
  if (!n) {
    if (meta != TSV_UNDEFINED) {
      tskeylist list;
      if (!own_property_keys(events, &list))
        return TSV_EXCEPTION;
      for (uint32_t i = 0; i < list.count; ++i) {
        tsv key = from_key(list.keys[i].key);
        if (!strict_eq(key, meta_key) &&
            remove_event_type(receiver, key) == TSV_EXCEPTION) {
          free(list.keys);
          return TSV_EXCEPTION;
        }
      }
      free(list.keys);
      if (remove_event_type(receiver, meta_key) == TSV_EXCEPTION)
        return TSV_EXCEPTION;
    }
    return emitter_set(receiver, "_events",
                       object_new(TSV_NULL, TSV_HEAP_OBJECT)) ==
                       TSV_EXCEPTION ||
                   emitter_set(receiver, "_eventsCount", from_d(0)) ==
                       TSV_EXCEPTION
               ? TSV_EXCEPTION
               : receiver;
  }
  if (meta != TSV_UNDEFINED)
    return remove_event_type(receiver, args[0]);
  tsv key = tsllvm_rt_property_key(args[0]);
  if (key == TSV_EXCEPTION)
    return key;
  tsv exists = event_slot(events, key);
  if (exists == TSV_EXCEPTION)
    return exists;
  if (exists != TSV_UNDEFINED &&
      (tsllvm_rt_object_delete(events, key, true) == TSV_EXCEPTION ||
       event_adjust_count(receiver, -1) == TSV_EXCEPTION))
    return TSV_EXCEPTION;
  return receiver;
}

NODE_EVENT_NATIVE(default_max_get) { return from_d(event_default_max); }
NODE_EVENT_NATIVE(default_max_set) {
  tsv value = array_argument(args, n, 0);
  if (!event_valid_max(value))
    return TSV_EXCEPTION;
  event_default_max = to_d(value);
  return TSV_UNDEFINED;
}
NODE_EVENT_NATIVE(capture_get) { return from_bool(event_capture_default); }
NODE_EVENT_NATIVE(capture_set) {
  tsv value = array_argument(args, n, 0);
  if (value != TSV_TRUE && value != TSV_FALSE)
    return node_invalid_type("The \"EventEmitter.captureRejections\" property "
                             "must be of type boolean",
                             value);
  event_capture_default = value == TSV_TRUE;
  return TSV_UNDEFINED;
}

NODE_EVENT_NATIVE(EventEmitter) {
  tsv emitter = receiver;
  if (new_target != TSV_UNDEFINED) {
    tsv prototype = get_property(new_target, key_prototype());
    if (prototype == TSV_EXCEPTION)
      return prototype;
    emitter = object_new(is_object(prototype) ? prototype : event_emitter_proto,
                         TSV_HEAP_OBJECT);
  }
  if (emitter_initialize(emitter) == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  tsv options = array_argument(args, n, 0);
  tsv capture = is_object(options) ? emitter_field(options, "captureRejections")
                                   : TSV_UNDEFINED;
  if (capture == TSV_EXCEPTION)
    return capture;
  if (capture != TSV_UNDEFINED && capture != TSV_TRUE && capture != TSV_FALSE)
    return node_invalid_type(
        "The \"options.captureRejections\" property must be of type boolean",
        capture);
  if (capture == TSV_TRUE ||
      (capture == TSV_UNDEFINED && event_capture_default))
    if (tsllvm_rt_object_set(emitter, from_key(event_capture), TSV_TRUE,
                             true) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  return new_target == TSV_UNDEFINED ? TSV_UNDEFINED : emitter;
}

NODE_EVENT_NATIVE(static_listenerCount) {
  tsv emitter = array_argument(args, n, 0), type = array_argument(args, n, 1);
  return event_call_method(emitter, "listenerCount", &type, 1);
}

NODE_EVENT_NATIVE(getEventListeners) {
  tsv emitter = array_argument(args, n, 0), type = array_argument(args, n, 1);
  return event_call_method(emitter, "listeners", &type, 1);
}

#undef NODE_EVENT_NATIVE
