// RUN: %tsllvm build %e2e/intl/with-provider/list-object.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/list-object.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.list_value
// DYN: dyn.construct
// DYN: dyn.object.get
// DYN-NOT: dyn.intl.list_at_locale
// NATIVE: llvm.mlir.addressof @tsllvm_icu_resolve_list_locale
// NATIVE: llvm.mlir.addressof @tsllvm_icu_list_parts_at_locale
// NATIVE: llvm.call @tsllvm_rt_intl_list_value
