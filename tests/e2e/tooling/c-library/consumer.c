#include "libnumbers.h"
#include <stdio.h>

int main(void) {
  printf("%.1f\n", tsllvm_c_add(2.5));
  tsllvm_c_reset(-9);
  printf("%.1f\n", tsllvm_c_add(0.5));
  return 0;
}
