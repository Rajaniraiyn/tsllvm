// RUN: %tsllvm emit-mlir %e2e/async-order.js | tsllvm-opt --tsllvm-split-suspensions | FileCheck %s --check-prefix=SPLIT
// RUN: %tsllvm build %e2e/async-order.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ABI
// RUN: %tsllvm build %e2e/async-generators.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=GEN
// RUN: %tsllvm build %e2e/async-import/main.mjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=IMPORT
// RUN: %tsllvm build %e2e/generators.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=SYNC
// RUN: %tsllvm build %e2e/core_constructor_watchpoints.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=SYNC
// SPLIT-DAG: dyn.async.frame
// SPLIT-DAG: dyn.async.run
// SPLIT-DAG: dyn.await.prepare
// SPLIT-DAG: dyn.async.park
// SPLIT-DAG: dyn.frame.save
// SPLIT-DAG: dyn.frame.restore
// SPLIT-DAG: func.func private @{{.*}}.resume(
// ABI-DAG: llvm.call @tsllvm_rt_async_install
// ABI-DAG: llvm.call @tsllvm_rt_async_frame
// ABI-DAG: llvm.call @tsllvm_rt_async_park
// ABI-DAG: llvm.call @tsllvm_rt_async_drain
// GEN-DAG: llvm.call @tsllvm_rt_async_generator_create
// GEN-DAG: llvm.call @tsllvm_rt_async_generator_frame_ref
// GEN-DAG: llvm.call @tsllvm_rt_async_iterator_open
// GEN-DAG: llvm.call @tsllvm_rt_async_iterator_next
// GEN-DAG: llvm.call @tsllvm_rt_async_delegate
// GEN-DAG: llvm.call @tsllvm_rt_async_iterator_close
// IMPORT-DAG: llvm.mlir.addressof @mod1.load
// IMPORT-DAG: llvm.mlir.addressof @mod1.namespace.get
// IMPORT-DAG: llvm.call @tsllvm_rt_import_module
// SYNC-NOT: tsllvm_rt_async_drain
// SYNC-NOT: microtasks
// SYNC: define{{.*}} @main(
// SYNC-NOT: tsllvm_rt_async_drain
// SYNC-NOT: microtasks

// RUN: %tsllvm build %e2e/async-private-entry.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=PRIVATE
// RUN: %tsllvm build %e2e/async-private-await.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=GUARD
// PRIVATE-NOT: tsllvm_rt_async_install
// PRIVATE-NOT: tsllvm_rt_async_park
// PRIVATE: define{{.*}} @main(
// PRIVATE-NOT: tsllvm_rt_async_install
// PRIVATE-NOT: tsllvm_rt_async_park
// GUARD-DAG: llvm.call @tsllvm_rt_await_pristine
// GUARD-DAG: llvm.call @tsllvm_rt_await_prepare
// GUARD-DAG: llvm.call @tsllvm_rt_async_park
