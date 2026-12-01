// RUN: %tsllvm build %e2e/intl/with-provider/release-package.js --emit mlir-llvm -o - | FileCheck %s

// CHECK-DAG: @tsllvm_icu_number_en_us
// CHECK-DAG: @tsllvm_icu_date_prime_default_zone
// CHECK-DAG: @tsllvm_icu_display_name
