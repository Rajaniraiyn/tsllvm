// RUN: %tsllvm build %e2e/intl/with-provider/date-dynamic-options.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/date-dynamic-options.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: %[[LOCALE:[0-9a-z]+]], %[[FIELDS:[0-9a-z]+]], %[[ZONE:[0-9a-z]+]], %[[FLAGS:[0-9a-z]+]] = dyn.intl.date_configure
// DYN: dyn.intl.date_configured %[[LOCALE]], %[[FIELDS]], %[[ZONE]], %[[FLAGS]],
// DYN: dyn.intl.date_method_options {{.*}}, 1
// DYN: dyn.intl.date_method_options {{.*}}, 2
// DYN: dyn.intl.date_method_options {{.*}}, 0
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_configure_date_locale
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_date_with_options
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_date_configure
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_date_configured
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_date_method_options
