// RUN: %tsllvm build %e2e/intl/with-provider/locale-options.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/locale-options.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.locale_configure
// DYN: %[[LOCALE:.*]] = dyn.intl.locale_configure
// DYN: dyn.intl.locale_property %[[LOCALE]], 9
// DYN: dyn.intl.locale_property {{.*}}, 0
// DYN: %[[MAX:.*]] = dyn.intl.locale_configure
// DYN: dyn.intl.locale_transform %[[MAX]], 1
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_locale_builder_open
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_locale_builder_set
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_locale_builder_close
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_locale_configure
