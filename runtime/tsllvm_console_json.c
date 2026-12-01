// The runtime uses the original JSON intrinsic even if JS replaces
// JSON.stringify.
static tsv console_cycle_message;

static tsv json_error_first_line(tsv reason) {
  tsv message = tsllvm_rt_object_get(reason, from_str(key_message()), NULL);
  if (message == TSV_EXCEPTION)
    return message;
  tsstr *text = to_string(message);
  if (!text)
    return TSV_EXCEPTION;
  uint32_t end = 0;
  while (end < text->len && text->units[end] != '\n')
    ++end;
  return end == text->len ? from_str(text)
                          : from_str(str_copy_units(text->units, end));
}

static bool console_check_cycle_message(void) {
  if (console_cycle_message && truthy(console_cycle_message))
    return true;

  tsv cycle = object_new(object_prototype, TSV_HEAP_OBJECT);
  define(as_object(cycle), ascii("a"), cycle, DATA_PROPERTY);
  tsv outcome =
      json_stringify(TSV_UNDEFINED, TSV_UNDEFINED, &cycle, 1, TSV_UNDEFINED);
  if (outcome == TSV_EXCEPTION) {
    tsv message = json_error_first_line(tsllvm_rt_take_exception());
    if (message == TSV_EXCEPTION)
      return false;
    console_cycle_message = message;
  }
  return true;
}

static void put_formatted_json(console_line *line, tsv value) {
  tsv text =
      json_stringify(TSV_UNDEFINED, TSV_UNDEFINED, &value, 1, TSV_UNDEFINED);
  if (text != TSV_EXCEPTION) {
    put_str(line, is_str(text) ? as_str(text) : s_undefined());
    return;
  }

  const uint8_t *site = exception_site();
  tsv reason = tsllvm_rt_take_exception();
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, &reason, 1, HEAP_ROOT_BOXED);
  if (console_check_cycle_message()) {
    tsv name = tsllvm_rt_object_get(reason, from_str(key_name()), NULL);
    if (is_str(name) && str_eq(as_str(name), ascii("TypeError"))) {
      tsv message = json_error_first_line(reason);
      if (is_str(message) && is_str(console_cycle_message) &&
          str_eq(as_str(message), as_str(console_cycle_message))) {
        put_cstr(line, "[Circular]");
        tsllvm_rt_heap_pop_roots(&roots);
        return;
      }
    }
    if (pending_exception == TSV_HOLE) {
      tsllvm_rt_raise(reason);
      pending_throw_site = site;
    }
  }
  tsllvm_rt_heap_pop_roots(&roots);
}
