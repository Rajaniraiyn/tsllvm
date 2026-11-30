// RUN: %tsllvm build %e2e/intl/with-provider/date-range.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/date-range.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: %[[LOCALE:[0-9a-z]+]], %[[FIELDS:[0-9a-z]+]], %[[ZONE:[0-9a-z]+]], %[[FLAGS:[0-9a-z]+]] = dyn.intl.date_configure
// DYN: dyn.intl.date_range %[[LOCALE]], %[[FIELDS]], %[[ZONE]], %[[FLAGS]],
// DYN: dyn.intl.date_range {{.*}} {parts}
// NATIVE: llvm.mlir.addressof @tsllvm_icu_date_range
// NATIVE: llvm.call @tsllvm_rt_intl_date_range
