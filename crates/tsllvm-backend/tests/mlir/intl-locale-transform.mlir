// RUN: %tsllvm build %e2e/intl/with-provider/locale-transform.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/locale-transform.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: %[[CANON:.*]] = dyn.intl.locale_to_string
// DYN: dyn.intl.locale_transform %[[CANON]], 1
// DYN: %[[MIN:.*]] = dyn.intl.locale_to_string
// DYN: dyn.intl.locale_transform %[[MIN]], 0
// NATIVE: llvm.mlir.addressof @tsllvm_icu_locale_transform
// NATIVE: llvm.call @tsllvm_rt_intl_locale_transform
