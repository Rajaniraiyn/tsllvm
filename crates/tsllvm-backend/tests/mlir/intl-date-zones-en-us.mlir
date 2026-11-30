// RUN: %tsllvm build %e2e/intl/with-provider/date-format-zones-en-us.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/date-format-zones-en-us.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN-NOT: dyn.intl.date_prepare
// DYN: dyn.intl.date_zone
// DYN: dyn.intl.date_en_us {{.*}} zone {{.*}} {styles = 8 : i32}
// NATIVE: llvm.mlir.addressof @tsllvm_icu_resolve_date_zone
// NATIVE: llvm.call @tsllvm_rt_intl_date_zone
// NATIVE: llvm.call @tsllvm_rt_intl_date_with_styles_en_us
