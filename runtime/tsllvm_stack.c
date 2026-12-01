typedef struct tsstack_frame {
  const struct tsstack_frame *caller;
  const uint8_t *site;
  tsv identity;
} tsstack_frame;

_Static_assert(offsetof(tsstack_frame, identity) == 2 * sizeof(void *),
               "logical frame field order must match StackEnterLowering");

static _Thread_local const tsstack_frame *stack_top;

void tsllvm_rt_stack_enter(tsstack_frame *frame, const uint8_t *site,
                           tsv identity) {
  *frame = (tsstack_frame){stack_top, site, identity};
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

// Stack-site rows contain a fixed-size header of little-endian u32 fields
// followed by the WTF-8 function name and NUL-terminated display path.
static uint32_t stack_row_field(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}

static tsv stack_format_site(const uint8_t *site, bool bare) {
  uint32_t name_len = stack_row_field(site + TSLLVM_STACK_NAME_LENGTH);
  const char *name = (const char *)site + TSLLVM_STACK_TEXT;
  const char *file = name + name_len;
  size_t file_len = strlen(file);
  uint32_t flags = stack_row_field(site + TSLLVM_STACK_FLAGS);
  const char *async = flags & TSLLVM_STACK_ASYNC ? "async " : "";
  const char *construct = flags & TSLLVM_STACK_CONSTRUCTOR ? "new " : "";
  if (*construct && !name_len) {
    name = "<anonymous>";
    name_len = sizeof "<anonymous>" - 1;
  }
  char coordinates[24];
  size_t coordinates_len = (size_t)snprintf(
      coordinates, sizeof(coordinates), ":%" PRIu32 ":%" PRIu32,
      stack_row_field(site + TSLLVM_STACK_LINE),
      stack_row_field(site + TSLLVM_STACK_COLUMN));
  static const char prefix[] = "    at ";
  size_t prefix_len = bare ? 0 : sizeof(prefix) - 1;
  size_t async_len = strlen(async);
  size_t construct_len = strlen(construct);
  size_t len = prefix_len + async_len + construct_len + name_len + file_len +
               coordinates_len;
  if (name_len)
    len += 3;
  char *text = xrealloc(NULL, len);
  memcpy(text, prefix, prefix_len);
  char *out = text + prefix_len;
  memcpy(out, async, async_len);
  out += async_len;
  memcpy(out, construct, construct_len);
  out += construct_len;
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

tsv tsllvm_rt_stack_format_frame(const uint8_t *site) {
  return stack_format_site(site, false);
}

tsv tsllvm_rt_stack_format_call_site(const uint8_t *site) {
  return stack_format_site(site, true);
}
