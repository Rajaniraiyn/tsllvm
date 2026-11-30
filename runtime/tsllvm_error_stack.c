// Node v26.13.1 lib/internal/errors.js exposes a replaceable, constructable
// wrapper around the default stack formatter.
STATIC_STR(stack_prepare_name, "ErrorPrepareStackTrace")
STATIC_STR(stack_prepare_source,
           "function ErrorPrepareStackTrace(error, trace) {\n"
           "  return internalPrepareStackTrace(error, trace);\n"
           "}")
STATIC_STR(stack_frame_separator, "\n    at ")

static tsstr *node_error_brand_symbol;

static tsstr *node_error_brand(void) {
  if (!node_error_brand_symbol)
    node_error_brand_symbol = new_symbol(ascii("kIsNodeError"));
  return node_error_brand_symbol;
}

static tsstr *stack_property_string(tsv error, tsstr *key) {
  tsv value = get_property(error, key);
  return value == TSV_EXCEPTION ? NULL : to_string(value);
}

static tsv stack_error_header(tsv error) {
  tsv branded = tsllvm_rt_object_has(from_key(node_error_brand()), error);
  if (branded == TSV_EXCEPTION)
    return branded;
  if (branded == TSV_FALSE)
    return error_tostring(TSV_UNDEFINED, error, NULL, 0, TSV_UNDEFINED);

  tsstr *name = stack_property_string(error, key_name());
  if (!name)
    return TSV_EXCEPTION;
  tsstr *code = stack_property_string(error, ascii("code"));
  if (!code)
    return TSV_EXCEPTION;
  tsstr *message = stack_property_string(error, key_message());
  if (!message)
    return TSV_EXCEPTION;
  tsstr *header = str_concat(name, ascii(" ["));
  header = header ? str_concat(header, code) : NULL;
  header = header ? str_concat(header, ascii("]: ")) : NULL;
  header = header ? str_concat(header, message) : NULL;
  return header ? from_str(header) : TSV_EXCEPTION;
}

static tsv error_prepare_stack_trace(tsv self, tsv receiver, const tsv *args,
                                     uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv error = tsllvm_rt_arg(args, count, 0);
  tsv header = stack_error_header(error);
  if (header == TSV_EXCEPTION)
    return header;
  tsv trace = tsllvm_rt_arg(args, count, 1);
  tsv length = tsllvm_rt_object_get(trace, from_str(key_length()), NULL);
  if (length == TSV_EXCEPTION)
    return length;
  if (is_num(length) && to_d(length) == 0)
    return header;

  tsstr *separator = stack_frame_separator();
  tsv delimiter = from_str(separator);
  tsv frames = array_join(TSV_UNDEFINED, trace, &delimiter, 1, TSV_UNDEFINED);
  if (frames == TSV_EXCEPTION)
    return frames;
  tsstr *prefix = str_concat(as_str(header), separator);
  tsstr *text = prefix ? str_concat(prefix, as_str(frames)) : NULL;
  return text ? from_str(text) : TSV_EXCEPTION;
}

static tsv make_error_prepare_stack_trace(void) {
  return tsllvm_rt_closure(error_prepare_stack_trace,
                           from_str(stack_prepare_name()),
                           from_str(stack_prepare_source()), 2, 1, 0);
}
