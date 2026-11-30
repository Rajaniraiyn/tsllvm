// RUN: %tsllvm build %e2e/intl/unreachable-provider.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/unreachable-provider.js -O0 --emit llvm-ir -o - | FileCheck %s --check-prefix=NATIVE
// RUN: %tsllvm build %e2e/intl/unreachable-provider.js -O2 --emit llvm-ir -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.number_en_us
// NATIVE-NOT: tsllvm_icu_
// NATIVE: hello without locale data
// NATIVE-NOT: tsllvm_icu_
