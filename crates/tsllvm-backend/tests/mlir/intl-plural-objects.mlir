// RUN: %tsllvm build %e2e/intl/with-provider/plural-objects.js --emit dyn -o - | FileCheck %s --check-prefix=OBJECT
// RUN: %tsllvm build %e2e/intl/with-provider/plural-objects.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=VALUE
// RUN: %tsllvm build %e2e/intl/with-provider/plural-range.js --emit dyn -o - | FileCheck %s --check-prefix=RANGE
// RUN: %tsllvm build %e2e/intl/with-provider/plural-range.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// OBJECT: dyn.intl.plural_value
// OBJECT: dyn.construct
// OBJECT: dyn.invoke {{.*}}"rules.selectRange"
// VALUE: llvm.mlir.addressof @tsllvm_icu_plural_categories
// VALUE: llvm.call @tsllvm_rt_intl_plural_value
// RANGE: dyn.intl.plural_configure
// RANGE: dyn.intl.plural_range
// NATIVE: llvm.mlir.addressof @tsllvm_icu_plural_range
// NATIVE: llvm.call @tsllvm_rt_intl_plural_range({{.*}}) : (!llvm.ptr, i64, i64, i64, i64, i64) -> i64
