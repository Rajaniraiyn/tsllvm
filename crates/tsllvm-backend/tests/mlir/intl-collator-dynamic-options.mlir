// RUN: %tsllvm build %e2e/intl/with-provider/collator-dynamic-options.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/collator-dynamic-options.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.collator_options
// DYN: dyn.intl.collator_at_locale
// DYN: dyn.intl.to_string
// DYN: dyn.intl.collator_options {{.*}} {locale_compare}
// NATIVE: llvm.mlir.addressof @tsllvm_icu_resolve_collator_options
// NATIVE: llvm.call @tsllvm_rt_intl_collator_options
