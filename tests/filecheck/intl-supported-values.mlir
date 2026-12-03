// RUN: %tsllvm build %e2e/intl/supported-values.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/supported-values.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=NATIVE --implicit-check-not=@tsllvm_icu_

// DYN-DAG: dyn.intl.supported_values_value
// DYN-DAG: dyn.intl.supported_values %
// NATIVE-DAG: call {{.*}} @tsllvm_rt_intl_supported_values_value(
// NATIVE-DAG: call {{.*}} @tsllvm_rt_intl_supported_values(
