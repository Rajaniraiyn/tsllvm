// RUN: %tsllvm build %e2e/intl/with-provider/number-unit-compact.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/number-unit-compact.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.number_en_us {{.*}}skeleton = "precision-integer/@#r rounding-mode-half-up group-min2 compact-short"
// DYN: dyn.intl.number_at_locale {{.*}}skeleton = ".# rounding-mode-half-up group-min2 compact-long"
// DYN: dyn.intl.number_at_locale {{.*}}skeleton = "unit/megabyte-per-second .# rounding-mode-half-up"
// DYN: dyn.intl.number_en_us {{.*}}skeleton = "unit/percent .### rounding-mode-half-up"
// DYN: dyn.intl.number_en_us {{.*}}skeleton = "unit/percent-per-second .### rounding-mode-half-up unit-width-full-name"
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_number_with_skeleton_en_us
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_number_at_locale
