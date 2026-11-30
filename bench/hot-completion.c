#include <stdint.h>
#include <stdio.h>

static int32_t checked_step(int32_t value, int32_t delta) {
  if (delta < 0)
    return delta;
  return (value * 17 + delta) & 65535;
}

int main(void) {
  int32_t value = 1, checksum = 0;
  for (int32_t i = 0; i < 500000; ++i) {
    int32_t completion = checked_step(value, i);
    value = completion < 0 ? -completion : completion;
    checksum ^= value;
  }
  printf("%d\n", (int)checksum);
}
