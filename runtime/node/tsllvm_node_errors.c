// Common error descriptors for native Node built-ins.

// Throw a `kind` error that carries a Node-style `code` property.
static RT_COLD tsv throw_coded_error(unsigned kind, tsstr *message,
                                     const char *code) {
  error_constructor(kind);
  tsv error = make_error(kind, from_str(message), TSV_UNDEFINED);
  define(as_object(error), ascii("code"), from_str(ascii(code)), DATA_PROPERTY);
  tsllvm_rt_raise(error);
  return TSV_EXCEPTION;
}

static RT_COLD tsv node_error(unsigned kind, const char *code,
                              const console_line *message) {
  return throw_coded_error(
      kind, str_copy_units(message->units, (uint32_t)message->len), code);
}

static RT_COLD tsv node_error_ascii(unsigned kind, const char *code,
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

static tsv node_finish_invalid_type(console_line *line, tsv value) {
  put_cstr(line, ". Received ");
  node_received(line, value);
  tsv result = node_error(TYPE_ERROR, "ERR_INVALID_ARG_TYPE", line);
  dispose_line(line);
  return result;
}

static RT_COLD tsv node_invalid_type(const char *expected, tsv value) {
  CONSOLE_LINE(line);
  put_cstr(&line, expected);
  return node_finish_invalid_type(&line, value);
}

static RT_COLD tsv node_invalid_named_type(const char *name,
                                           const char *subject,
                                           const char *expected, tsv value) {
  CONSOLE_LINE(line);
  put_cstr(&line, "The \"");
  put_cstr(&line, name);
  put_cstr(&line, "\" ");
  put_cstr(&line, subject);
  put_cstr(&line, " must be ");
  put_cstr(&line, expected);
  return node_finish_invalid_type(&line, value);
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
  tsv result = node_error(RANGE_ERROR, "ERR_OUT_OF_RANGE", &line);
  dispose_line(&line);
  return result;
}

static RT_COLD void node_integer_range_error(tsv arg, const char *name,
                                             int64_t minimum, int64_t maximum) {
  char range[64];
  snprintf(range, sizeof range, ">= %" PRId64 " && <= %" PRId64, minimum,
           maximum);
  node_out_of_range(name, range, arg);
}

static bool node_validate_integer(tsv arg, const char *name, int64_t minimum,
                                  int64_t maximum, double *out) {
  if (!is_num(arg)) {
    node_invalid_named_type(name, "argument", "of type number", arg);
    return false;
  }
  double number = to_d(arg);
  if (!isfinite(number) || trunc(number) != number) {
    node_out_of_range(name, "an integer", arg);
    return false;
  }
  if (number < minimum || number > maximum) {
    node_integer_range_error(arg, name, minimum, maximum);
    return false;
  }
  *out = number;
  return true;
}

static bool node_validate_uint(tsv arg, const char *name, int64_t maximum,
                               uint64_t *out) {
  double number;
  if (!node_validate_integer(arg, name, 0, maximum, &number))
    return false;
  *out = (uint64_t)number;
  return true;
}

#ifndef TSLLVM_CONSOLE_COMPILER
static bool node_validate_int32(tsv arg, const char *name, int32_t minimum,
                                int32_t maximum, int32_t *out) {
  double number;
  if (!node_validate_integer(arg, name, minimum, maximum, &number))
    return false;
  *out = (int32_t)number;
  return true;
}
#endif

static tsstr *node_text_from_units(console_line *line) {
  if (line->len > TSLLVM_MAX_STRING_LENGTH) {
    dispose_line(line);
    range_error("Invalid string length");
    return NULL;
  }
  tsstr *result = str_copy_units(line->units, (uint32_t)line->len);
  dispose_line(line);
  return result;
}

static tsv node_string_or_exception(tsstr *text) {
  return text ? from_str(text) : TSV_EXCEPTION;
}

static RT_COLD tsv node_invalid_value(const char *name, const char *reason,
                                      tsv value) {
  CONSOLE_LINE(message);
  put_cstr(&message, strchr(name, '.') ? "The property '" : "The argument '");
  put_cstr(&message, name);
  put_cstr(&message, "' ");
  put_cstr(&message, reason);
  put_cstr(&message, ". Received ");
  put_inspect(&message, value);
  tsv error = node_error(TYPE_ERROR, "ERR_INVALID_ARG_VALUE", &message);
  dispose_line(&message);
  return error;
}
