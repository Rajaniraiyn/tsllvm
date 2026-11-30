// RUN: %tsllvm build %e2e/intl/with-provider/list-format-options-en-us.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/list-format-options-en-us.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.list_options
// DYN: dyn.intl.list_en_us
// NATIVE: llvm.call @tsllvm_rt_intl_list_options
// NATIVE: llvm.mlir.addressof @tsllvm_icu_list_en_us
// NATIVE: llvm.call @tsllvm_rt_intl_list_en_us
