// RUN: %tsllvm build %e2e/intl/with-provider/string-locale-compare-dispatch.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/string-locale-compare-dispatch.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: %[[METHOD:.*]] = dyn.intl.locale_compare_lookup
// DYN: %[[RESULT:[^ ]+]] = dyn.intl.locale_compare_invoke %[[METHOD]],
// DYN-NEXT: dyn.is_exception %[[RESULT]]
// NATIVE: llvm.call @tsllvm_rt_intl_locale_compare_lookup
// NATIVE: llvm.mlir.addressof @tsllvm_icu_collator_at_locale
// NATIVE: llvm.call @tsllvm_rt_intl_locale_compare_invoke
