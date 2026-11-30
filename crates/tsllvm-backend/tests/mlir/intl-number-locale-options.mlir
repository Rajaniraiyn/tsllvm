// RUN: %tsllvm build %e2e/intl/with-provider/number-format-locale-options.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/number-format-locale-options.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.resolve_locale {{.*}}, "number"
// DYN: dyn.intl.number_at_locale {{.*}}skeleton = "currency/EUR
// DYN: dyn.intl.number_at_locale {{.*}}skeleton = "percent scale/100
// DYN: dyn.intl.number_en_us {{.*}}sign-never
// NATIVE: llvm.mlir.addressof @tsllvm_icu_number_at_locale
// NATIVE: llvm.call @tsllvm_rt_intl_number_at_locale
