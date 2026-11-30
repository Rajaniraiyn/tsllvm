// RUN: %tsllvm build %e2e/intl/with-provider/canonical-locales.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/canonical-locales.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.canonicalize_locales
// NATIVE: llvm.mlir.addressof @tsllvm_icu_locale_canonicalize
// NATIVE: llvm.call @tsllvm_rt_intl_canonicalize_locales
