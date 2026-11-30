// RUN: %tsllvm build %e2e/intl/with-provider/private-number-format-options.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/private-number-format-options.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN-DAG: dyn.intl.number_en_us {{.*}}skeleton = "currency/EUR precision-currency-standard rounding-mode-half-up sign-accounting"
// DYN-DAG: dyn.intl.number_en_us {{.*}}skeleton = "percent scale/100 .00 rounding-mode-half-up"
// NATIVE: llvm.mlir.addressof @tsllvm_icu_number_with_skeleton_en_us
// NATIVE: llvm.call @tsllvm_rt_intl_number_with_skeleton_en_us
