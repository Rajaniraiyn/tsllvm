// RUN: %tsllvm build %e2e/intl/with-provider/plural-en-us.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/plural-en-us.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.plural_en_us
// NATIVE: llvm.mlir.addressof @tsllvm_icu_plural_en_us
// NATIVE: llvm.call @tsllvm_rt_intl_plural_en_us
