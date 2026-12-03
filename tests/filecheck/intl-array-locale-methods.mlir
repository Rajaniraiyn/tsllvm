// RUN: %tsllvm build %e2e/intl/with-provider/array-locale-methods.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/array-locale-methods.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=NATIVE

// DYN-DAG: dyn.array.method
// DYN-DAG: dyn.array.invoke {{.*}} "array.toLocaleString"
// NATIVE-DAG: @array_to_locale_string
// NATIVE-DAG: @typed_array_to_locale_string
// NATIVE-DAG: call void @tsllvm_rt_intl_install_number_locale_provider(
