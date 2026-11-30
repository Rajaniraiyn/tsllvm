// Utility formatting uses the same UTF-16 formatter as the console. Promise
// wrappers enter the shared callable and resolving-function ABI.
#define NODE_UTIL_NATIVE(name)                                                 \
  static tsv node_util_##name(                                                 \
      tsv self __attribute__((unused)), tsv receiver __attribute__((unused)),  \
      const tsv *args __attribute__((unused)),                                 \
      uint64_t n __attribute__((unused)), NATIVE_NEW_TARGET)

static tsv node_inspect_symbol(void) {
  tsv name = from_str(ascii("nodejs.util.inspect.custom"));
  return symbol_for(TSV_UNDEFINED, TSV_UNDEFINED, &name, 1, TSV_UNDEFINED);
}

static tsv node_promisify_symbol(void) {
  tsv name = from_str(ascii("nodejs.util.promisify.custom"));
  return symbol_for(TSV_UNDEFINED, TSV_UNDEFINED, &name, 1, TSV_UNDEFINED);
}

static tsv node_util_finish_text(console_line *line) {
  if (pending_exception != TSV_HOLE) {
    dispose_line(line);
    return TSV_EXCEPTION;
  }
  return node_string_or_exception(node_text_from_units(line));
}

static void put_json_object(console_line *line, tsv value) {
  tsv text =
      json_stringify(TSV_UNDEFINED, TSV_UNDEFINED, &value, 1, TSV_UNDEFINED);
  if (text != TSV_EXCEPTION) {
    put_str(line, is_str(text) ? as_str(text) : s_undefined());
    return;
  }
  tsv reason = tsllvm_rt_take_exception();
  tsv message =
      is_error(reason) ? get_property(reason, key_message()) : TSV_UNDEFINED;
  if (message == TSV_EXCEPTION)
    return;
  if (is_str(message) &&
      contains_ascii(as_str(message)->units, as_str(message)->len,
                     "Converting circular structure to JSON"))
    put_cstr(line, "[Circular]");
  else
    tsllvm_rt_raise(reason);
}

NODE_UTIL_NATIVE(format) {
  CONSOLE_LINE(line);
  format_args_with_json(&line, args, n, NULL, put_json_object);
  return node_util_finish_text(&line);
}

static unsigned node_inspect_number(tsv input, unsigned fallback) {
  if (input == TSV_NULL)
    return UINT32_MAX;
  if (!is_num(input))
    return fallback;
  double number = to_d(input);
  return number >= UINT32_MAX ? UINT32_MAX
         : number >= 0        ? (unsigned)number
                              : fallback;
}

static bool node_inspection_options(tsv value, tsv legacy_depth,
                                    tsinspect_options *options, bool *custom) {
  *options =
      (tsinspect_options){.depth_limit = 2, .compact = 3, .break_length = 80};
  *custom = true;
  if (value == TSV_TRUE || value == TSV_FALSE) {
    options->show_hidden = value == TSV_TRUE;
    options->depth_limit = node_inspect_number(legacy_depth, 2);
    return true;
  }
  if (!is_object(value))
    return true;
  static const char *const keys[] = {"depth",       "compact",
                                     "breakLength", "showHidden",
                                     "showProxy",   "customInspect"};
  tsv values[6];
  for (unsigned i = 0; i < 6; ++i) {
    values[i] = get_property(value, ascii(keys[i]));
    if (values[i] == TSV_EXCEPTION)
      return false;
  }
  options->depth_limit = node_inspect_number(values[0], options->depth_limit);
  options->compact = values[1] == TSV_FALSE
                         ? 0
                         : node_inspect_number(values[1], options->compact);
  options->break_length = node_inspect_number(values[2], options->break_length);
  options->show_hidden = truthy(values[3]);
  options->show_proxy = truthy(values[4]);
  *custom = values[5] == TSV_UNDEFINED || truthy(values[5]);
  return true;
}

