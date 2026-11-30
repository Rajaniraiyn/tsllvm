#include <stdint.h>
#include <stdio.h>

struct counter {
  uint32_t value;
};

static uint32_t step(struct counter *self, uint32_t delta) {
  self->value = (self->value * 17 + delta) & 65535;
  return self->value;
}

int main(void) {
  struct counter counter = {1};
  uint32_t checksum = 0;
  for (uint32_t i = 0; i < 500000; ++i)
    checksum ^= step(&counter, i);
  printf("%u %u\n", (unsigned)checksum, (unsigned)counter.value);
}
