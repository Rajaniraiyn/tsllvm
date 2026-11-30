// RUN: %tsllvm emit-mlir %e2e/binary/typed-array-counted-loops.js | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/binary/typed-array-counted-loops.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=RAW
// RUN: tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; %tsllvm build %e2e/binary/typed-array-counted-loops.js --pipeline='builtin.module(tsllvm-lower-to-llvm{force-intrinsic-miss=true})' -o "$tmp/loops" && "$tmp/loops" > "$tmp/native" && node %e2e/binary/typed-array-counted-loops.js > "$tmp/oracle" && cmp "$tmp/oracle" "$tmp/native"
// DYN-DAG: dyn.binary.f64_span {{.*}}, 4
// DYN-DAG: dyn.binary.f64_load
// DYN-DAG: dyn.binary.f64_store
// DYN-DAG: dyn.object.get
// DYN-DAG: dyn.object.set
// RAW-DAG: llvm.call @tsllvm_rt_f64_span
// RAW-DAG: llvm.load {{.*}} : !llvm.ptr -> f64
// RAW-DAG: llvm.store {{.*}} : f64, !llvm.ptr
// RAW-DAG: llvm.call @tsllvm_rt_object_get
// RAW-DAG: llvm.call @tsllvm_rt_object_set
