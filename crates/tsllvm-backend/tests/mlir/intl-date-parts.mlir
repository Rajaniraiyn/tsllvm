// RUN: %tsllvm build %e2e/intl/with-provider/date-parts.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/date-parts.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: %[[LOCALE:[0-9a-z]+]], %[[FIELDS:[0-9a-z]+]], %[[ZONE:[0-9a-z]+]], %[[FLAGS:[0-9a-z]+]] = dyn.intl.date_configure
// DYN: dyn.intl.date_configured %[[LOCALE]], %[[FIELDS]], %[[ZONE]], %[[FLAGS]], {{.*}} {parts}
// NATIVE: llvm.mlir.addressof @tsllvm_icu_date_parts
// NATIVE: llvm.call @tsllvm_rt_intl_date_parts_configured
