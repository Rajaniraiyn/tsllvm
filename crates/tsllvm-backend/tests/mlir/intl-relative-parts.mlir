// RUN: %tsllvm build %e2e/intl/with-provider/relative-parts.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/relative-parts.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.relative_en_us {{.*}}, {{.*}} {options = 0 : i32, parts}
// DYN-LABEL: func.func @tsjs_localizedParts_{{[0-9]+}}(
// DYN: %[[LOCALE:.*]], %[[FLAGS:.*]] = dyn.intl.relative_configure
// DYN: dyn.intl.relative_at_locale %[[LOCALE]], %[[FLAGS]], {{.*}} {parts}
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_relative_parts_en_us
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_relative_parts_en_us
// NATIVE-DAG: llvm.mlir.addressof @tsllvm_icu_relative_parts_at_locale
// NATIVE-DAG: llvm.call @tsllvm_rt_intl_relative_parts_at_locale
