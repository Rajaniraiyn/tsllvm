// Shared Node console formatting, included in the runtime and compiler builds.
// Formatting uses UTF-16 so surrogate pairs can join across argument
// boundaries.

typedef struct {
  uint16_t small[128];
  uint16_t *units;
  size_t len, cap;
} console_line;

#define CONSOLE_LINE(name) console_line name = {.units = name.small, .cap = 128}

static void dispose_line(console_line *line) {
  if (line->units != line->small)
    free(line->units);
}

static void put_units(console_line *line, const uint16_t *u, size_t n) {
  if (!n)
    return;
  if (line->len + n > line->cap) {
    line->cap = (line->len + n) * 2;
    if (line->units == line->small) {
      line->units = xrealloc(NULL, line->cap * sizeof(uint16_t));
      memcpy(line->units, line->small, line->len * sizeof(uint16_t));
    } else {
      line->units = xrealloc(line->units, line->cap * sizeof(uint16_t));
    }
  }
  memcpy(line->units + line->len, u, n * sizeof(uint16_t));
  line->len += n;
}

static void put_unit(console_line *line, uint16_t c) { put_units(line, &c, 1); }

static void put_ascii(console_line *line, const char *s, size_t n) {
  for (size_t i = 0; i < n; i++)
    put_unit(line, (uint8_t)s[i]);
}

static void put_cstr(console_line *line, const char *s) {
  put_ascii(line, s, strlen(s));
}
static void put_str(console_line *line, tsstr *s) {
  put_units(line, s->units, s->len);
}

static void put_number_raw(console_line *line, double d) {
  char buf[40];
  put_ascii(line, buf, (size_t)num_format(d, buf));
}

/// util.inspect's formatNumber: like ToString but keeps the sign of -0.
static size_t inspect_number(double number, char *bytes) {
  if (number == 0 && signbit(number)) {
    memcpy(bytes, "-0", 2);
    return 2;
  }
  return (size_t)num_format(number, bytes);
}
static void put_number(console_line *line, double d) {
  char bytes[40];
  put_ascii(line, bytes, inspect_number(d, bytes));
}

static bool is_lone_surrogate(const uint16_t *u, uint32_t n, uint32_t i) {
  uint16_t c = u[i];
  if (c >= 0xD800 && c <= 0xDBFF)
    return !(i + 1 < n && u[i + 1] >= 0xDC00 && u[i + 1] <= 0xDFFF);
  if (c >= 0xDC00 && c <= 0xDFFF)
    return !(i > 0 && u[i - 1] >= 0xD800 && u[i - 1] <= 0xDBFF);
  return false;
}

static bool contains_ascii(const uint16_t *units, uint32_t len,
                           const char *needle) {
  size_t m = strlen(needle);
  for (uint32_t i = 0; i + m <= len; i++) {
    size_t j = 0;
    while (j < m && units[i + j] == (uint8_t)needle[j])
      j++;
    if (j == m)
      return true;
  }
  return false;
}

static void put_quoted(console_line *line, const uint16_t *units,
                       uint32_t len) {
  uint16_t quote = '\'';
  if (contains_ascii(units, len, "'")) {
    if (!contains_ascii(units, len, "\""))
      quote = '"';
    else if (!contains_ascii(units, len, "`") &&
             !contains_ascii(units, len, "${"))
      quote = '`';
  }
  put_unit(line, quote);
  for (uint32_t i = 0; i < len; i++) {
    uint16_t c = units[i];
    char esc[12];
    if (c == quote || c == '\\') {
      put_unit(line, '\\');
      put_unit(line, c);
    } else if (c < 0x20 || (c >= 0x7F && c <= 0x9F)) {
      switch (c) {
      case '\b':
        put_cstr(line, "\\b");
        break;
      case '\t':
        put_cstr(line, "\\t");
        break;
      case '\n':
        put_cstr(line, "\\n");
        break;
      case '\f':
        put_cstr(line, "\\f");
        break;
      case '\r':
        put_cstr(line, "\\r");
        break;
      default:
        snprintf(esc, sizeof esc, "\\x%02X", c);
        put_cstr(line, esc);
      }
    } else if (is_lone_surrogate(units, len, i)) {
      snprintf(esc, sizeof esc, "\\u%04x", c);
      put_cstr(line, esc);
    } else {
      put_unit(line, c);
    }
  }
  put_unit(line, quote);
}

