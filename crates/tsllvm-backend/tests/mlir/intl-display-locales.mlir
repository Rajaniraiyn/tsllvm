// RUN: %tsllvm build %e2e/intl/with-provider/display-names-locales.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/display-names-objects.js --emit dyn -o - | FileCheck %s --check-prefix=OBJ
// RUN: %tsllvm build %e2e/intl/with-provider/display-names-locales.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE
// RUN: %tsllvm build %e2e/intl/with-provider/display-names-objects.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=ABI

// DYN: %[[LOCALE:[0-9a-z]+]], %[[CONFIG:[0-9a-z]+]] = dyn.intl.display_configure
// DYN: dyn.intl.display_name %[[LOCALE]], %[[CONFIG]],
// DYN: dyn.intl.supported_locales {{.*}}, "display"
// OBJ-DAG: dyn.intl.display_value
// OBJ-DAG: dyn.construct
// OBJ-DAG: dyn.array.invoke {{.*}} "region.of"
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_resolve_display_locale
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_display_supports_locale
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_display_configure
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_display_name
// ABI-DAG: llvm.mlir.addressof @tsllvm_icu_display_resolved_locale
// ABI-DAG: llvm.call @tsllvm_rt_intl_display_value