NODE_UTIL_NATIVE(inspect) {
  tsv value = array_argument(args, n, 0);
  tsv options_arg = array_argument(args, n, 1);
  tsinspect_options options;
  bool custom;
  if (!node_inspection_options(options_arg, array_argument(args, n, 2),
                               &options, &custom))
    return TSV_EXCEPTION;
  if (custom && is_object(value) && !is_proxy(value)) {
    tsv hook = get_property(value, as_str(node_inspect_symbol()));
    if (hook == TSV_EXCEPTION)
      return hook;
    if (is_function(hook) && hook != self) {
      tsv opts = is_object(options_arg) ? options_arg : tsllvm_rt_object_new();
      tsv input[] = {options.depth_limit == UINT32_MAX
                         ? TSV_NULL
                         : from_d(options.depth_limit),
                     opts, self};
      tsv replacement = call_js(hook, value, input, 3);
      if (replacement == TSV_EXCEPTION || is_str(replacement))
        return replacement;
      value = replacement;
    }
  }
  CONSOLE_LINE(line);
  if (is_proxy(value) || is_plain_object(value) ||
      (is_function(value) && as_function(value)->class)) {
    inspect_object(&line, value, &options, NULL, 0);
  } else if (is_function(value)) {
    put_inspect_function(&line, as_function(value), options.show_hidden);
  } else if (is_error(value)) {
    tsv stack = get_property(value, ascii("stack"));
    tsstr *text = is_str(stack)            ? as_str(stack)
                  : stack == TSV_EXCEPTION ? NULL
                                           : to_string(value);
    if (text)
      put_str(&line, text);
  } else {
    put_inspect(&line, value);
  }
  return node_util_finish_text(&line);
}

NODE_UTIL_NATIVE(callback) {
  tsv reason = array_argument(args, n, 0);
  bool failed = truthy(reason);
  tsv resolver = capture_slot(self, failed ? 1 : 0)->value;
  tsv result = failed ? reason : array_argument(args, n, 1);
  return call_js(resolver, TSV_UNDEFINED, &result, 1);
}

NODE_UTIL_NATIVE(promisified) {
  activate_dynamic_dispatcher();
  init_promise();
  tspromise *promise = new_promise(promise_prototype);
  tsv resolve, reject;
  resolving_functions(promise, &resolve, &reject);
  tsv callback = tsllvm_rt_closure(node_util_callback, from_str(empty_string()),
                                   from_str(native_source()), 1, 0, 2);
  capture_slot(callback, 0)->value = resolve;
  capture_slot(callback, 1)->value = reject;

  tsv *forwarded = xrealloc(NULL, (n + 1) * sizeof *forwarded);
  if (n)
    memcpy(forwarded, args, n * sizeof *forwarded);
  forwarded[n] = callback;
  tsv function = capture_slot(self, 0)->value;
  tsv result = call_js(function, receiver, forwarded, n + 1);
  free(forwarded);
  if (result == TSV_EXCEPTION) {
    tsv reason = tsllvm_rt_take_exception();
    call_js(reject, TSV_UNDEFINED, &reason, 1);
  }
  return boxed_object(promise);
}

NODE_UTIL_NATIVE(promisify) {
  tsv input = array_argument(args, n, 0);
  if (!is_function(input))
    return node_invalid_type(
        "The \"original\" argument must be of type function", input);
  tsstr *key = as_str(node_promisify_symbol());
  tsv custom = get_property(input, key);
  if (custom == TSV_EXCEPTION)
    return custom;
  if (truthy(custom)) {
    if (!is_function(custom))
      return node_invalid_type(
          "The \"util.promisify.custom\" property must be of type function",
          custom);
    define(as_object(custom), key, custom, CONFIGURABLE);
    return custom;
  }

  tsv wrapper = tsllvm_rt_closure(node_util_promisified, from_str(ascii("fn")),
                                  from_str(native_source()), 0, 0, 1);
  capture_slot(wrapper, 0)->value = input;
  tsv proto = get_prototype(input);
  if (proto == TSV_EXCEPTION)
    return proto;
  init_function(wrapper);
  as_object(wrapper)->properties.prototype = proto;
  define(as_object(wrapper), key, wrapper, CONFIGURABLE);
  tsv descriptors = object_descriptors(TSV_UNDEFINED, TSV_UNDEFINED, &input, 1,
                                       TSV_UNDEFINED);
  return descriptors == TSV_EXCEPTION ? descriptors
                                      : define_properties(wrapper, descriptors);
}

static bool node_type_kind(tsv value, tsheapkind kind) {
  return has_object_kind(value, kind);
}

static bool node_type_collection(tsv value, tscollection_kind kind) {
  const tscollection *collection = as_collection(value);
  return collection && collection->kind == kind;
}

static bool node_type_collection_iter(tsv value, tscollection_kind kind) {
  return node_type_kind(value, TSV_HEAP_COLLECTION_ITERATOR) &&
         ((const tscollection_iterator *)as_object(value))->brand == kind;
}

static bool node_type_typed_array(tsv value, tselement_type type) {
  return node_type_kind(value, TSV_HEAP_TYPED_ARRAY) &&
         ((const tsview *)as_object(value))->type == type;
}

