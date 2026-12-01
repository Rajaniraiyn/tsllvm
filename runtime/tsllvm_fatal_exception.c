void tsllvm_rt_raise_at(tsv value, const uint8_t *site) {
  restore_pending_exception((tspending_exception){value, site});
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
  tspending_exception exception = take_pending_exception();
  if (exception.site && !is_object(exception.value)) {
    uint32_t length =
        tsllvm_source_read_u32(exception.site + TSLLVM_THROW_EXCERPT_LENGTH);
    report_primitive(exception.value,
                     (const char *)exception.site + TSLLVM_THROW_EXCERPT,
                     length);
  }
  report_exception_value(exception.value);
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
