// RUN: %tsllvm emit-mlir %e2e/async/async-order.js | tsllvm-opt --tsllvm-split-suspensions | FileCheck %s --check-prefix=SPLIT
// RUN: %tsllvm build %e2e/async/async-order.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ABI
// RUN: %tsllvm build %e2e/async/async-generators.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=GEN
// RUN: %tsllvm build %e2e/async/async-import/main.mjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=IMPORT
// RUN: %tsllvm build %e2e/control/error-stack-async-ancestry.mjs --emit=mlir-llvm -o - | FileCheck %s --check-prefix=STACK
// RUN: %tsllvm build %e2e/control/error-stack-generator-sites.mjs --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=SYNC
// RUN: %tsllvm build %e2e/objects/core_constructor_watchpoints.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=SYNC
// SPLIT-DAG: dyn.async.frame
// SPLIT-DAG: dyn.async.run
// SPLIT-DAG: dyn.await.prepare
// SPLIT-DAG: dyn.async.park
// SPLIT-DAG: dyn.frame.save
// SPLIT-DAG: dyn.frame.restore
// SPLIT-DAG: func.func private @{{.*}}.resume(
// ABI-DAG: llvm.call @tsllvm_rt_async_install({{.*}}) : () -> ()
// ABI-DAG: llvm.call @tsllvm_rt_async_frame
// ABI-DAG: llvm.call @tsllvm_rt_async_park_at({{.*}}) : (!llvm.ptr, i64, i64, !llvm.ptr) -> i64
// ABI-DAG: llvm.call @tsllvm_rt_async_drain({{.*}}) : (i64) -> ()
// STACK: llvm.call @tsllvm_rt_async_park_at({{.*}}) : (!llvm.ptr, i64, i64, !llvm.ptr) -> i64
// GEN-DAG: llvm.call @tsllvm_rt_async_generator_create
// GEN-DAG: llvm.call @tsllvm_rt_async_generator_frame_ref({{.*}}) : (i64) -> !llvm.ptr
// GEN-DAG: llvm.call @tsllvm_rt_async_iterator_open
// GEN-DAG: llvm.call @tsllvm_rt_async_iterator_next
// GEN-DAG: llvm.call @tsllvm_rt_async_iterator_result({{.*}}) : (i64) -> i64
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

// RUN: %tsllvm build %e2e/async/async-private-entry.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=PRIVATE
// RUN: %tsllvm build %e2e/async/async-private-await.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=GUARD
// PRIVATE-NOT: tsllvm_rt_async_install
// PRIVATE-NOT: tsllvm_rt_async_park
// PRIVATE: define{{.*}} @main(
// PRIVATE-NOT: tsllvm_rt_async_install
// PRIVATE-NOT: tsllvm_rt_async_park
// GUARD-DAG: llvm.call @tsllvm_rt_await_pristine
// GUARD-DAG: llvm.call @tsllvm_rt_await_prepare
// GUARD-DAG: llvm.call @tsllvm_rt_async_park_at({{.*}}) : (!llvm.ptr, i64, i64, !llvm.ptr) -> i64

// RUN: %tsllvm emit-mlir %e2e/async/async-block-declaration.js | FileCheck %s --check-prefix=BLOCK-DECL
// BLOCK-DECL-LABEL: func.func @tsjs_main()
// BLOCK-DECL: dyn.closure @tsjs_work_
// BLOCK-DECL: dyn.async.function
// BLOCK-DECL: dyn.invoke {{.*}} "work"
// BLOCK-DECL-LABEL: func.func @tsjs_work_{{[0-9]+}}(
// BLOCK-DECL: dyn.await

// RUN: %tsllvm emit-mlir %e2e/async/async-registry-replacement.js | FileCheck %s --check-prefix=REGISTRY
// REGISTRY-LABEL: func.func @tsjs_main()
// REGISTRY: dyn.async.install
// REGISTRY: dyn.realm.get "Promise", 0
// REGISTRY: dyn.realm.get "AggregateError", 0
// REGISTRY: dyn.realm.get "process", 0
// REGISTRY: dyn.realm.get "setImmediate", 0
// REGISTRY: dyn.async.drain