static void put_inspect_string_at_indent(console_line *line, tsstr *s,
                                         unsigned indent, unsigned limit) {
  uint32_t len = s->len > 10000 ? 10000 : s->len;
  uint32_t start = 0;
  if (len + indent + 4 > limit) {
    for (uint32_t i = 0; i + 1 < len; i++) {
      if (s->units[i] == '\n') {
        put_quoted(line, s->units + start, i + 1 - start);
        put_cstr(line, " +\n");
        for (unsigned j = 0; j < indent + 2; j++)
          put_unit(line, ' ');
        start = i + 1;
      }
    }
  }
  put_quoted(line, s->units + start, len - start);
  if (s->len > len) {
    char trailer[48];
    uint32_t remaining = s->len - len;
    snprintf(trailer, sizeof trailer, "... %u more character%s", remaining,
             remaining == 1 ? "" : "s");
    put_cstr(line, trailer);
  }
}

static void put_inspect_string(console_line *line, tsstr *s) {
  put_inspect_string_at_indent(line, s, 0, 80);
}

static void put_function_label(console_line *line, tsfunction *fn) {
  tsstr *name = as_str(fn->name);
  if (name->len) {
    put_cstr(line, "[Function: ");
    put_str(line, name);
    put_unit(line, ']');
  } else {
    put_cstr(line, "[Function (anonymous)]");
  }
}

static void put_inspect_function(console_line *line, tsfunction *fn,
                                 bool show_hidden) {
  if (show_hidden && fn->ordinary)
    put_cstr(line, "<ref *1> ");
  put_function_label(line, fn);
  if (!show_hidden)
    return;

  // Node exposes an ordinary function's constructor cycle in %o.
  put_cstr(line, fn->ordinary ? " {\n  [length]: " : " { [length]: ");
  put_number(line, (double)fn->arity);
  put_cstr(line, fn->ordinary ? ",\n  [name]: " : ", [name]: ");
  put_inspect_string(line, as_str(fn->name));
  if (fn->ordinary)
    put_cstr(line, ",\n  [prototype]: { [constructor]: [Circular *1] }\n}");
  else
    put_cstr(line, " }");
}

// Functions whose prototype is Function.prototype go through the object
// inspector, which prints their own properties like Node. A function whose
// properties are not initialized yet will inherit Function.prototype.
static bool inspect_plain_function(tsv v) {
  return RT_LINKED(TSLLVM_LINK_OBJECTS) && is_function(v) &&
         !as_function(v)->class &&
         (!as_object(v)->properties.prototype ||
          as_object(v)->properties.prototype == function_prototype);
}

#include "tsllvm_inspect_object.c"

static void put_bigint(console_line *line, tsv value) {
  tsstr *text = bigint_string_flat(value, 10, true);
  if (!text)
    return;
  put_str(line, text);
  put_unit(line, 'n');
  free(text);
}

static void put_inspect(console_line *line, tsv v) {
  if (RT_LINKED(TSLLVM_LINK_OBJECTS) &&
      (is_proxy(v) || is_plain_object(v) ||
       (is_function(v) && as_function(v)->class) ||
       (RT_LINKED(TSLLVM_LINK_STACKS) && is_error(v)) ||
       inspect_plain_function(v)))
    put_inspect_object(line, v, 2, 3, 80, false);
  else if (is_error(v))
    fatal("printing Error objects requires Node.js stack formatting");
  else if (RT_LINKED(TSLLVM_LINK_OBJECTS) && is_function(v))
    put_inspect_function(line, as_function(v), false);
  else if (is_num(v))
    put_number(line, to_d(v));
  else if (is_bigint(v))
    put_bigint(line, v);
  else if (is_str(v))
    put_inspect_string(line, as_str(v));
  else if (is_symbol(v))
    put_str(line, symbol_description_string(as_str(v)));
  else
    put_str(line, to_string(v));
}

