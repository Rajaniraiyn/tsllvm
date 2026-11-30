#include <stdio.h>

int main(void) {
  struct {
    double value;
  } record = {0};
  for (int i = 0; i < 1000000; i++)
    record.value += i * 0.5;
  printf("%.0f\n", record.value);
  return 0;
}
