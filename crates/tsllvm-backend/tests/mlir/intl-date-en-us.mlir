// RUN: %tsllvm build %e2e/intl/with-provider/date-en-us.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/date-en-us.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.date_prepare
// DYN: dyn.intl.date_en_us
// NATIVE: llvm.mlir.addressof @tsllvm_icu_date_prime_default_zone
// NATIVE: llvm.call @tsllvm_rt_intl_date_prepare
// NATIVE: llvm.mlir.addressof @tsllvm_icu_date_en_us
// NATIVE: llvm.call @tsllvm_rt_intl_date_en_us

// RUN: %tsllvm build %e2e/intl/with-provider/combined-en-us.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=COMBINED
// COMBINED: llvm.call @tsllvm_rt_intl_number_en_us
// COMBINED: llvm.call @tsllvm_rt_intl_date_en_us
// COMBINED: llvm.call @tsllvm_rt_intl_relative_en_us