// util.inspect's formatting of one value once options are parsed and any
// custom inspection hook has run.
static void put_inspect_value(console_line *line, tsv value,
                              tsinspect_options *options) {
  if (is_proxy(value) || is_plain_object(value) ||
      (is_function(value) && as_function(value)->class) ||
      (RT_LINKED(TSLLVM_LINK_STACKS) && is_error(value)) ||
      inspect_plain_function(value)) {
    inspect_object(line, value, options, NULL, 0);
  } else if (is_function(value)) {
    put_inspect_function(line, as_function(value), options->show_hidden);
  } else if (is_error(value)) {
    tsv stack = get_property(value, ascii("stack"));
    tsstr *text = is_str(stack)            ? as_str(stack)
                  : stack == TSV_EXCEPTION ? NULL
                                           : to_string(value);
    if (text)
      put_str(line, text);
  } else {
    put_inspect(line, value);
  }
}

// console.dir(value, options) writes util.inspect(value, {customInspect:
// false, ...options}). Only an object spreads options.
static void format_console_dir(console_line *line, const tsv *args,
                               size_t count) {
  tsv given = count > 1 && is_object(args[1]) ? args[1] : TSV_UNDEFINED;
  tsinspect_options options;
  bool custom;
  if (node_inspection_options(given, TSV_UNDEFINED, &options, &custom))
    put_inspect_value(line, count ? args[0] : TSV_UNDEFINED, &options);
}

/// JSON.stringify for primitives (QuoteJSONString for strings).
static void put_json(console_line *line, tsv v) {
  if (is_bigint(v)) {
    type_error("Do not know how to serialize a BigInt");
    return;
  }
  if (is_function(v) || is_symbol(v)) {
    put_str(line, s_undefined());
    return;
  }
  if (is_num(v)) {
    double d = to_d(v);
    if (!isfinite(d))
      put_cstr(line, "null");
    else
      put_number_raw(line, d);
    return;
  }
  if (!is_str(v)) {
    put_str(line, to_string(v));
    return;
  }
  tsstr *s = as_str(v);
  put_unit(line, '"');
  for (uint32_t i = 0; i < s->len; i++) {
    uint16_t c = s->units[i];
    char esc[8];
    switch (c) {
    case '"':
      put_cstr(line, "\\\"");
      break;
    case '\\':
      put_cstr(line, "\\\\");
      break;
    case '\b':
      put_cstr(line, "\\b");
      break;
    case '\f':
      put_cstr(line, "\\f");
      break;
    case '\n':
      put_cstr(line, "\\n");
      break;
    case '\r':
      put_cstr(line, "\\r");
      break;
    case '\t':
      put_cstr(line, "\\t");
      break;
    default:
      if (c < 0x20 || is_lone_surrogate(s->units, s->len, i)) {
        snprintf(esc, sizeof esc, "\\u%04x", c);
        put_cstr(line, esc);
      } else {
        put_unit(line, c);
      }
    }
  }
  put_unit(line, '"');
}

static void put_plain(console_line *line, tsv v) {
  if (is_str(v))
    put_str(line, as_str(v));
  else
    put_inspect(line, v);
}

#ifndef TSLLVM_CONSOLE_COMPILER
static void put_formatted_json(console_line *line, tsv value);
#endif

