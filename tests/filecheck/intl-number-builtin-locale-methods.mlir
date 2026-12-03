// RUN: %tsllvm build %e2e/intl/with-provider/number-builtin-locale-methods.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/number-builtin-locale-methods.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=NATIVE

// DYN-DAG: dyn.string "toLocaleString"
// DYN-DAG: dyn.array.invoke {{.*}} "value.toLocaleString"
// NATIVE: call void @tsllvm_rt_intl_install_number_locale_provider(
// NATIVE-SAME: @tsllvm_icu_configure_number_locale
// NATIVE-SAME: @tsllvm_icu_number_at_locale
