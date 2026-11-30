// RUN: %tsllvm build %e2e/intl/with-provider/date-method-options.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/date-method-options.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.date_en_us {{.*}} {skeleton = "yMdhms", utc, dateReceiver}
// DYN: dyn.intl.date_en_us {{.*}} zone {{.*}} {skeleton = "HHmmssSSSO", dateReceiver}
// DYN: dyn.intl.date_en_us {{.*}} {styles = 1 : i32, utc, dateReceiver}
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_date_method_with_skeleton_en_us
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_date_method_with_styles_en_us
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_resolve_date_zone
