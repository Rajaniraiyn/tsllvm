// RUN: %tsllvm build %e2e/intl/with-provider/link-demand.js --emit llvm-ir -O0 -o - | FileCheck %s

// CHECK-DAG: @norm_decompositions = internal
// CHECK-DAG: call void @tsllvm_rt_intl_install_date_locale_provider(
// CHECK-DAG: call void @tsllvm_rt_intl_install_number_locale_provider(
