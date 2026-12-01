// RUN: %tsllvm build %e2e/intl/string-locale-compare-errors.js --emit llvm-ir -O0 -o - | FileCheck %s --implicit-check-not=@tsllvm_rt_intl_install_collator_locale_provider

// CHECK: define {{.*}} @tsjs_main(
