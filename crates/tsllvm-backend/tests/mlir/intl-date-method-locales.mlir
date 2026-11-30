// RUN: %tsllvm build %e2e/intl/with-provider/date-locale-methods.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/date-locale-methods.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.date_method_at_locale {{.*}}, 0
// DYN: dyn.intl.date_method_at_locale {{.*}}, 1
// DYN: dyn.intl.date_method_at_locale {{.*}}, 2
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_resolve_date_locale
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_date_method_at_locale
// NATIVE: llvm.call @tsllvm_rt_intl_date_method_at_locale
