// RUN: %tsllvm build %e2e/intl/with-provider/number-parts.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/number-parts.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.number_en_us {{.*}} {parts}
// DYN: dyn.intl.number_en_us {{.*}}skeleton = "unit/percent .### rounding-mode-half-up", parts
// DYN: dyn.intl.number_at_locale {{.*}}skeleton = "currency/EUR precision-currency-standard rounding-mode-half-up"}
// DYN: dyn.intl.number_at_locale {{.*}}skeleton = "currency/EUR precision-currency-standard rounding-mode-half-up", parts
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_number_parts_en_us
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_number_parts_at_locale
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_number_at_locale
