// SysV x86-64. RBX owns the incoming state across helper calls. Slots
// start at RSP and the stack remains 16-byte aligned at every call.
static void rx_byte(rx_emitter *out, uint8_t value) { rx_put(out, value, 1); }
static void rx_emit_word(rx_emitter *out, uint32_t value) {
  rx_put(out, value, 4);
}

static void rx_prologue(rx_emitter *out) {
  rx_emit_word(out, 0xfa1e0ff3); // endbr64
  rx_byte(out, 0x53);            // push rbx
  rx_put(out, 0xfb8948, 3);      // mov rbx, rdi
  rx_put(out, 0xec8148, 3);      // sub rsp, imm32
  rx_emit_word(out, (uint32_t)((out->slots + 1) & ~(size_t)1) * 8);
}

static void rx_return(rx_emitter *out) {
  rx_put(out, 0xc48148, 3); // add rsp, imm32
  rx_emit_word(out, (uint32_t)((out->slots + 1) & ~(size_t)1) * 8);
  rx_put(out, 0xc35b, 2); // pop rbx; ret
}

static unsigned rx_register(unsigned reg) {
  static const uint8_t registers[] = {0, 6, 2, 1}; // rax, rsi, rdx, rcx
  return registers[reg];
}

static void rx_constant(rx_emitter *out, unsigned reg, uint64_t value) {
  rx_byte(out, 0x48);
  rx_byte(out, (uint8_t)(0xb8 + rx_register(reg))); // movabs reg, imm64
  rx_emit_word(out, (uint32_t)value);
  rx_emit_word(out, (uint32_t)(value >> 32));
}

static void rx_load(rx_emitter *out, unsigned reg, size_t slot) {
  rx_put(out, 0x8b48, 2); // mov reg, [rsp+offset]
  rx_byte(out, (uint8_t)(0x84 | (rx_register(reg) << 3)));
  rx_byte(out, 0x24);
  rx_emit_word(out, (uint32_t)slot * 8);
}

static void rx_store(rx_emitter *out, size_t slot) {
  rx_emit_word(out, 0x24848948); // mov [rsp+offset], rax
  rx_emit_word(out, (uint32_t)slot * 8);
}

static void rx_call(rx_emitter *out, uintptr_t helper) {
  rx_put(out, 0xdf8948, 3); // mov rdi, rbx
  rx_constant(out, RX_RESULT, helper);
  rx_put(out, 0xd0ff, 2); // call rax
}

static void rx_compare(rx_emitter *out) { rx_put(out, 0xf03948, 3); }
static void rx_add(rx_emitter *out) { rx_put(out, 0xf00148, 3); }
static void rx_or(rx_emitter *out) { rx_put(out, 0xf00948, 3); }

static uint8_t rx_condition_code(rx_condition cond) {
  static const uint8_t codes[] = {4, 5, 2, 3, 7}; // e, ne, b, ae, a
  return codes[cond];
}

static void rx_set_result(rx_emitter *out, rx_condition cond) {
  rx_byte(out, 0x0f);
  rx_byte(out, (uint8_t)(0x90 | rx_condition_code(cond))); // setcc al
  rx_byte(out, 0xc0);
  rx_put(out, 0xc0b60f, 3); // movzx eax, al
}

static size_t rx_displacement(rx_emitter *out) {
  size_t at = out->pc;
  rx_emit_word(out, 0);
  return at;
}

static size_t rx_jump(rx_emitter *out) {
  rx_byte(out, 0xe9);
  return rx_displacement(out);
}

static size_t rx_branch(rx_emitter *out, rx_condition cond) {
  rx_byte(out, 0x0f);
  rx_byte(out, (uint8_t)(0x80 | rx_condition_code(cond)));
  return rx_displacement(out);
}

static void rx_fix_jump(rx_emitter *out, size_t at, size_t target) {
  if (!out->failed)
    rx_rewrite32(out, at, (uint32_t)(target - (at + 4)));
}
