// RUN: %tsllvm build %e2e/intl/with-provider/relative-object.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/relative-object.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.relative_value
// DYN: dyn.construct
// DYN: dyn.object.get
// DYN-NOT: dyn.intl.relative_at_locale
// NATIVE: llvm.mlir.addressof @tsllvm_icu_resolve_relative_locale
// NATIVE: llvm.mlir.addressof @tsllvm_icu_relative_numbering_system
// NATIVE: llvm.call @tsllvm_rt_intl_relative_value
