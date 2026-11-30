#include <stdint.h>
#include <stdio.h>

static uint32_t accumulate(uint32_t *seed, uint32_t delta) {
  *seed = (*seed * 17 + delta) & 65535;
  return *seed;
}

int main(void) {
  uint32_t left = 1, right = 3, checksum = 0;
  for (uint32_t i = 0; i < 500000; ++i)
    checksum ^= accumulate(&left, i) + accumulate(&right, i);
  printf("%u\n", (unsigned)checksum);
}
