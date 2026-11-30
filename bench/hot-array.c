#include <stdint.h>
#include <stdio.h>

int main(void) {
  uint32_t values[1024], checksum = 0;
  for (uint32_t i = 0; i < 1024; ++i)
    values[i] = i;
  for (uint32_t i = 0; i < 500000; ++i) {
    uint32_t slot = (i * 17) & 1023;
    uint32_t next = (values[slot] * 17 + i) & 65535;
    values[slot] = next;
    checksum ^= next;
  }
  printf("%u\n", (unsigned)checksum);
}
