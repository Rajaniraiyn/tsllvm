typedef struct tsstack_frame {
  const struct tsstack_frame *TSLLVM_NULLABLE caller;
  const uint8_t *TSLLVM_NULLABLE site;
  tsv identity;
  tsheap_roots identity_root;
} tsstack_frame;

_Static_assert(sizeof(tsstack_frame) <= TSLLVM_STACK_FRAME_WORDS * sizeof(tsv),
               "logical frame size exceeds its compiler allocation");
_Static_assert(_Alignof(tsstack_frame) <= 8,
               "logical frame alignment exceeds its compiler allocation");

static _Thread_local const tsstack_frame *TSLLVM_NULLABLE stack_top;

void tsllvm_rt_stack_enter(tsstack_frame *TSLLVM_NONNULL frame,
                           const uint8_t *TSLLVM_NULLABLE site, tsv identity) {
  frame->caller = stack_top;
  frame->site = site;
  frame->identity = is_function(identity) ? identity : TSV_UNDEFINED;
  if (frame->identity != TSV_UNDEFINED)
    tsllvm_rt_heap_push_roots(&frame->identity_root, &frame->identity, 1,
                              HEAP_ROOT_BOXED);
  stack_top = frame;
}

void tsllvm_rt_stack_leave(tsstack_frame *TSLLVM_NONNULL frame) {
  assert(stack_top == frame);
  stack_top = frame->caller;
  if (frame->identity != TSV_UNDEFINED)
    tsllvm_rt_heap_pop_roots(&frame->identity_root);
}

const uint8_t *TSLLVM_NULLABLE tsllvm_rt_stack_site_at(uint64_t depth) {
  const tsstack_frame *frame = stack_top;
  for (; frame && depth; --depth)
    frame = frame->caller;
  return frame ? frame->site : NULL;
}

tsv tsllvm_rt_stack_format_frame(const uint8_t *TSLLVM_NULLABLE active_site) {
  if (!active_site)
    return TSV_UNDEFINED;
  const uint8_t *site = active_site;
  uint32_t name_len = tsllvm_source_read_u32(site + TSLLVM_STACK_NAME_LENGTH);
  const char *name = (const char *)site + TSLLVM_STACK_NAME;
  const char *file = name + name_len;
  size_t file_len = strlen(file);
  char coordinates[24];
  size_t coordinates_len = (size_t)snprintf(
      coordinates, sizeof(coordinates), ":%" PRIu32 ":%" PRIu32,
      tsllvm_source_read_u32(site + TSLLVM_STACK_LINE),
      tsllvm_source_read_u32(site + TSLLVM_STACK_COLUMN));
  static const char prefix[] = "    at ";
  size_t prefix_len = sizeof(prefix) - 1;
  size_t len = prefix_len + name_len + file_len + coordinates_len;
  if (name_len)
    len += 3;
  char *text = xrealloc(NULL, len);
  memcpy(text, prefix, prefix_len);
  char *out = text + prefix_len;
  if (name_len) {
    memcpy(out, name, name_len);
    out += name_len;
    *out++ = ' ';
    *out++ = '(';
  }
  memcpy(out, file, file_len);
  out += file_len;
  memcpy(out, coordinates, coordinates_len);
  if (name_len)
    out[coordinates_len] = ')';
  tsv result = from_str(str_from_wtf8((const uint8_t *)text, len));
  free(text);
  return result;
}
