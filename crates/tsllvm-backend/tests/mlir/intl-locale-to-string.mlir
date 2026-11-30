// RUN: %tsllvm build %e2e/intl/with-provider/locale-to-string.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/locale-to-string.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.locale_to_string
// NATIVE: llvm.mlir.addressof @tsllvm_icu_locale_canonicalize
// NATIVE: llvm.call @tsllvm_rt_intl_locale_to_string
