// RUN: %tsllvm build %e2e/intl/with-provider/number-format-digits-en-us.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/number-format-digits-en-us.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN-DAG: dyn.intl.number_en_us {{.*}}skeleton = ".### rounding-mode-half-up integer-width/*000000 group-off"
// DYN-DAG: dyn.intl.number_en_us {{.*}}skeleton = ".# rounding-mode-half-up scientific"
// DYN-DAG: dyn.intl.number_en_us {{.*}}skeleton = "currency/USD precision-currency-standard rounding-mode-half-up sign-accounting-negative"
// NATIVE: llvm.mlir.addressof @tsllvm_icu_number_with_skeleton_en_us
// NATIVE: llvm.call @tsllvm_rt_intl_number_with_skeleton_en_us
