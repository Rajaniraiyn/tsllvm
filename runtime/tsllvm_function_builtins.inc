static tsstr *call_diagnostic_value(tsv value) {
  return is_array(value) ? ascii("[object Array]") : diagnostic_value(value);
}

static tsv not_callable(const char *method, tsv value) {
  const char *type = value == TSV_UNDEFINED ? "undefined"
                     : value == TSV_NULL    ? "null"
                     : is_object(value)     ? "an object"
                     : is_str(value)        ? "a string"
                     : is_num(value)        ? "a number"
                     : is_bigint(value)     ? "a bigint"
                     : is_symbol(value)     ? "a symbol"
                                            : "a boolean";
  return PROPERTY_ERROR(ascii("Function.prototype."), ascii(method),
                        ascii(" was called on "), call_diagnostic_value(value),
                        ascii(", which is "), ascii(type),
                        ascii(" and not a function"));
}

static tsv function_call(tsv self, tsv receiver, const tsv *args, uint64_t n,
                         NATIVE_NEW_TARGET) {
  (void)self;
  if (!is_function(receiver))
    return not_callable("call", receiver);
  return call_js(receiver, tsllvm_rt_arg(args, n, 0), n ? args + 1 : args,
                 n ? n - 1 : 0);
}

// The default Node build caps the backing list at V8's FixedArray::kMaxLength.
static bool argument_list(tsv source, tsv **args, uint64_t *count) {
  if (!is_object(source)) {
    type_error("CreateListFromArrayLike called on non-object");
    return false;
  }
  tsv length = get_property(source, key_length());
  double number;
  if (length == TSV_EXCEPTION || !numeric_argument(length, &number))
    return false;
  number = number > 0 ? trunc(number) : 0;
  if (number > 128 * 1024 * 1024) {
    invalid_array_length();
    return false;
  }
  *count = (uint64_t)number;
  *args = *count ? xrealloc(NULL, *count * sizeof **args) : NULL;
  for (uint64_t i = 0; i < *count; ++i) {
    tsv value = get_property(source, num_to_str((double)i));
    if (value == TSV_EXCEPTION) {
      free(*args);
      return false;
    }
    (*args)[i] = value;
  }
  return true;
}

static tsv apply_with_list(tsv target, tsv receiver, tsv list) {
  tsv *args;
  uint64_t count;
  if (!argument_list(list, &args, &count))
    return TSV_EXCEPTION;
  tsv result = call_js(target, receiver, args, count);
  free(args);
  return result;
}

static tsv function_apply(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          NATIVE_NEW_TARGET) {
  (void)self;
  if (!is_function(receiver))
    return not_callable("apply", receiver);
  tsv this_arg = tsllvm_rt_arg(args, n, 0);
  tsv list = tsllvm_rt_arg(args, n, 1);
  return nullish(list) ? call_js(receiver, this_arg, NULL, 0)
                       : apply_with_list(receiver, this_arg, list);
}

// The first two captures hold [[BoundTargetFunction]] and [[BoundThis]].
static tsv bound_call(tsv self, tsv receiver, const tsv *args, uint64_t count,
                      tsv new_target) {
  (void)receiver;
  tsfunction *function = as_function(self);
  tsv target = function->captures[0].value;
  uint64_t prefix = function->count - 2;
  tsv *combined =
      prefix ? xrealloc(NULL, (prefix + count) * sizeof *args) : NULL;
  if (combined) {
    for (uint64_t i = 0; i < prefix; ++i)
      combined[i] = function->captures[i + 2].value;
    if (count)
      memcpy(combined + prefix, args, count * sizeof *args);
    args = combined;
  }
  tsv result =
      new_target == TSV_UNDEFINED
          ? call_js(target, function->captures[1].value, args, prefix + count)
          : construct(target, new_target == self ? target : new_target, args,
                      prefix + count);
  free(combined);
  return result;
}

static tsv bound_target(tsv function) {
  return as_function(function)->code == bound_call
             ? capture_slot(function, 0)->value
             : TSV_UNDEFINED;
}

static tsv function_bind(tsv self, tsv receiver, const tsv *args, uint64_t n,
                         NATIVE_NEW_TARGET) {
  (void)self;
  if (!is_function(receiver)) {
    type_error("Bind must be called on a function");
    return TSV_EXCEPTION;
  }
  tsv prototype = get_prototype(receiver);
  if (prototype == TSV_EXCEPTION)
    return prototype;
  uint64_t prefix = n ? n - 1 : 0;
  double length = 0;
  tsv found = own_descriptor(receiver, key_length(), NULL, NULL);
  if (found == TSV_EXCEPTION)
    return found;
  if (found == TSV_TRUE) {
    tsv value = get_property(receiver, key_length());
    if (value == TSV_EXCEPTION)
      return value;
    if (is_num(value))
      length = fmax(0, trunc(to_d(value)) - (double)prefix);
  }
  tsv name = get_property(receiver, key_name());
  if (name == TSV_EXCEPTION)
    return name;
  tsstr *bound_name =
      str_concat(ascii("bound "), is_str(name) ? as_str(name) : empty_string());
  if (!bound_name)
    return TSV_EXCEPTION;
  tsv result = tsllvm_rt_closure(
      bound_call, from_str(bound_name),
      from_str(ascii("function () { [native code] }")), 0, 0, prefix + 2);
  tsfunction *function = as_function(result);
  function->realm = NULL;
  if (is_constructor(receiver))
    function->construct = bound_call;
  function->captures[0].value = receiver;
  function->captures[1].value = tsllvm_rt_arg(args, n, 0);
  for (uint64_t i = 0; i < prefix; ++i)
    function->captures[i + 2].value = args[i + 1];
  function->object.properties.prototype = prototype;
  define(&function->object, key_length(), from_d(length), CONFIGURABLE);
  define(&function->object, key_name(), from_str(bound_name), CONFIGURABLE);
  return result;
}
