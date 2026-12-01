// RUN: %tsllvm build %e2e/intl/with-provider/string-builtin-locale-compare.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/string-builtin-locale-compare.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=NATIVE

// DYN-DAG: dyn.string "localeCompare"
// DYN-DAG: dyn.invoke {{.*}} "boxed.localeCompare"
// NATIVE: call void @tsllvm_rt_intl_install_collator_locale_provider(
// NATIVE-SAME: @tsllvm_icu_resolve_collator_options
// NATIVE-SAME: @tsllvm_icu_collator_at_locale
