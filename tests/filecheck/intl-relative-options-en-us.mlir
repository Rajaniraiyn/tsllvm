// RUN: %tsllvm build %e2e/intl/with-provider/relative-time-options-en-us.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/relative-time-options-en-us.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.relative_en_us {{.*}} {options = 4 : i32}
// DYN: dyn.intl.relative_en_us {{.*}} {options = 5 : i32}
// DYN: dyn.intl.relative_en_us {{.*}} {options = 6 : i32}
// NATIVE: llvm.mlir.addressof @tsllvm_icu_relative_en_us
// NATIVE: llvm.call @tsllvm_rt_intl_relative_en_us
