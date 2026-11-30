// RUN: %tsllvm build %e2e/intl/with-provider/relative-locales.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/relative-locales.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.supported_locales {{.*}}, "relative"
// DYN: %[[LOCALE:.*]], %[[FLAGS:.*]] = dyn.intl.relative_configure
// DYN: func.call @tsjs_amount_{{[0-9]+}}()
// DYN: dyn.intl.relative_at_locale %[[LOCALE]], %[[FLAGS]],
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_resolve_relative_locale
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_relative_supports_locale
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_relative_configure
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_relative_at_locale
