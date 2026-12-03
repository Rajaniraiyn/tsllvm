// RUN: %tsllvm build %e2e/intl/with-provider/number-rounding-priority.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/number-rounding-priority.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.number_en_us {{.*}}skeleton = ".##/@#r rounding-mode-half-up"
// DYN: dyn.intl.number_en_us {{.*}}skeleton = ".##/@#s rounding-mode-half-up"
// DYN: dyn.intl.number_en_us {{.*}}skeleton = "precision-increment/0.05 rounding-mode-half-up"
// DYN: dyn.intl.number_at_locale {{.*}}skeleton = "currency/EUR precision-increment/0.25 rounding-mode-half-up"
// DYN: dyn.intl.plural_en_us {{.*}}skeleton = ".##/@s rounding-mode-half-up"
// DYN: dyn.intl.plural_en_us {{.*}}skeleton = ".##/@r rounding-mode-half-up"
// DYN: dyn.intl.plural_en_us {{.*}}skeleton = "precision-increment/2 rounding-mode-half-up"
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_number_with_skeleton_en_us
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_number_at_locale
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_plural_en_us
