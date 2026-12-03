// RUN: %tsllvm build %e2e/intl/with-provider/date-format-styles-en-us.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/date-format-styles-en-us.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN-NOT: dyn.intl.date_prepare
// DYN: dyn.intl.date_en_us {{.*}} {styles = 1 : i32, utc}
// DYN: dyn.intl.date_prepare
// DYN: dyn.intl.date_en_us {{.*}} {styles = 2 : i32}
// DYN: dyn.intl.date_en_us {{.*}} {styles = 36 : i32, utc}
// NATIVE: llvm.mlir.addressof @tsllvm_icu_date_with_styles_en_us
// NATIVE: llvm.call @tsllvm_rt_intl_date_with_styles_en_us
