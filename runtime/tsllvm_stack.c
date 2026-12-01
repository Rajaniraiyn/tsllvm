typedef struct tsstack_frame {
  const struct tsstack_frame *caller;
  const uint8_t *site;
} tsstack_frame;

_Static_assert(sizeof(tsstack_frame) == 2 * sizeof(void *),
               "logical frame allocation must match StackEnterLowering");

static _Thread_local const tsstack_frame *stack_top;

void tsllvm_rt_stack_enter(tsstack_frame *frame, const uint8_t *site) {
  *frame = (tsstack_frame){stack_top, site};
  stack_top = frame;
}

void tsllvm_rt_stack_leave(const tsstack_frame *frame) {
  assert(stack_top == frame);
  stack_top = frame->caller;
}

const uint8_t *tsllvm_rt_stack_site_at(uint64_t depth) {
  const tsstack_frame *frame = stack_top;
  for (; frame && depth; --depth)
    frame = frame->caller;
  return frame ? frame->site : NULL;
}

// Stack-site rows contain little-endian u32 name length, line and column,
// followed by the WTF-8 function name and NUL-terminated display path.
static uint32_t stack_row_field(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}

tsv tsllvm_rt_stack_format_frame(const uint8_t *site) {
  uint32_t name_len = stack_row_field(site);
  const char *name = (const char *)site + 12;
  const char *file = name + name_len;
  size_t file_len = strlen(file);
  char coordinates[24];
  size_t coordinates_len = (size_t)snprintf(
      coordinates, sizeof(coordinates), ":%" PRIu32 ":%" PRIu32,
      stack_row_field(site + 4), stack_row_field(site + 8));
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
