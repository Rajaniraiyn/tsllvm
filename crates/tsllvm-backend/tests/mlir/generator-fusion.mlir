// RUN: %tsllvm build %e2e/iterators/generator-fusion.js --emit=mlir-llvm -o - | FileCheck %s
// CHECK-LABEL: llvm.func @tsjs_sum_
// CHECK: llvm.call @tsllvm_rt_generator_fold_guard
// CHECK: llvm.cond_br {{.*}}, ^[[FAST:bb[0-9]+]], ^[[GENERIC:bb[0-9]+]]
// CHECK: ^[[FAST]]:
// CHECK-NOT: llvm.call @tsllvm_rt_frame_create
// CHECK-NOT: llvm.call @tsllvm_rt_invoke
// CHECK: llvm.br ^[[TEST:bb[0-9]+]]({{.*}} : f64, f64)
// CHECK: ^[[TEST]](%{{[0-9]+}}: f64 loc({{[^)]*}}), %{{[0-9]+}}: f64 loc({{[^)]*}}))
// CHECK: llvm.fcmp "olt"
// CHECK: llvm.fadd
// CHECK: llvm.fadd
// CHECK: llvm.br ^[[TEST]]
// CHECK: ^[[GENERIC]]:
// CHECK: llvm.call @tsllvm_rt_invoke
// CHECK: llvm.call @tsllvm_rt_iterator_open
