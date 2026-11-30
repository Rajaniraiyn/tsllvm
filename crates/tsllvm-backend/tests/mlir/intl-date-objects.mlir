// RUN: %tsllvm build %e2e/intl/with-provider/date-objects.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/date-objects.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.date_value
// DYN: dyn.construct
// DYN: dyn.object.get
// DYN: dyn.invoke {{.*}}"saved"
// NATIVE: llvm.mlir.addressof @tsllvm_icu_date_describe
// NATIVE: llvm.call @tsllvm_rt_intl_date_value
