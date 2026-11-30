// RUN: %tsllvm build %e2e/intl/with-provider/plural-locales.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/plural-locales.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: %[[LOCALE:[0-9a-z]+]], %[[SKELETON:[0-9a-z]+]], %[[ORDINAL:[0-9a-z]+]] = dyn.intl.plural_configure
// DYN: dyn.intl.plural_at_locale %[[LOCALE]], %[[SKELETON]], %[[ORDINAL]],
// DYN: dyn.intl.supported_locales {{.*}}, "plural"
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_resolve_plural_locale
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_plural_supports_locale
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_plural_configure
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_plural_at_locale
