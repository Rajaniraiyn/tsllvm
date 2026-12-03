// RUN: %tsllvm build %e2e/intl/with-provider/canonical-locale-value.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/canonical-locale-value.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.canonicalizer_value
// DYN: dyn.intl.canonicalizer_value
// NATIVE: llvm.mlir.addressof @tsllvm_icu_locale_canonicalize
// NATIVE: llvm.call @tsllvm_rt_intl_canonicalizer_value
