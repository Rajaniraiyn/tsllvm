// RUN: %tsllvm build %e2e/intl/with-provider/locale-values.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/locale-objects.js --emit dyn -o - | FileCheck %s --check-prefix=OBJ
// RUN: %tsllvm build %e2e/intl/with-provider/locale-values.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE
// RUN: %tsllvm build %e2e/intl/with-provider/locale-objects.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=ABI

// DYN-DAG: dyn.intl.locale_values {{.*}}, 0
// DYN-DAG: dyn.intl.locale_values {{.*}}, 1
// DYN-DAG: dyn.intl.locale_values {{.*}}, 2
// DYN-DAG: dyn.intl.locale_values {{.*}}, 3
// DYN-DAG: dyn.intl.locale_values {{.*}}, 4
// OBJ-DAG: dyn.intl.locale_value
// OBJ-DAG: dyn.construct
// OBJ-DAG: dyn.invoke {{.*}} "locale.getCalendars"
// OBJ-DAG: dyn.intl.canonicalize_locales
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_locale_values
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_locale_values
// ABI-DAG: llvm.mlir.addressof @tsllvm_icu_locale_values
// ABI-DAG: llvm.call @tsllvm_rt_intl_locale_value
