// RUN: %tsllvm build %e2e/intl/with-provider/number-supported-locales.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/number-supported-locales.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NUMBER
// RUN: %tsllvm build %e2e/intl/with-provider/date-supported-locales.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=DATE
// RUN: %tsllvm build %e2e/intl/with-provider/collator-supported-locales.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=COLLATOR

// DYN: dyn.intl.number_value
// NUMBER: llvm.mlir.addressof @tsllvm_icu_number_supports_locale
// NUMBER: llvm.call @tsllvm_rt_intl_number_value
// DATE: llvm.mlir.addressof @tsllvm_icu_date_supports_locale
// DATE: llvm.call @tsllvm_rt_intl_date_value
// COLLATOR: llvm.mlir.addressof @tsllvm_icu_collator_supports_locale
// COLLATOR: llvm.call @tsllvm_rt_intl_collator_value
