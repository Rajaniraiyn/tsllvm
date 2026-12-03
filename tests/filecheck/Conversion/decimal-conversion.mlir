// RUN: %tsllvm build %e2e/numbers/decimal-conversion.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=PARSER
// RUN: %tsllvm build %e2e/numbers/decimal-coercion.js --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=COERCION --implicit-check-not=tsllvm_decimal_from_chars --implicit-check-not=power_of_five_128
// RUN: %tsllvm build %e2e/console/console_native.js --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=COERCION --implicit-check-not=tsllvm_decimal_from_chars --implicit-check-not=power_of_five_128
// RUN: TSLLVM_TEST_FULL_LTO=1 node scripts/difftest.ts --tsllvm %tsllvm %e2e/numbers/decimal-conversion.js %e2e/numbers/decimal-coercion.js

// PARSER: call {{.*}}@tsllvm_decimal_from_chars(
// COERCION: call {{.*}}@strtod(