#define NODE_UTIL_TYPE(name, predicate)                                        \
  NODE_UTIL_NATIVE(name) {                                                     \
    tsv value = array_argument(args, n, 0);                                    \
    return from_bool(predicate);                                               \
  }
#define NODE_UTIL_TYPED(name, type)                                            \
  NODE_UTIL_TYPE(is##name, node_type_typed_array(value, BIN_##type))

NODE_UTIL_TYPE(isArgumentsObject,
               is_plain_object(value) && as_object(value)->properties.arguments)
NODE_UTIL_TYPE(isArrayBuffer, node_type_kind(value, TSV_HEAP_BUFFER) &&
                                  !((tsbuffer *)as_object(value))->shared)
NODE_UTIL_TYPE(isBigIntObject, is_bigint(unbox(value)))
NODE_UTIL_TYPE(isBooleanObject,
               unbox(value) == TSV_TRUE || unbox(value) == TSV_FALSE)
NODE_UTIL_TYPE(isDate, is_date(value))
NODE_UTIL_TYPE(isGeneratorObject,
               node_type_kind(value, TSV_HEAP_GENERATOR) ||
                   node_type_kind(value, TSV_HEAP_ASYNC_GENERATOR))
NODE_UTIL_TYPE(isMap, node_type_collection(value, COLLECTION_MAP))
NODE_UTIL_TYPE(isMapIterator, node_type_collection_iter(value, COLLECTION_MAP))
NODE_UTIL_TYPE(isModuleNamespaceObject,
               is_plain_object(value) &&
                   as_object(value)->properties.module_namespace)
NODE_UTIL_TYPE(isNativeError, is_error(value))
NODE_UTIL_TYPE(isNumberObject, is_num(unbox(value)))
NODE_UTIL_TYPE(isPromise, as_promise(value) != NULL)
NODE_UTIL_TYPE(isProxy, is_proxy(value))
NODE_UTIL_TYPE(isRegExp, node_type_kind(value, TSV_HEAP_REGEXP))
NODE_UTIL_TYPE(isSet, node_type_collection(value, COLLECTION_SET))
NODE_UTIL_TYPE(isSetIterator, node_type_collection_iter(value, COLLECTION_SET))
NODE_UTIL_TYPE(isSharedArrayBuffer, node_type_kind(value, TSV_HEAP_BUFFER) &&
                                        ((tsbuffer *)as_object(value))->shared)
NODE_UTIL_TYPE(isStringObject, is_str(unbox(value)))
NODE_UTIL_TYPE(isSymbolObject, is_symbol(unbox(value)))
NODE_UTIL_TYPE(isWeakMap, node_type_collection(value, COLLECTION_WEAK_MAP))
NODE_UTIL_TYPE(isWeakSet, node_type_collection(value, COLLECTION_WEAK_SET))
NODE_UTIL_TYPE(isAnyArrayBuffer, node_type_kind(value, TSV_HEAP_BUFFER))
NODE_UTIL_TYPE(isBoxedPrimitive,
               is_object(value) && as_object(value)->has_wrapped)
NODE_UTIL_TYPE(isArrayBufferView,
               node_type_kind(value, TSV_HEAP_DATA_VIEW) ||
                   node_type_kind(value, TSV_HEAP_TYPED_ARRAY))
NODE_UTIL_TYPE(isDataView, node_type_kind(value, TSV_HEAP_DATA_VIEW))
NODE_UTIL_TYPE(isTypedArray, node_type_kind(value, TSV_HEAP_TYPED_ARRAY))
NODE_UTIL_TYPED(Uint8Array, UINT8)
NODE_UTIL_TYPED(Uint8ClampedArray, UINT8_CLAMPED)
NODE_UTIL_TYPED(Uint16Array, UINT16)
NODE_UTIL_TYPED(Uint32Array, UINT32)
NODE_UTIL_TYPED(Int8Array, INT8)
NODE_UTIL_TYPED(Int16Array, INT16)
NODE_UTIL_TYPED(Int32Array, INT32)
NODE_UTIL_TYPED(Float16Array, FLOAT16)
NODE_UTIL_TYPED(Float32Array, FLOAT32)
NODE_UTIL_TYPED(Float64Array, FLOAT64)
NODE_UTIL_TYPED(BigInt64Array, BIGINT64)
NODE_UTIL_TYPED(BigUint64Array, BIGUINT64)

#undef NODE_UTIL_TYPED
#undef NODE_UTIL_TYPE
#undef NODE_UTIL_NATIVE
