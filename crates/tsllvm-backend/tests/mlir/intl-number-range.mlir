// RUN: %tsllvm build %e2e/intl/with-provider/number-range.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/number-range.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: %[[LOCALE:[0-9a-z]+]], %[[SKELETON:[0-9a-z]+]], %[[PUBLIC:[0-9a-z]+]] = dyn.intl.number_configure {{.*}}retain_public_locale
// DYN: dyn.intl.number_range %[[LOCALE]], %[[PUBLIC]], %[[SKELETON]],
// DYN: dyn.intl.number_range {{.*}} {parts}
// NATIVE: llvm.mlir.addressof @tsllvm_icu_number_range
// NATIVE: llvm.call @tsllvm_rt_intl_number_range
