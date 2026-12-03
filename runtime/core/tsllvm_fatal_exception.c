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

// Node's fatal inspector uses a minimum depth of five and skips custom
// inspection hooks. Keep this on the fatal path so throws caught by JS do
// not perform any formatting or reads of the thrown object's properties.
STATIC_STR(fatal_stack_key, "stack")

static tsv read_fatal_property(tsv value, tsstr *key) {
  tsv result = get_property(value, key);
  if (result == TSV_EXCEPTION)
    take_pending_exception();
  return result;
}

static bool inspect_fatal_object(console_line *line, tsv value) {
  tsv rooted[] = {value, TSV_UNDEFINED, TSV_UNDEFINED};
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, rooted, 3, HEAP_ROOT_BOXED);

  // The before- and after-inspector callbacks each read stack. If inspection
  // throws, Node falls back to the last stack value it managed to read.
  rooted[1] = read_fatal_property(value, fatal_stack_key());
  tsv result = read_fatal_property(value, fatal_stack_key());
  if (result != TSV_EXCEPTION) {
    rooted[1] = result;
    if (is_function(value) && !is_proxy(value) && !as_function(value)->class)
      put_inspect_function(line, as_function(value), false);
    else
      put_inspect_object(line, value, 5, 3, 80, false);
    if (pending_exception == TSV_HOLE) {
      tsllvm_rt_heap_pop_roots(&roots);
      return true;
    }
    take_pending_exception();
    line->len = 0;
  }

  if (rooted[1] != TSV_UNDEFINED && rooted[1] != TSV_EXCEPTION) {
    tsstr *stack = to_string(rooted[1]);
    if (stack && stack->len) {
      put_str(line, stack);
      tsllvm_rt_heap_pop_roots(&roots);
      return true;
    }
    if (!stack)
      take_pending_exception();
  }

  rooted[1] = read_fatal_property(value, key_message());
  rooted[2] = read_fatal_property(value, key_name());
  if (rooted[1] != TSV_EXCEPTION && rooted[1] != TSV_UNDEFINED &&
      rooted[2] != TSV_EXCEPTION && rooted[2] != TSV_UNDEFINED) {
    tsstr *name = to_string(rooted[2]);
    if (name)
      put_str(line, name);
    else
      take_pending_exception();
    put_cstr(line, ": ");
    tsstr *message = to_string(rooted[1]);
    if (message)
      put_str(line, message);
    else
      take_pending_exception();
  } else {
    tsstr *display = to_string(value);
    if (display)
      put_str(line, display);
    else
      put_cstr(line, "<toString() threw exception>");
  }
  tsllvm_rt_heap_pop_roots(&roots);
  return false;
}

static RT_NORETURN RT_COLD void
report_with_excerpt(tsv value, const char *excerpt, size_t length) {
  if (is_error(value))
    report_exception_value(value);
  if (length)
    tsllvm_rt_console_write(STDERR_FILENO, excerpt, length);
  CONSOLE_LINE(line);
  bool printed_stack = false;
  if (RT_LINKED(TSLLVM_LINK_OBJECTS) && is_object(value)) {
    printed_stack = inspect_fatal_object(&line, value);
  } else {
    // Node's fatal conversion of a Symbol leaves the message empty.
    if (!is_symbol(value))
      put_str(&line, to_string(value));
  }
  if (!printed_stack)
    put_cstr(&line, "\n(Use `node --trace-uncaught ...` to show where the "
                    "exception was thrown)");
  put_cstr(&line, "\n\nNode.js v26.13.1");
  emit_line(&line, STDERR_FILENO, 0);
  dispose_line(&line);
  _Exit(1);
}

RT_NORETURN RT_COLD void tsllvm_rt_report_exception(void) {
  tspending_exception exception = take_pending_exception();
  if (exception.site) {
    uint32_t length =
        tsllvm_source_read_u32(exception.site + TSLLVM_THROW_EXCERPT_LENGTH);
    report_with_excerpt(exception.value,
                        (const char *)exception.site + TSLLVM_THROW_EXCERPT,
                        length);
  }
  report_exception_value(exception.value);
}

RT_NORETURN RT_COLD void tsllvm_rt_report_esm_exception(void) {
  tsv value = tsllvm_rt_take_exception();
  // During ESM startup Node rethrows a rejected module evaluation from
  // run_main. These coordinates refer to the pinned Node release's loader.
  static const char excerpt[] = "\nnode:internal/modules/run_main:111\n"
                                "    triggerUncaughtException(\n"
                                "    ^\n";
  report_with_excerpt(value, excerpt, sizeof(excerpt) - 1);
}

static RT_NORETURN RT_COLD void report_microtask_exception(void) {
  tsv value = tsllvm_rt_take_exception();
  static const char excerpt[] = "\n<anonymous_script>:0\n\n";
  report_with_excerpt(value, excerpt, sizeof(excerpt) - 1);
}
