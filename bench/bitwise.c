#include <inttypes.h>
#include <stdio.h>

int main(void) {
  uint32_t state = 123456789;
  uint32_t checksum = 0;
  for (int i = 0; i < 1000000; i++) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    checksum += state;
  }
  int64_t signed_checksum = checksum;
  if (signed_checksum > INT32_MAX)
    signed_checksum -= INT64_C(1) << 32;
  printf("%" PRId64 "\n", signed_checksum);
  return 0;
}
