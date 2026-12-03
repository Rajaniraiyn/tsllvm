// RUN: %tsllvm build %e2e/intl/with-provider/segmenter-objects.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/segmenter-objects.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN-DAG: dyn.intl.segmenter_value
// DYN-DAG: dyn.construct
// DYN-DAG: dyn.invoke {{.*}} "segmenter.segment"
// DYN-DAG: dyn.invoke {{.*}} "next.call"
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_segment_iterator_open
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_segment_iterator_next
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_segment_iterator_close
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_segmenter_value
