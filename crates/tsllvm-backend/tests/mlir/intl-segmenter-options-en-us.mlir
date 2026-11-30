// RUN: %tsllvm build %e2e/intl/with-provider/segmenter-options-en-us.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/segmenter-options-en-us.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.segment_options
// DYN: dyn.intl.segment_text
// DYN: dyn.intl.segment_containing_en_us
// NATIVE: llvm.call @tsllvm_rt_intl_segment_options
// NATIVE: llvm.call @tsllvm_rt_intl_segment_text
// NATIVE: llvm.mlir.addressof @tsllvm_icu_segment_containing_en_us
// NATIVE: llvm.call @tsllvm_rt_intl_segment_containing_en_us
