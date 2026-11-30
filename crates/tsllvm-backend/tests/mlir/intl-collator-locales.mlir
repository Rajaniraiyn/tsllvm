// RUN: %tsllvm build %e2e/intl/with-provider/collator-locales.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/collator-locales.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.resolve_locale {{.*}}, "collator"
// DYN: dyn.intl.collator_at_locale
// NATIVE: llvm.mlir.addressof @tsllvm_icu_resolve_collator_locale
// NATIVE: llvm.call @tsllvm_rt_intl_resolve_locale
// NATIVE: llvm.mlir.addressof @tsllvm_icu_collator_at_locale
// NATIVE: llvm.call @tsllvm_rt_intl_collator_at_locale
