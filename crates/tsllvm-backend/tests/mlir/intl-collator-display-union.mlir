// RUN: %tsllvm build %e2e/intl/with-provider/collator-display-union.js --emit mlir-llvm -o - | FileCheck %s

// CHECK-DAG: llvm.mlir.addressof @tsllvm_icu_resolve_collator_locale
// CHECK-DAG: llvm.mlir.addressof @tsllvm_icu_collator_at_locale
// CHECK-DAG: llvm.mlir.addressof @tsllvm_icu_resolve_display_locale
// CHECK-DAG: llvm.mlir.addressof @tsllvm_icu_display_name
