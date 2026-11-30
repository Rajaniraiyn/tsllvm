// RUN: %tsllvm build %e2e/intl/with-provider/date-format-options-en-us.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/date-format-options-en-us.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN-NOT: dyn.intl.date_prepare
// DYN: dyn.intl.date_en_us {{.*}}skeleton = "yMd"
// DYN: dyn.intl.date_prepare
// DYN: dyn.intl.date_en_us {{.*}}skeleton = "EEEEyMMMMdd"
// DYN: dyn.intl.date_en_us {{.*}}skeleton = "HmmssSSS"{{.*}}
// NATIVE: llvm.mlir.addressof @tsllvm_icu_date_with_skeleton_en_us
// NATIVE: llvm.call @tsllvm_rt_intl_date_with_skeleton_en_us
