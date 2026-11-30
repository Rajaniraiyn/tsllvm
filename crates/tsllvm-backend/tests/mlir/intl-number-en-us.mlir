// RUN: %tsllvm build %e2e/intl/with-provider/number-format-en-us.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/number-format-en-us.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.number_en_us
// NATIVE: llvm.mlir.addressof @tsllvm_icu_number_en_us
// NATIVE: llvm.call @tsllvm_rt_intl_number_en_us
