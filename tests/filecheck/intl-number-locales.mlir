// RUN: %tsllvm build %e2e/intl/with-provider/number-format-locales.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/number-format-locales.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.resolve_locale {{.*}}, "number"
// DYN: dyn.intl.number_at_locale
// NATIVE: llvm.mlir.addressof @tsllvm_icu_resolve_number_locale
// NATIVE: llvm.call @tsllvm_rt_intl_resolve_locale
// NATIVE: llvm.mlir.addressof @tsllvm_icu_number_at_locale
// NATIVE: llvm.call @tsllvm_rt_intl_number_at_locale
