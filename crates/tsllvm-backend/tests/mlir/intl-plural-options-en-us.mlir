// RUN: %tsllvm build %e2e/intl/with-provider/plural-options-en-us.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/plural-options-en-us.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN-DAG: dyn.intl.plural_en_us {{.*}}skeleton = ".### rounding-mode-half-up", ordinal
// DYN-DAG: dyn.intl.plural_en_us {{.*}}skeleton = ".00#/w rounding-mode-half-up"
// DYN-DAG: dyn.intl.plural_en_us {{.*}}skeleton = "precision-integer rounding-mode-half-ceiling"
// NATIVE: llvm.mlir.addressof @tsllvm_icu_plural_en_us
// NATIVE: llvm.call @tsllvm_rt_intl_plural_en_us
