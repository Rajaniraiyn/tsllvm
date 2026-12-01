// RUN: %tsllvm build %e2e/intl/with-provider/computed-locale-keys.js --emit dyn -o - | FileCheck %s --check-prefix=DYN --implicit-check-not='dyn.string "toLocaleString"'
// RUN: %tsllvm build %e2e/intl/with-provider/computed-locale-keys.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=NATIVE

// DYN-DAG: dyn.binary add
// DYN-DAG: dyn.string "toLocale"
// DYN-DAG: dyn.string "Compare"
// NATIVE-DAG: call void @tsllvm_rt_intl_install_number_locale_provider(
// NATIVE-DAG: call void @tsllvm_rt_intl_install_collator_locale_provider(
// NATIVE-DAG: call void @tsllvm_rt_intl_install_case_locale_provider(
