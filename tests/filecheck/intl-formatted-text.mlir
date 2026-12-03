// RUN: %tsllvm build %e2e/intl/with-provider/formatted-text.js --emit mlir-llvm -o - | FileCheck %s

// CHECK-DAG: llvm.mlir.addressof @tsllvm_icu_list_at_locale
// CHECK-DAG: llvm.mlir.addressof @tsllvm_icu_relative_at_locale
// CHECK-DAG: llvm.mlir.addressof @tsllvm_icu_date_range
