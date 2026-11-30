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

RT_NORETURN RT_COLD void tsllvm_rt_report_exception(void) {
  report_exception_value(tsllvm_rt_take_exception());
}

RT_NORETURN RT_COLD void tsllvm_rt_report_esm_exception(void) {
  tsv value = tsllvm_rt_take_exception();
  if (is_object(value))
    report_exception_value(value);

  // During ESM startup Node rethrows a rejected module evaluation from
  // run_main. A primitive cannot carry source information across that hop.
  // These coordinates refer to the pinned Node release's loader.
  CONSOLE_LINE(line);
  put_cstr(&line, "\nnode:internal/modules/run_main:111\n"
                  "    triggerUncaughtException(\n"
                  "    ^\n");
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