static void format_args(console_line *line, const tsv *args, size_t count,
                        const char *prefix) {
  size_t a = 0;
  if (count > 1 && is_str(args[0])) {
    tsstr *f = as_str(args[0]);
    if (prefix) {
      put_cstr(line, prefix);
      put_unit(line, ' ');
    }
    a = 1;
    uint32_t last = 0;
    for (uint32_t i = 0; i + 1 < f->len; i++) {
      if (f->units[i] != '%')
        continue;
      uint16_t c = f->units[++i];
      if (a < count) {
        tsv arg;
        switch (c) {
        case 's':
        case 'd':
        case 'i':
        case 'f':
        case 'j':
        case 'o':
        case 'O':
        case 'c':
          put_units(line, f->units + last, i - 1 - last);
          arg = args[a++];
          if (is_bigint(arg) && (c == 's' || c == 'd' || c == 'i')) {
            put_bigint(line, arg);
          } else if (c == 's') {
            if (RT_LINKED(TSLLVM_LINK_OBJECTS) &&
                (is_plain_object(arg) ||
                 (RT_LINKED(TSLLVM_LINK_STACKS) && is_error(arg))))
              put_inspect_object(line, arg, 0, 3, 80, false);
            else if (is_num(arg))
              put_number(line, to_d(arg));
            else if (is_symbol(arg))
              put_str(line, symbol_description_string(as_str(arg)));
            else {
              tsstr *text = to_string(arg);
              if (!text)
                return;
              put_str(line, text);
            }
          } else if (c == 'd') {
            if (is_symbol(arg)) {
              put_number(line, NAN);
            } else {
              tsv number = number_call(TSV_UNDEFINED, TSV_UNDEFINED, &arg, 1,
                                       TSV_UNDEFINED);
              if (number == TSV_EXCEPTION)
                return;
              put_number(line, to_d(number));
            }
          } else if ((c == 'i' || c == 'f') && is_symbol(arg)) {
            put_number(line, NAN);
          } else if (c == 'i' || c == 'f') {
            bool number = is_num(arg), bigint = is_bigint(arg);
            tsstr *text = number   ? num_to_str_flat(to_d(arg), true)
                          : bigint ? bigint_string_flat(arg, 10, true)
                                   : to_string(arg);
            if (!text)
              return;
            put_number(line, c == 'i' ? parse_int(text, 0) : parse_float(text));
            if (number || bigint)
              free(text);
          } else if (c == 'j') {
#ifndef TSLLVM_CONSOLE_COMPILER
            if (RT_LINKED(TSLLVM_LINK_OBJECTS) &&
                (is_object(arg) || is_bigint(arg)))
              put_formatted_json(line, arg);
            else
#endif
              put_json(line, arg);
          } else if (c == 'o' || c == 'O') {
            if (RT_LINKED(TSLLVM_LINK_OBJECTS) &&
                (is_proxy(arg) || is_plain_object(arg) ||
                 (is_function(arg) && as_function(arg)->class) ||
                 (RT_LINKED(TSLLVM_LINK_STACKS) && is_error(arg)) ||
                 inspect_plain_function(arg)))
              put_inspect_object(line, arg, c == 'o' ? 4 : 2, 3, 80, c == 'o');
            else if (RT_LINKED(TSLLVM_LINK_OBJECTS) && is_function(arg))
              put_inspect_function(line, as_function(arg), c == 'o');
            else
              put_inspect(line, arg);
          }
          if (pending_exception != TSV_HOLE)
            return;
          last = i + 1;
          break;
        case '%':
          put_units(line, f->units + last, i - last);
          last = i + 1;
          break;
        default:
          break;
        }
      } else if (c == '%') {
        put_units(line, f->units + last, i - last);
        last = i + 1;
      }
    }
    put_units(line, f->units + last, f->len - last);
    for (; a < count; a++) {
      put_unit(line, ' ');
      put_plain(line, args[a]);
      if (pending_exception != TSV_HOLE)
        return;
    }
  } else {
    if (prefix)
      put_cstr(line, prefix);
    for (; a < count; a++) {
      if (a || prefix)
        put_unit(line, ' ');
      put_plain(line, args[a]);
      if (pending_exception != TSV_HOLE)
        return;
    }
  }
}

static void format_console(console_line *line, enum ts_console_method method,
                           const tsv *args, size_t count) {
  if (method == TS_CONSOLE_DIR) {
    format_console_dir(line, args, count);
  } else if (method != TS_CONSOLE_ASSERT) {
    format_args(line, args, count, NULL);
  } else if (count > 1 && is_str(args[1])) {
    format_args(line, args + 1, count - 1, "Assertion failed:");
  } else {
    format_args(line, count ? args + 1 : NULL, count ? count - 1 : 0,
                "Assertion failed");
  }
}

static bool console_has_line(enum ts_console_method method, const tsv *args,
                             size_t count) {
  if (method == TS_CONSOLE_ASSERT)
    return !count || !truthy(args[0]);
  return method != TS_CONSOLE_GROUP || count != 0;
}

#ifndef TSLLVM_CONSOLE_COMPILER

