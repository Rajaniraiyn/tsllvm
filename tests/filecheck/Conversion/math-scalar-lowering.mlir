// RUN: %tsllvm build %e2e/numbers/math_scalar_lowering.js --emit=mlir-llvm -o - | FileCheck %s
// RUN: tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; node %e2e/numbers/math_scalar_lowering.js > "$tmp/oracle" && for encoding in nanbox jsc; do %tsllvm build %e2e/numbers/math_scalar_lowering.js -C "value-encoding=$encoding" --pipeline='builtin.module(canonicalize,tsllvm-split-suspensions,mem2reg,canonicalize,cse,tsllvm-lower-to-llvm{force-intrinsic-miss=true})' -o "$tmp/miss" && "$tmp/miss" > "$tmp/native" && cmp "$tmp/oracle" "$tmp/native" || exit 1; done

// CHECK-DAG: llvm.call_intrinsic "llvm.maximum"
// CHECK-DAG: llvm.call_intrinsic "llvm.minimum"
// CHECK-DAG: llvm.call_intrinsic "llvm.floor"
// CHECK-DAG: llvm.fcmp "oge"
// CHECK-DAG: llvm.call_intrinsic "llvm.copysign"
// CHECK-DAG: llvm.fcmp "ueq"
// CHECK-DAG: llvm.fptrunc {{.*}} : f64 to f32
// CHECK-DAG: llvm.fpext {{.*}} : f32 to f64
// CHECK-DAG: llvm.call_intrinsic "llvm.ctlz"
// CHECK-DAG: llvm.mul {{.*}} : i32
// CHECK-DAG: llvm.call_intrinsic "llvm.fptosi.sat"
// CHECK-DAG: llvm.call @tsllvm_rt_number_to_int32
