// RUN: %tsllvm build %e2e/numbers/math_fast_calls.js --emit=dyn -o - | FileCheck %s --check-prefix=DIRECT --implicit-check-not=dyn.intrinsic.pristine --implicit-check-not=dyn.realm.get
// RUN: %tsllvm build %e2e/numbers/math_fast_calls.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=FOLD
// RUN: %tsllvm build %e2e/numbers/math_watchpoints.js --emit=dyn -o - | FileCheck %s --check-prefix=GUARD
// RUN: %tsllvm build %e2e/numbers/math_random.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=RANDOM
// RUN: %tsllvm build %e2e/numbers/numeric_globals.js --emit=dyn -o - | FileCheck %s --check-prefix=NUMBER

// DIRECT-LABEL: func.func @tsjs_main
// DIRECT: dyn.intrinsic.call
// DIRECT: dyn.print

// FOLD-DAG: llvm.mlir.global private constant @{{.*}}("0.8414709848078965 2.718281828459045 0.4054651081081644 -0\0A\00")
// FOLD-DAG: llvm.mlir.global private constant @{{.*}}("4 -5\0A\00")
// FOLD-LABEL: llvm.func @tsjs_numeric_
// FOLD: llvm.call @tsllvm_rt_unary_plus
// FOLD: llvm.call_intrinsic "llvm.fabs"
// FOLD: llvm.call_intrinsic "llvm.floor"
// FOLD: llvm.call_intrinsic "llvm.ceil"
// FOLD: llvm.call_intrinsic "llvm.trunc"
// FOLD: llvm.call_intrinsic "llvm.sqrt"
// FOLD: llvm.call @tsllvm_rt_math_sin

// GUARD-LABEL: func.func @tsjs_watched_
// GUARD: dyn.intrinsic.pristine [[SIN:[0-9]+]]
// GUARD: dyn.realm.get "Math", 0
// GUARD: dyn.object.get
// GUARD: dyn.intrinsic.call [[SIN]]
// GUARD: dyn.invoke {{.*}} "Math.sin"

// RANDOM-LABEL: llvm.func @tsjs_main
// RANDOM: llvm.call @tsllvm_rt_math_random

// NUMBER-LABEL: func.func @tsjs_main
// NUMBER: dyn.realm.get "parseInt", 0
// NUMBER: dyn.realm.get "Number", 0
// NUMBER: dyn.realm.get "parseFloat", 0
// NUMBER: dyn.realm.get "Number", 0
// NUMBER: dyn.realm.get "isFinite", 0
// NUMBER: dyn.realm.get "isNaN", 0
// RUN: %tsllvm build %e2e/numbers/math_native_entries.mjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ABI
// ABI-DAG: llvm.call @tsllvm_rt_builtin_console
// ABI-DAG: llvm.call_intrinsic "llvm.fabs"
// ABI-DAG: llvm.call @tsllvm_rt_math_pow
// ABI-DAG: llvm.call @tsllvm_rt_math_max

// RUN: %tsllvm build %e2e/numbers/coercion.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=COERCE
// COERCE-DAG: llvm.call @tsllvm_rt_unary_plus({{.*}}) : (i64) -> i64
// COERCE-DAG: llvm.call @tsllvm_rt_take_exception() : () -> i64
