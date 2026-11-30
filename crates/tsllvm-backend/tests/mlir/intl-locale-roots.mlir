// RUN: %tsllvm build %e2e/intl/with-provider/locale-list-roots.js --emit llvm-ir -O0 -o - | FileCheck %s

// CHECK-DAG: @primary_intl_canonicalizer_function = internal
// CHECK-DAG: @tsllvm_icu_locale_canonicalize
// CHECK-DAG: define {{.*}} @intl_call_canonicalizer(
