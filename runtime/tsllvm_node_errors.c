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

static void node_group_digits(console_line *line, tsstr *text) {
  uint32_t non_digits = text->units[0] == '-' ? 1 : 0;
  for (uint32_t i = 0; i < text->len; ++i) {
    if (i > non_digits && (text->len - i) % 3 == 0)
      put_unit(line, '_');
    put_unit(line, text->units[i]);
  }
}

static void node_format_out_of_range(console_line *line, tsv value) {
  if (is_num(value)) {
    double number = to_d(value);
    if (isfinite(number) && trunc(number) == number &&
        fabs(number) > 4294967296.0)
      node_group_digits(line, to_string(value));
    else
      put_number(line, number);
    return;
  }
  if (is_bigint(value)) {
    tsstr *digits = bigint_string(value, 10);
    tsstr *limit =
        ascii(digits->units[0] == '-' ? "-4294967296" : "4294967296");
    if (digits->len > limit->len ||
        (digits->len == limit->len && str_cmp(digits, limit) > 0))
      node_group_digits(line, digits);
    else
      put_str(line, digits);
    put_unit(line, 'n');
    return;
  }
  put_inspect(line, value);
}

static RT_COLD tsv node_out_of_range(const char *name, const char *range,
                                     tsv value) {
  CONSOLE_LINE(line);
  put_cstr(&line, "The value of \"");
  put_cstr(&line, name);
  put_cstr(&line, "\" is out of range. It must be ");
  put_cstr(&line, range);
  put_cstr(&line, ". Received ");
  node_format_out_of_range(&line, value);
  tsv result = node_error("RangeError", "ERR_OUT_OF_RANGE", &line);
  dispose_line(&line);
  return result;
}

static tsstr *node_text_from_units(console_line *line) {
  if (line->len > UINT32_C(0x1FFFFFE8)) {
    dispose_line(line);
    binary_range_error("Invalid string length");
    return NULL;
  }
  tsstr *result = str_alloc((uint32_t)line->len);
  memcpy(result->units, line->units, line->len * sizeof(uint16_t));
  dispose_line(line);
  return result;
}

static tsv node_string_or_exception(tsstr *text) {
  return text ? from_str(text) : TSV_EXCEPTION;
}
