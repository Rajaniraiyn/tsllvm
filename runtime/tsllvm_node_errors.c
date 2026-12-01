// Common error descriptors for native Node built-ins.
static RT_COLD tsv node_error(const char *kind, const char *code,
                              const console_line *message) {
  char *text = xrealloc(NULL, 3 * message->len + 1);
  size_t length = encode_units(message->units, message->len, text, false);
  tsllvm_rt_throw_error(kind, strlen(kind), text, length);
  free(text);
  tsv error = tsllvm_rt_take_exception();
  define(as_object(error), ascii("code"), from_str(ascii(code)), DATA_PROPERTY);
  tsllvm_rt_raise(error);
  return TSV_EXCEPTION;
}

static RT_COLD tsv node_error_ascii(const char *kind, const char *code,
                                    const char *message) {
  CONSOLE_LINE(line);
  put_cstr(&line, message);
  tsv result = node_error(kind, code, &line);
  dispose_line(&line);
  return result;
}

static void node_received(console_line *line, tsv value) {
  if (value == TSV_NULL || value == TSV_UNDEFINED) {
    put_cstr(line, value == TSV_NULL ? "null" : "undefined");
  } else if (is_object(value) && !is_function(value)) {
    put_cstr(line, "an instance of ");
    if (is_array(value))
      put_cstr(line, "Array");
    else if (binary_brand(value, TSV_HEAP_TYPED_ARRAY))
      put_cstr(line, typed_array_name((tsview *)as_object(value)));
    else
      put_cstr(line, "Object");
  } else if (is_function(value)) {
    put_cstr(line, "function");
    tsv name = as_function(value)->name;
    if (is_str(name) && as_str(name)->len) {
      put_unit(line, ' ');
      put_str(line, as_str(name));
    }
  } else {
    put_cstr(line, "type ");
    put_str(line, as_str(tsllvm_rt_unary_typeof(value)));
    put_cstr(line, " (");
    if (is_str(value))
      put_quoted(line, as_str(value)->units, as_str(value)->len);
    else if (is_num(value))
      put_number(line, to_d(value));
    else if (is_bigint(value))
      put_bigint(line, value);
    else
      put_str(line, diagnostic_value(value));
    put_unit(line, ')');
  }
}

static RT_COLD tsv node_invalid_type(const char *expected, tsv value) {
  CONSOLE_LINE(line);
  put_cstr(&line, expected);
  put_cstr(&line, ". Received ");
  node_received(&line, value);
  tsv result = node_error("TypeError", "ERR_INVALID_ARG_TYPE", &line);
  dispose_line(&line);
  return result;
}

static RT_COLD tsv node_out_of_range(const char *name, const char *range,
                                     tsv value) {
  CONSOLE_LINE(line);
  put_cstr(&line, "The value of \"");
  put_cstr(&line, name);
  put_cstr(&line, "\" is out of range. It must be ");
  put_cstr(&line, range);
  put_cstr(&line, ". Received ");
  if (is_num(value))
    put_number(&line, to_d(value));
  else
    put_str(&line, diagnostic_value(value));
  tsv result = node_error("RangeError", "ERR_OUT_OF_RANGE", &line);
  dispose_line(&line);
  return result;
}
