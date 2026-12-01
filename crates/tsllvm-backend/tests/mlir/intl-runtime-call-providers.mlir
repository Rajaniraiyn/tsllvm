// RUN: %tsllvm build %e2e/intl/with-provider/runtime-call-providers.js --emit mlir-llvm -o - | FileCheck %s

// CHECK: %[[CANON:[0-9]+]] = llvm.mlir.addressof @tsllvm_icu_locale_canonicalize
// CHECK: llvm.call @tsllvm_rt_intl_canonicalize_locales(%[[CANON]],
// CHECK: llvm.call @tsllvm_rt_intl_number_value(
// CHECK-DAG: %[[SEG_CANON:[0-9]+]] = llvm.mlir.addressof @tsllvm_icu_locale_canonicalize
// CHECK-DAG: %[[RESOLVE:[0-9]+]] = llvm.mlir.addressof @tsllvm_icu_resolve_segmenter_locale
// CHECK-DAG: %[[CONTAINS:[0-9]+]] = llvm.mlir.addressof @tsllvm_icu_segment_containing
// CHECK-DAG: %[[SUPPORTS:[0-9]+]] = llvm.mlir.addressof @tsllvm_icu_segmenter_supports_locale
// CHECK-DAG: %[[OPEN:[0-9]+]] = llvm.mlir.addressof @tsllvm_icu_segment_iterator_open
// CHECK-DAG: %[[NEXT:[0-9]+]] = llvm.mlir.addressof @tsllvm_icu_segment_iterator_next
// CHECK-DAG: %[[CLOSE:[0-9]+]] = llvm.mlir.addressof @tsllvm_icu_segment_iterator_close
// CHECK: llvm.call @tsllvm_rt_intl_segmenter_value(%[[SEG_CANON]], %[[RESOLVE]], %[[CONTAINS]], %[[SUPPORTS]], %[[OPEN]], %[[NEXT]], %[[CLOSE]])
