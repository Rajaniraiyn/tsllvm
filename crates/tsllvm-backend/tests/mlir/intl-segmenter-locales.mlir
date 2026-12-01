// RUN: %tsllvm build %e2e/intl/with-provider/segmenter-locales.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/segmenter-locales.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: %[[LOCALE:[0-9a-z]+]], %[[MODE:[0-9a-z]+]] = dyn.intl.segment_configure
// DYN: dyn.intl.to_string
// DYN: dyn.intl.segment_containing %[[LOCALE]], %[[MODE]],
// DYN: dyn.intl.supported_locales {{.*}}, "segmenter"
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_resolve_segmenter_locale
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_segment_configure
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_segment_containing
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_segment_containing
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_segmenter_supports_locale
