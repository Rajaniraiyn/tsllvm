// RUN: %tsllvm build %e2e/intl/with-provider/locale-info.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/locale-info.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: %[[LOCALE:.*]] = dyn.intl.locale_configure
// DYN: func.call @tsjs_argument_{{[0-9]+}}()
// DYN: dyn.intl.locale_info %[[LOCALE]] {week}
// DYN: dyn.intl.locale_info {{.*}}
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_locale_week
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_locale_week_info
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_locale_text_direction
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_locale_text_info
