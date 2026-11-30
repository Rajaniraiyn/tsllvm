#include <inttypes.h>
#include <stdio.h>

int main(void) {
  uint32_t values[] = {0, 1, 2, 3, 4, 5, 6, 7};
  for (uint32_t i = 0; i < 1000000; i++) {
    uint32_t slot = i & 7;
    values[slot] += values[(slot + 3) & 7] + i;
  }
  for (int i = 0; i < 8; i++) {
    int64_t value = values[i];
    if (value > INT32_MAX)
      value -= INT64_C(1) << 32;
    printf("%" PRId64 "%c", value, i == 7 ? '\n' : ' ');
  }
  return 0;
}