static bool (*console_host_write)(int fd, const char *bytes, size_t length);

// The host stream receives one complete record. Retry interrupted or partial
// writes so the next console call cannot overtake this record.
__attribute__((always_inline)) void
tsllvm_rt_console_write(int32_t fd, const char *bytes, uint64_t len) {
  if (RT_LINKED(TSLLVM_LINK_HOST_JOBS) && console_host_write &&
      console_host_write(fd, bytes, len))
    return;
  while (len) {
    ssize_t written = write(fd, bytes, len);
    if (written < 0 && errno == EINTR)
      continue;
    if (written <= 0)
      break;
    bytes += written;
    len -= (size_t)written;
  }
}

static void emit_bytes(int32_t fd, const char *bytes, size_t len,
                       size_t indent) {
  if (indent == 0) {
    tsllvm_rt_console_write(fd, bytes, len);
    return;
  }
  size_t lines = 1;
  for (size_t i = 0; i + 1 < len; i++)
    lines += bytes[i] == '\n';
  char small[384];
  size_t size = len + lines * indent;
  char *out = size <= sizeof small ? small : xrealloc(NULL, size);
  memset(out, ' ', indent);
  size_t k = indent;
  for (size_t i = 0; i < len; i++) {
    out[k++] = bytes[i];
    if (bytes[i] == '\n' && i + 1 < len) {
      memset(out + k, ' ', indent);
      k += indent;
    }
  }
  tsllvm_rt_console_write(fd, out, k);
  if (out != small)
    free(out);
}

static void emit_units(const uint16_t *units, size_t len, int32_t fd,
                       size_t indent) {
  char small[384];
  size_t capacity = len * 3 + 1;
  char *bytes = capacity <= sizeof small ? small : xrealloc(NULL, capacity);
  size_t n = encode_units(units, len, bytes, true);
  bytes[n++] = '\n';
  emit_bytes(fd, bytes, n, indent);
  if (bytes != small)
    free(bytes);
}

static void emit_line(const console_line *line, int32_t fd, size_t indent) {
  emit_units(line->units, line->len, fd, indent);
}

// These hold JS-visible console state. Formatting and argument storage belong
// to each call. The runtime currently runs one JS isolate per process.
static size_t console_indent;

void tsllvm_rt_console_write_grouped(int32_t fd, const char *bytes,
                                     uint64_t len) {
  emit_bytes(fd, bytes, len, console_indent);
}

void tsllvm_rt_console_group(void) { console_indent += 2; }

void tsllvm_rt_console_group_end(void) {
  if (console_indent != 0)
    console_indent -= 2;
}

static void print_one(int32_t fd, tsv value, size_t indent) {
  if (is_str(value)) {
    tsstr *s = as_str(value);
    emit_units(s->units, s->len, fd, indent);
  } else if (is_num(value)) {
    char bytes[40];
    size_t len = inspect_number(to_d(value), bytes);
    bytes[len++] = '\n';
    emit_bytes(fd, bytes, len, indent);
  } else {
    CONSOLE_LINE(line);
    put_plain(&line, value);
    if (pending_exception == TSV_HOLE)
      emit_line(&line, fd, indent);
    dispose_line(&line);
  }
}

void tsllvm_rt_console_one(int32_t fd, tsv value, int32_t grouped) {
  print_one(fd, value, grouped ? console_indent : 0);
}

typedef struct console_count {
  struct console_count *next;
  tsstr *label;
  bool owns_label;
  double value;
} console_count;

static console_count *console_counts;

typedef struct count_warning {
  struct count_warning *next;
  tsstr *label;
  bool owns_label;
} count_warning;

static count_warning *warning_head, *warning_tail;

static void flush_count_warnings(void) {
  if (getenv("NODE_NO_WARNINGS") &&
      strcmp(getenv("NODE_NO_WARNINGS"), "1") == 0)
    return;
  char prefix[48];
  snprintf(prefix, sizeof prefix, "(node:%ld) Warning: Count for '",
           (long)getpid());
  bool first = true;
  while (warning_head) {
    count_warning *warning = warning_head;
    warning_head = warning->next;
    CONSOLE_LINE(line);
    put_cstr(&line, prefix);
    put_str(&line, warning->label);
    put_cstr(&line, "' does not exist");
    if (first) {
      put_cstr(&line, "\n(Use `node --trace-warnings ...` to show where the "
                      "warning was created)");
      first = false;
    }
    // Node sends deferred warnings through console.error at delivery time.
    emit_line(&line, STDERR_FILENO, console_indent);
    dispose_line(&line);
    if (warning->owns_label)
      free(warning->label);
    free(warning);
  }
}

