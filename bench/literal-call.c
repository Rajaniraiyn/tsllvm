#include <inttypes.h>
#include <stdio.h>

static uint32_t step(uint32_t value, uint32_t index) {
  return value * UINT32_C(1664525) + index;
}

int main(void) {
  uint32_t state = 123456789;
  for (uint32_t i = 0; i < 1000000; i++)
    state = step(state, i);
  printf("%" PRIu32 "\n", state);
  return 0;
}
