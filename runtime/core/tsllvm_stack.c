enum { STACK_FUNCTION, STACK_RECEIVER, STACK_VALUES };

typedef struct tsstack_frame {
  const struct tsstack_frame *TSLLVM_NULLABLE caller;
  const uint8_t *TSLLVM_NULLABLE site;
  tsv values[STACK_VALUES];
  tsheap_roots roots;
} tsstack_frame;

_Static_assert(sizeof(tsstack_frame) <= TSLLVM_STACK_FRAME_WORDS * sizeof(tsv),
               "logical frame size exceeds its compiler allocation");
_Static_assert(_Alignof(tsstack_frame) <= 8,
               "logical frame alignment exceeds its compiler allocation");

static _Thread_local const tsstack_frame *TSLLVM_NULLABLE stack_top;
typedef struct tspromise tspromise;

static tspromise *TSLLVM_NULLABLE active_async_stack_result(void);
static const uint8_t *TSLLVM_NULLABLE
next_async_stack_site(tspromise * TSLLVM_NULLABLE * TSLLVM_NONNULL result,
                      uint32_t *TSLLVM_NULLABLE index);

void tsllvm_rt_stack_enter_with_receiver(tsstack_frame *TSLLVM_NONNULL frame,
                                         const uint8_t *TSLLVM_NULLABLE site,
                                         tsv identity, tsv receiver) {
  frame->caller = stack_top;
  frame->site = site;
  frame->values[STACK_FUNCTION] =
      is_function(identity) ? identity : TSV_UNDEFINED;
  frame->values[STACK_RECEIVER] = receiver;
  if (frame->values[STACK_FUNCTION] != TSV_UNDEFINED ||
      frame->values[STACK_RECEIVER] != TSV_UNDEFINED)
    tsllvm_rt_heap_push_roots(&frame->roots, frame->values, STACK_VALUES,
                              HEAP_ROOT_BOXED);
  stack_top = frame;
}

void tsllvm_rt_stack_enter(tsstack_frame *TSLLVM_NONNULL frame,
                           const uint8_t *TSLLVM_NULLABLE site, tsv identity) {
  tsllvm_rt_stack_enter_with_receiver(frame, site, identity, TSV_UNDEFINED);
}

void tsllvm_rt_stack_leave(tsstack_frame *TSLLVM_NONNULL frame) {
  assert(stack_top == frame);
  stack_top = frame->caller;
  if (frame->values[STACK_FUNCTION] != TSV_UNDEFINED ||
      frame->values[STACK_RECEIVER] != TSV_UNDEFINED)
    tsllvm_rt_heap_pop_roots(&frame->roots);
}

const uint8_t *TSLLVM_NULLABLE tsllvm_rt_stack_site_at(uint64_t depth) {
  const tsstack_frame *frame = stack_top;
  for (; frame && depth; --depth)
    frame = frame->caller;
  return frame ? frame->site : NULL;
}

static bool stack_site_has_flag(const uint8_t *TSLLVM_NONNULL site,
                                uint32_t flag) {
  return (tsllvm_source_read_u32(site + TSLLVM_STACK_FLAGS) & flag) != 0;
}

static tsv format_promise_frame(const uint8_t *TSLLVM_NONNULL site,
                                uint32_t index, uint64_t bare) {
  uint32_t name_len = tsllvm_source_read_u32(site + TSLLVM_STACK_NAME_LENGTH);
  const char *name = (const char *)site + TSLLVM_STACK_NAME;
  char text[64];
  int length =
      snprintf(text, sizeof text, "%sasync Promise.%.*s (index %" PRIu32 ")",
               bare ? "" : "    at ", (int)name_len, name, index);
  return from_str(str_from_ascii(text, (size_t)length));
}

static const char *TSLLVM_NONNULL
stack_site_file(const uint8_t *TSLLVM_NONNULL site) {
  return (const char *)site + TSLLVM_STACK_NAME +
         tsllvm_source_read_u32(site + TSLLVM_STACK_NAME_LENGTH);
}

static tsv stack_site_name(const uint8_t *TSLLVM_NONNULL site) {
  uint32_t name_len = tsllvm_source_read_u32(site + TSLLVM_STACK_NAME_LENGTH);
  return name_len ? from_str(str_from_wtf8(site + TSLLVM_STACK_NAME, name_len))
                  : TSV_NULL;
}

static tsv stack_format_source_frame(const uint8_t *TSLLVM_NONNULL site,
                                     tsv name, tsv type, tsv method, bool bare);

tsv tsllvm_rt_stack_format_frame(const uint8_t *TSLLVM_NULLABLE active_site,
                                 uint64_t bare) {
  if (!active_site)
    return TSV_UNDEFINED;
  const uint8_t *site = active_site;
  return stack_format_source_frame(site, stack_site_name(site), TSV_NULL,
                                   TSV_NULL, bare != 0);
}
