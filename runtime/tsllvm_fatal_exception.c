void tsllvm_rt_raise_at(tsv value, const uint8_t *site) {
  pending_throw_site = site;
  pending_exception = value;
}

uint64_t tsllvm_rt_exception_site(void) {
  return (uintptr_t)pending_throw_site;
}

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

static RT_NORETURN RT_COLD void report_primitive(tsv value, const char *excerpt,
                                                 size_t length) {
  tsllvm_rt_console_write(STDERR_FILENO, excerpt, length);
  CONSOLE_LINE(line);
  // Node's fatal conversion of a Symbol leaves the message empty.
  if (!is_symbol(value))
    put_str(&line, to_string(value));
  put_cstr(&line, "\n(Use `node --trace-uncaught ...` to show where the "
                  "exception was thrown)\n"
                  "\nNode.js v26.13.1");
  emit_line(&line, STDERR_FILENO, 0);
  dispose_line(&line);
  _Exit(1);
}

RT_NORETURN RT_COLD void tsllvm_rt_report_exception(void) {
  const uint8_t *site = pending_throw_site;
  tsv value = tsllvm_rt_take_exception();
  if (site && !is_object(value)) {
    // Excerpt length is little-endian, followed by raw UTF-8 bytes.
    uint32_t length = (uint32_t)site[0] | ((uint32_t)site[1] << 8) |
                      ((uint32_t)site[2] << 16) | ((uint32_t)site[3] << 24);
    report_primitive(value, (const char *)site + 4, length);
  }
  report_exception_value(value);
}

RT_NORETURN RT_COLD void tsllvm_rt_report_esm_exception(void) {
  tsv value = tsllvm_rt_take_exception();
  if (is_object(value))
    report_exception_value(value);

  // During ESM startup Node rethrows a rejected module evaluation from
  // run_main. A primitive cannot carry source information across that hop.
  // These coordinates refer to the pinned Node release's loader.
  static const char excerpt[] = "\nnode:internal/modules/run_main:111\n"
                                "    triggerUncaughtException(\n"
                                "    ^\n";
  report_primitive(value, excerpt, sizeof(excerpt) - 1);
}

static RT_NORETURN RT_COLD void report_microtask_exception(void) {
  tsv value = tsllvm_rt_take_exception();
  if (is_object(value))
    report_exception_value(value);
  static const char excerpt[] = "\n<anonymous_script>:0\n\n";
  report_primitive(value, excerpt, sizeof(excerpt) - 1);
}
