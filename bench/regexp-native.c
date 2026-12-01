#include <stdbool.h>
#include <stdio.h>
#include <string.h>

// The anchored token needs one or more a's, with an optional b after each,
// followed by the mandatory final b and optional decimal digits.
static bool token(const char *input) {
  const char *end = input + strlen(input);
  while (end != input && end[-1] >= '0' && end[-1] <= '9')
    --end;
  if (end == input || *--end != 'b' || input == end)
    return false;
  while (input != end) {
    if (*input++ != 'a')
      return false;
    if (input != end && *input == 'b')
      ++input;
  }
  return true;
}

// Return the size of the named capture when the backreference matches.
static size_t fragment_length(const char *input) {
  size_t length = 0;
  while (input[length] >= 'a' && input[length] <= 'z')
    ++length;
  if (!length || input[length] != ':')
    return 0;
  const char *reference = input + length + 1;
  return strlen(reference) == length && !memcmp(input, reference, length)
             ? length
             : 0;
}

int main(void) {
  size_t checksum = 0;
  for (unsigned i = 0; i < 40000; ++i) {
    checksum += token(i % 3 ? "abaabaaab0042" : "abaabaaab?");
    checksum += fragment_length(i % 2 ? "alpha:alpha" : "beta:alpha");
  }
  printf("%zu\n", checksum);
}
