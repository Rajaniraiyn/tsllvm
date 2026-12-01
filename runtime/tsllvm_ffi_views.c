// Included with the FFI memory entries. Foreign memory remains caller-owned.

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
  return from_str(decode_utf8((const uint8_t *)address, length));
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
