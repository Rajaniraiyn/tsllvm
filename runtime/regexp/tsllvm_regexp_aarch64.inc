// AAPCS64. X19 holds the state. Save LR before helper calls and leave SP
// 16-byte aligned. The generated code uses no platform register.
static void rx_emit_word(rx_emitter *out, uint32_t word) {
  rx_put(out, word, 4);
}

static void rx_prologue(rx_emitter *out) {
  rx_emit_word(out, 0xd503245f); // bti c
  rx_emit_word(out, 0xa9bf7bf3); // stp x19, x30, [sp, #-16]!
  rx_emit_word(out, 0xaa0003f3); // mov x19, x0
  uint32_t bytes = (uint32_t)((out->slots + 1) & ~(size_t)1) * 8;
  rx_emit_word(out, 0xd10003ff | (bytes << 10)); // sub sp, sp, #bytes
}

static void rx_return(rx_emitter *out) {
  uint32_t bytes = (uint32_t)((out->slots + 1) & ~(size_t)1) * 8;
  rx_emit_word(out, 0x910003ff | (bytes << 10)); // add sp, sp, #bytes
  rx_emit_word(out, 0xa8c17bf3);                 // ldp x19, x30, [sp], #16
  rx_emit_word(out, 0xd65f03c0);                 // ret
}

static void rx_constant(rx_emitter *out, unsigned reg, uint64_t value) {
  rx_emit_word(out, 0xd2800000 | ((uint32_t)(value & 0xffff) << 5) | reg);
  for (unsigned part = 1; part < 4; ++part) {
    uint32_t halfword = (uint32_t)(value >> (part * 16)) & 0xffff;
    rx_emit_word(out, 0xf2800000 | (part << 21) | (halfword << 5) | reg);
  }
}

static void rx_load(rx_emitter *out, unsigned reg, size_t slot) {
  rx_emit_word(out,
               0xf94003e0 | ((uint32_t)slot << 10) |
                   reg); // ldr xn, [sp, #slot*8]
}

static void rx_store(rx_emitter *out, size_t slot) {
  rx_emit_word(out,
               0xf90003e0 | ((uint32_t)slot << 10)); // str x0, [sp, #slot*8]
}

static void rx_call(rx_emitter *out, uintptr_t helper) {
  rx_emit_word(out, 0xaa1303e0); // mov x0, x19
  rx_constant(out, 16, helper);
  rx_emit_word(out, 0xd63f0200); // blr x16
}

static void rx_compare(rx_emitter *out) { rx_emit_word(out, 0xeb01001f); }
static void rx_add(rx_emitter *out) { rx_emit_word(out, 0x8b010000); }
static void rx_or(rx_emitter *out) { rx_emit_word(out, 0xaa010000); }

static uint32_t rx_condition_code(rx_condition cond) {
  static const uint8_t codes[] = {0, 1, 3, 2, 8}; // eq, ne, lo, hs, hi
  return codes[cond];
}

static void rx_set_result(rx_emitter *out, rx_condition cond) {
  rx_emit_word(out,
               0x9a9f07e0 |
                   ((rx_condition_code(cond) ^ 1) << 12)); // cset x0, cond
}

static size_t rx_jump(rx_emitter *out) {
  size_t at = out->pc;
  rx_emit_word(out, 0x14000000);
  return at;
}

static size_t rx_branch(rx_emitter *out, rx_condition cond) {
  // Use the unconditional branch's larger range for CFG targets.
  rx_emit_word(out, 0x54000040 | (rx_condition_code(cond) ^ 1)); // b.inv .+8
  return rx_jump(out);
}

static void rx_fix_jump(rx_emitter *out, size_t at, size_t target) {
  if (!out->failed)
    rx_rewrite32(out, at,
                 0x14000000 | ((uint32_t)((target - at) >> 2) & 0x3ffffff));
}
