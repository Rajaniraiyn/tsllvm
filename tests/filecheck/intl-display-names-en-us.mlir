// RUN: %tsllvm build %e2e/intl/with-provider/display-names-en-us.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/display-names-en-us.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.display_options
// DYN: dyn.intl.display_name_en_us
// NATIVE: llvm.call @tsllvm_rt_intl_display_options
// NATIVE: llvm.mlir.addressof @tsllvm_icu_display_name_en_us
// NATIVE: llvm.call @tsllvm_rt_intl_display_name_en_us
