// RUN: %tsllvm build %e2e/intl/with-provider/string-locale-compare.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/string-locale-compare.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.to_string
// DYN: dyn.intl.resolve_locale {{.*}}, "collator"
// DYN: dyn.intl.collator_at_locale
// DYN: dyn.intl.collator_en_us {{.*}}collation = "emoji"
// NATIVE: llvm.call @tsllvm_rt_intl_to_string
// NATIVE: llvm.call @tsllvm_rt_intl_resolve_locale
// NATIVE: llvm.call @tsllvm_rt_intl_collator_at_locale
