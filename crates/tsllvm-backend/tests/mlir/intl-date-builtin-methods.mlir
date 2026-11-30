// RUN: %tsllvm build %e2e/intl/with-provider/date-builtin-methods.js --emit llvm -O0 -o - | FileCheck %s --check-prefix=NATIVE
// RUN: %tsllvm build %e2e/date/date_local.js --emit llvm -O0 -o - | FileCheck %s --check-prefix=PLAIN

// NATIVE: call void @tsllvm_rt_intl_install_date_locale_provider(
// NATIVE-SAME: @tsllvm_icu_configure_date_locale
// NATIVE-SAME: @tsllvm_icu_date_with_options
// PLAIN: define {{.*}} @main(
// PLAIN-NOT: @tsllvm_icu_configure_date_locale
// PLAIN-NOT: @tsllvm_rt_intl_install_date_locale_provider
