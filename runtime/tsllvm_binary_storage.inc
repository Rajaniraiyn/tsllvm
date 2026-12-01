// Included by tsllvm_binary.c. Copying a constant width allows an unaligned
// native access without requiring a typed object or an aligned address.
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define NATIVE_LITTLE_ENDIAN true
#else
#define NATIVE_LITTLE_ENDIAN false
#endif

static uint64_t binary_load(const uint8_t *address, unsigned size,
                            bool little) {
  bool swap = little != NATIVE_LITTLE_ENDIAN;
  switch (size) {
  case 1:
    return *address;
  case 2: {
    uint16_t bits;
    memcpy(&bits, address, sizeof bits);
    return swap ? __builtin_bswap16(bits) : bits;
  }
  case 4: {
    uint32_t bits;
    memcpy(&bits, address, sizeof bits);
    return swap ? __builtin_bswap32(bits) : bits;
  }
  case 8: {
    uint64_t bits;
    memcpy(&bits, address, sizeof bits);
    return swap ? __builtin_bswap64(bits) : bits;
  }
  default: {
    // Buffer's variable-width integer methods also accept 3, 5 or 6 bytes.
    uint64_t bits = 0;
    for (unsigned i = 0; i < size; i++)
      bits |= (uint64_t)address[little ? i : size - 1 - i] << (8 * i);
    return bits;
  }
  }
}

static void binary_store(uint8_t *address, unsigned size, bool little,
                         uint64_t bits) {
  bool swap = little != NATIVE_LITTLE_ENDIAN;
  switch (size) {
  case 1:
    *address = (uint8_t)bits;
    return;
  case 2: {
    uint16_t value = swap ? __builtin_bswap16((uint16_t)bits) : (uint16_t)bits;
    memcpy(address, &value, sizeof value);
    return;
  }
  case 4: {
    uint32_t value = swap ? __builtin_bswap32((uint32_t)bits) : (uint32_t)bits;
    memcpy(address, &value, sizeof value);
    return;
  }
  case 8:
    if (swap)
      bits = __builtin_bswap64(bits);
    memcpy(address, &bits, sizeof bits);
    return;
  default:
    for (unsigned i = 0; i < size; i++)
      address[little ? i : size - 1 - i] = (uint8_t)(bits >> (8 * i));
    return;
  }
}

static void binary_fill(uint8_t *address, uint64_t count, unsigned size,
                        uint64_t bits) {
  switch (size) {
  case 1:
    memset(address, (uint8_t)bits, count);
    return;
  case 2: {
    uint16_t value = (uint16_t)bits;
    for (uint64_t i = 0; i < count; i++)
      memcpy(address + i * sizeof value, &value, sizeof value);
    return;
  }
  case 4: {
    uint32_t value = (uint32_t)bits;
    for (uint64_t i = 0; i < count; i++)
      memcpy(address + i * sizeof value, &value, sizeof value);
    return;
  }
  case 8:
    for (uint64_t i = 0; i < count; i++)
      memcpy(address + i * sizeof bits, &bits, sizeof bits);
    return;
  default:
    abort();
  }
}
