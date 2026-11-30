#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(void) {
  const unsigned char threshold[] = {0xe9, 'b', 0xe9, 'b', 0xe9, 'b'};
  unsigned checksum = 0;
  for (uint32_t i = 0; i < 100000; ++i) {
    unsigned char word[sizeof threshold];
    for (unsigned bit = 0; bit < sizeof word; ++bit)
      word[bit] = ((i >> bit) & 1) == 0 ? 0xe9 : 'b';
    if (memcmp(word, threshold, sizeof word) < 0)
      ++checksum;
  }
  printf("%u\n", checksum);
}