static void queue_count_warning(tsstr *label, bool owns_label) {
  count_warning *warning = xrealloc(NULL, sizeof *warning);
  *warning = (count_warning){.label = label, .owns_label = owns_label};
  if (warning_tail) {
    warning_tail->next = warning;
  } else {
    warning_head = warning;
    atexit(flush_count_warnings);
  }
  warning_tail = warning;
}

typedef tsv (*count_writer)(tsv message);

static tsv count_label(tsv value, bool reset, size_t indent,
                       count_writer writer) {
  // count coerces before lookup. countReset checks the uncoerced key first.
  bool numeric = is_num(value);
  tsstr *label;
  if (numeric)
    label = num_to_str_flat(to_d(value), true);
  else
    label = value == TSV_UNDEFINED ? s_default_label() : to_string(value);
  if (!label)
    return TSV_EXCEPTION;
  if (reset && value != TSV_UNDEFINED && !is_str(value)) {
    queue_count_warning(label, numeric);
    return TSV_UNDEFINED;
  }
  console_count **slot = &console_counts;
  while (*slot && !str_eq((*slot)->label, label))
    slot = &(*slot)->next;

  if (reset) {
    if (*slot) {
      console_count *entry = *slot;
      *slot = entry->next;
      if (entry->owns_label)
        free(entry->label);
      free(entry);
    } else {
      queue_count_warning(label, false);
    }
    return TSV_UNDEFINED;
  }

  if (!*slot) {
    *slot = xrealloc(NULL, sizeof **slot);
    **slot = (console_count){.label = label, .owns_label = numeric};
  } else if (numeric) {
    free(label);
  }
  (*slot)->value++;
  CONSOLE_LINE(line);
  put_str(&line, (*slot)->label);
  put_cstr(&line, ": ");
  put_number(&line, (*slot)->value);
  if (writer) {
    tsstr *text = str_alloc((uint32_t)line.len);
    memcpy(text->units, line.units, line.len * sizeof(uint16_t));
    dispose_line(&line);
    return writer(from_str(text));
  }
  emit_line(&line, STDOUT_FILENO, indent);
  dispose_line(&line);
  return TSV_UNDEFINED;
}

void tsllvm_rt_console_count(int32_t reset, tsv label, int32_t grouped) {
  count_label(label, reset, grouped ? console_indent : 0, NULL);
}

void tsllvm_rt_console(int32_t method, const tsv *args, uint64_t count,
                       int32_t grouped) {
  if (console_has_line(method, args, count)) {
    CONSOLE_LINE(line);
    format_console(&line, method, args, count);
    int fd = (method == TS_CONSOLE_ERROR || method == TS_CONSOLE_ASSERT)
                 ? STDERR_FILENO
                 : STDOUT_FILENO;
    if (pending_exception == TSV_HOLE)
      emit_line(&line, fd, grouped ? console_indent : 0);
    dispose_line(&line);
  }
  if (method == TS_CONSOLE_GROUP && pending_exception == TSV_HOLE)
    tsllvm_rt_console_group();
}

void tsllvm_rt_console_apply(int32_t method, const tsv *args, uint64_t count,
                             int32_t grouped) {
  switch (method) {
  case TS_CONSOLE_GROUP_END:
    tsllvm_rt_console_group_end();
    break;
  case TS_CONSOLE_COUNT:
  case TS_CONSOLE_COUNT_RESET:
    tsllvm_rt_console_count(method == TS_CONSOLE_COUNT_RESET,
                            count ? args[0] : TSV_UNDEFINED, grouped);
    break;
  default:
    tsllvm_rt_console(method, args, count, grouped);
  }
}

#else
#include "tsllvm_console_compiler.c"
#endif
