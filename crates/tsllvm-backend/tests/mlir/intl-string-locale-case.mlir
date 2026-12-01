// RUN: %tsllvm build %e2e/intl/with-provider/string-locale-case.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/string-locale-case.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=NATIVE

// DYN-DAG: dyn.string "toLocaleUpperCase"
// NATIVE: call void @tsllvm_rt_intl_install_case_locale_provider(
// NATIVE-SAME: @tsllvm_icu_locale_canonicalize
// NATIVE-SAME: @tsllvm_icu_locale_case
