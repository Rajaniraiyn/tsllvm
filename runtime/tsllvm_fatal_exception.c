void tsllvm_rt_raise_at(tsv value, const uint8_t *site) {
  pending_throw_site = site;
  pending_exception = value;
}

uint64_t tsllvm_rt_exception_site(void) { return (uintptr_t)exception_site(); }

void tsllvm_rt_resume_raise(tsv value, uint64_t site) {
  tsllvm_rt_raise_at(value, (const uint8_t *)(uintptr_t)site);
}

static RT_NORETURN RT_COLD void report_exception_value(tsv value) {
  CONSOLE_LINE(line);
  put_cstr(&line, "Uncaught ");
  if (is_error(value)) {
    tsstr *display = to_string(value);
    if (display)
      put_str(&line, display);
    else
      put_cstr(&line, "Error");
  } else {
    put_plain(&line, value);
  }
  emit_line(&line, STDERR_FILENO, 0);
  dispose_line(&line);
  _Exit(1);
}

static tsv read_fatal_property(tsv object, tsstr *key) {
  tsv value = get_property(object, key);
  if (value == TSV_EXCEPTION)
    tsllvm_rt_take_exception();
  return value;
}

static bool inspect_fatal_object(console_line *line, tsv value) {
  // Node reads .stack once before notifying the inspector and once before
  // inspecting the thrown value. An ordinary object's stack remains one of
  // its properties for inspection.
  tsv stack = read_fatal_property(value, stack_key());
  tsv current = read_fatal_property(value, stack_key());
  if (current != TSV_EXCEPTION) {
    stack = current;
    if (is_function(value) && !as_function(value)->class)
      put_inspect_function(line, as_function(value), false);
    else
      put_inspect_object(line, value, 5, 3, 80, false);
    if (pending_exception == TSV_HOLE)
      return true;
    tsllvm_rt_take_exception();
    line->len = 0;
  }
  if (stack != TSV_EXCEPTION && stack != TSV_UNDEFINED) {
    tsstr *text = to_string(stack);
    if (text && text->len) {
      put_str(line, text);
      return true;
    }
    if (!text)
      tsllvm_rt_take_exception();
  }

  tsv message = read_fatal_property(value, key_message());
  tsv name = read_fatal_property(value, key_name());
  if (message != TSV_EXCEPTION && message != TSV_UNDEFINED &&
      name != TSV_EXCEPTION && name != TSV_UNDEFINED) {
    tsstr *description = to_string(name);
    if (description)
      put_str(line, description);
    else
      tsllvm_rt_take_exception();
    put_cstr(line, ": ");
    tsstr *detail = to_string(message);
    if (detail)
      put_str(line, detail);
    else
      tsllvm_rt_take_exception();
  } else {
    tsstr *text = to_string(value);
    if (text)
      put_str(line, text);
    else
      put_cstr(line, "<toString() threw exception>");
  }
  return false;
}

static RT_NORETURN RT_COLD void report_non_error(tsv value, const char *excerpt,
                                                 size_t length) {
  tsllvm_rt_console_write(STDERR_FILENO, excerpt, length);
  CONSOLE_LINE(line);
  bool shows_trace = false;
  if (RT_LINKED(TSLLVM_LINK_OBJECTS) && is_object(value)) {
    shows_trace = inspect_fatal_object(&line, value);
  } else {
    // Node's fatal conversion of a Symbol leaves the message empty.
    if (!is_symbol(value))
      put_str(&line, to_string(value));
  }
  if (!shows_trace)
    put_cstr(&line, "\n(Use `node --trace-uncaught ...` to show where the "
                    "exception was thrown)");
  put_cstr(&line, "\n\nNode.js v26.13.1");
  emit_line(&line, STDERR_FILENO, 0);
  dispose_line(&line);
  _Exit(1);
}

RT_NORETURN RT_COLD void tsllvm_rt_report_exception(void) {
  const uint8_t *site = exception_site();
  tsv value = tsllvm_rt_take_exception();
  if (site && !is_error(value)) {
    // Excerpt length is little-endian, followed by raw UTF-8 bytes.
    uint32_t length = (uint32_t)site[0] | ((uint32_t)site[1] << 8) |
                      ((uint32_t)site[2] << 16) | ((uint32_t)site[3] << 24);
    report_non_error(value, (const char *)site + 4, length);
  }
  report_exception_value(value);
}

RT_NORETURN RT_COLD void tsllvm_rt_report_esm_exception(void) {
  tsv value = tsllvm_rt_take_exception();
  if (is_error(value))
    report_exception_value(value);

  // During ESM startup Node rethrows a rejected module evaluation from
  // run_main. A primitive cannot carry source information across that hop.
  // These coordinates refer to the pinned Node release's loader.
  static const char excerpt[] = "\nnode:internal/modules/run_main:111\n"
                                "    triggerUncaughtException(\n"
                                "    ^\n";
  report_non_error(value, excerpt, sizeof(excerpt) - 1);
}

static RT_NORETURN RT_COLD void report_microtask_exception(void) {
  tsv value = tsllvm_rt_take_exception();
  if (is_error(value))
    report_exception_value(value);
  static const char excerpt[] = "\n<anonymous_script>:0\n\n";
  report_non_error(value, excerpt, sizeof(excerpt) - 1);
}
