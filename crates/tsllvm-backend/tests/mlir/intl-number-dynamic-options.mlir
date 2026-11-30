// RUN: %tsllvm build %e2e/intl/with-provider/number-dynamic-options.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/number-dynamic-options.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: %[[LOCALE:[0-9a-z]+]], %[[SKELETON:[0-9a-z]+]], %{{[0-9a-z]+}} = dyn.intl.number_configure {{.*}}service = "Intl.NumberFormat"
// DYN: dyn.intl.number_configured %[[LOCALE]], %[[SKELETON]],
// DYN: dyn.intl.number_configured {{.*}} {parts}
// DYN: dyn.intl.number_configure {{.*}}service = "Number.prototype.toLocaleString"
// DYN: dyn.intl.number_configure {{.*}}service = "BigInt.prototype.toLocaleString"
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_configure_number_locale
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_currency_digits
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_number_configure
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_number_configured
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_number_parts_configured
