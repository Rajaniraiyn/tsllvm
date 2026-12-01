// RUN: %tsllvm build %e2e/intl/with-provider/release-package.js --emit mlir-llvm -o - | FileCheck %s
// RUN: %tsllvm build %e2e/intl/with-provider/release-package-date.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=DATE

// CHECK-DAG: llvm.mlir.addressof @tsllvm_icu_number_en_us :
// CHECK-DAG: llvm.mlir.addressof @tsllvm_icu_date_prime_default_zone :
// CHECK-DAG: llvm.mlir.addressof @tsllvm_icu_date_with_options :
// CHECK-DAG: llvm.mlir.addressof @tsllvm_icu_display_name_en_us :
// CHECK-DAG: llvm.mlir.addressof @tsllvm_icu_collator_at_locale :
// DATE-DAG: llvm.call @tsllvm_rt_binary_sub
// DATE-DAG: llvm.mlir.addressof @tsllvm_icu_date_with_skeleton_en_us :
