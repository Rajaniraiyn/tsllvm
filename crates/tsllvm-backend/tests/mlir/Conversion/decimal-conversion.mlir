// RUN: %tsllvm build %e2e/numbers/decimal-conversion.js --emit=llvm-ir -O0 -o - | FileCheck %s

// CHECK: call {{.*}}@tsllvm_decimal_from_chars(
