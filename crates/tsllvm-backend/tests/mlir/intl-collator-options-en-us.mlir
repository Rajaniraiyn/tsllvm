// RUN: %tsllvm build %e2e/intl/with-provider/collator-options-en-us.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/collator-options-en-us.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.collator_en_us {{.*}} {options = 64 : i32}
// DYN: dyn.intl.collator_en_us {{.*}} {options = 32 : i32}
// DYN: dyn.intl.collator_en_us {{.*}} {options = 256 : i32}
// NATIVE: llvm.mlir.addressof @tsllvm_icu_collator_en_us
// NATIVE: llvm.call @tsllvm_rt_intl_collator_en_us
