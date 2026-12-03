// Common frame ABI for compiled generators and async continuations.
enum { RESUME_NEXT, RESUME_RETURN, RESUME_THROW };
enum { FRAME_RUNNING = -1, FRAME_COMPLETED = -2 };

typedef struct tsresume_frame tsresume_frame;
typedef tsv (*tsresume)(tsresume_frame *, uint64_t, uint64_t, tsv);

struct tsresume_frame {
  tsrealm *realm;
  int64_t state;
  bool forwarded_result;
  const uint8_t *edges;
  tsresume resume;
};

// Claim the current suspension before entering user code. An entry that
// returns without publishing another suspension has completed.
RT_INLINE bool frame_resume(tsresume_frame *frame, uint64_t kind, tsv input,
                            tsv *result) {
  int64_t state = frame->state;
  if (state < 0)
    abort();
  frame->state = FRAME_RUNNING;
  tsrealm *saved = enter_realm(frame->realm);
  *result = frame->resume(frame, state, kind, input);
  leave_realm(saved);
  if (frame->state != FRAME_RUNNING)
    return false;
  frame->state = FRAME_COMPLETED;
  return true;
}

static size_t frame_slot_bytes(uint64_t slots, size_t owner_size) {
  if (slots > (SIZE_MAX - owner_size) / sizeof(uint64_t))
    fatal("too many continuation slots");
  return slots * sizeof(uint64_t);
}

static void frame_init(tsresume_frame *frame, tsresume resume,
                       const uint8_t *edges, size_t bytes) {
  *frame = (tsresume_frame){
      .realm = capture_realm(), .edges = edges, .resume = resume};
  memset(frame + 1, 0, bytes);
}

uint64_t tsllvm_rt_frame_load(tsresume_frame *frame, uint64_t slot) {
  return ((uint64_t *)(frame + 1))[slot];
}

void tsllvm_rt_frame_store(tsresume_frame *frame, uint64_t slot,
                           uint64_t value) {
  ((uint64_t *)(frame + 1))[slot] = value;
}

tsv tsllvm_rt_frame_suspend(tsresume_frame *frame, uint64_t state, tsv value,
                            uint64_t forwarded_result) {
  frame->state = state;
  frame->forwarded_result = forwarded_result;
  return value;
}
