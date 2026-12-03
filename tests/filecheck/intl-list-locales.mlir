// RUN: %tsllvm build %e2e/intl/with-provider/list-locales.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/list-locales.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.list_value
// DYN-LABEL: func.func @tsjs_format_{{[0-9]+}}(
// DYN: %[[LOCALE:.*]] = dyn.intl.list_resolve_locale
// DYN: %[[OPTIONS:.*]] = dyn.intl.list_style
// DYN: dyn.intl.list_at_locale %[[LOCALE]], %[[OPTIONS]],
// DYN-LABEL: func.func @tsjs_parts_{{[0-9]+}}(
// DYN: dyn.intl.list_at_locale {{.*}} {parts}
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_list_style({{.*}}) : (i64) -> i64
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_list_resolve_locale
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_list_at_locale
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_list_parts_at_locale
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_list_supports_locale
