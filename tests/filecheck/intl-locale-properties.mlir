// RUN: %tsllvm build %e2e/intl/with-provider/locale-properties.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/locale-properties.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.locale_property {{.*}}, 0
// DYN: dyn.intl.locale_property {{.*}}, 5
// DYN: dyn.intl.locale_property {{.*}}, 9
// NATIVE: llvm.mlir.addressof @tsllvm_icu_locale_property
// NATIVE: llvm.call @tsllvm_rt_intl_locale_property
