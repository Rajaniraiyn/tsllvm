// Included with the FFI memory entries. Foreign memory remains caller-owned.

static tsstr *ffi_decode_utf8(const uint8_t *bytes, size_t length) {
  tsstr *result = str_alloc((uint32_t)length);
  uint32_t written = 0;
  for (size_t i = 0; i < length;) {
    uint8_t lead = bytes[i++];
    if (lead < 0x80) {
      result->units[written++] = lead;
      continue;
    }
    unsigned remaining;
    uint32_t codepoint;
    uint8_t min = 0x80, max = 0xBF;
    if (lead >= 0xC2 && lead <= 0xDF) {
      remaining = 1;
      codepoint = lead & 0x1F;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
      remaining = 2;
      codepoint = lead & 0x0F;
      if (lead == 0xE0)
        min = 0xA0;
      if (lead == 0xED)
        max = 0x9F;
    } else if (lead >= 0xF0 && lead <= 0xF4) {
      remaining = 3;
      codepoint = lead & 0x07;
      if (lead == 0xF0)
        min = 0x90;
      if (lead == 0xF4)
        max = 0x8F;
    } else {
      result->units[written++] = 0xFFFD;
      continue;
    }
    // A malformed sequence consumes only its valid prefix.
    while (remaining && i < length && bytes[i] >= min && bytes[i] <= max) {
      codepoint = (codepoint << 6) | (bytes[i++] & 0x3F);
      min = 0x80;
      max = 0xBF;
      --remaining;
    }
    if (remaining) {
      result->units[written++] = 0xFFFD;
    } else if (codepoint < 0x10000) {
      result->units[written++] = (uint16_t)codepoint;
    } else {
      codepoint -= 0x10000;
      result->units[written++] = (uint16_t)(0xD800 + (codepoint >> 10));
      result->units[written++] = (uint16_t)(0xDC00 + (codepoint & 0x3FF));
    }
  }
  result->len = written;
  return result;
}

FFI_ENTRY(toString) {
  uintptr_t address;
  if (!ffi_labeled_address(tsllvm_rt_arg(args, count, 0), &address,
                           "first argument"))
    return TSV_EXCEPTION;
  if (!address)
    return TSV_NULL;
  size_t length = strlen((const char *)address);
  if (length > 0x1FFFFFE8)
    return ffi_error("Error", "ERR_STRING_TOO_LONG", "String is too long");
  return from_str(ffi_decode_utf8((const uint8_t *)address, length));
}

FFI_ENTRY(toArrayBuffer) {
  uintptr_t address;
  size_t length;
  if (!ffi_labeled_address(tsllvm_rt_arg(args, count, 0), &address,
                           "first argument") ||
      !ffi_size(tsllvm_rt_arg(args, count, 1), &length, "length"))
    return TSV_EXCEPTION;
  if (!address && length)
    return ffi_error("Error", "ERR_FFI_INVALID_POINTER",
                     "Cannot create an ArrayBuffer from a null pointer");
  if (length && length - 1 > UINTPTR_MAX - address)
    return ffi_bad_value(
        "The pointer and length exceed the platform address range");
  tsv copy = tsllvm_rt_arg(args, count, 2);
  if (copy == TSV_FALSE)
    return binary_wrap_buffer(array_buffer_proto, (uint8_t *)address, length,
                              length, false, false, true);
  if (copy != TSV_UNDEFINED && copy != TSV_TRUE)
    return ffi_bad_type("The copy argument must be a boolean");

  uint8_t *bytes = malloc(length ? length : 1);
  if (!bytes)
    return ffi_error("Error", "ERR_MEMORY_ALLOCATION_FAILED",
                     "Failed to allocate memory");
  heap_charge_allocation(length ? length : 1);
  if (length)
    memcpy(bytes, (const void *)address, length);
  return binary_wrap_buffer(array_buffer_proto, bytes, length, length, false,
                            false, false);
}
