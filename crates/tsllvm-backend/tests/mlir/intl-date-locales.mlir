// RUN: %tsllvm build %e2e/intl/with-provider/date-time-format-locales.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/date-time-format-locales.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.resolve_locale {{.*}}, "date"
// DYN: dyn.intl.date_at_locale
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_resolve_date_locale
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_resolve_locale
// NATIVE: llvm.mlir.addressof @tsllvm_icu_date_at_locale
// NATIVE: llvm.call @tsllvm_rt_intl_date_at_locale
