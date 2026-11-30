// RUN: %tsllvm build %e2e/intl/with-provider/collator-object.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/collator-object.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.collator_value
// DYN: dyn.construct
// DYN: dyn.intl.collator_value
// DYN: dyn.call
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_collator_describe
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_collator_supports_locale
// NATIVE: llvm.call @tsllvm_rt_intl_collator_value
