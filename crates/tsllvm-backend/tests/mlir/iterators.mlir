// RUN: %tsllvm emit-mlir %e2e/iterators/iterator-protocol.js | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/iterators/iterator-close.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=ABI
// DYN: dyn.iterator.open
// DYN: dyn.iterator.step {{.*}}, 1
// DYN: dyn.iterator.done
// DYN: dyn.iterator.close
// DYN: dyn.iterator.close_abrupt
// DYN: dyn.iterator.step {{.*}}, 0
// DYN: dyn.iterator.collect
// DYN: dyn.invoke_spread
// DYN: dyn.construct_spread
// DYN-DAG: dyn.rest
// DYN-DAG: dyn.super.spread
// ABI-DAG: llvm.call @tsllvm_rt_iterator_open
// ABI-DAG: llvm.call @tsllvm_rt_iterator_step
// ABI-DAG: llvm.call @tsllvm_rt_iterator_close
// ABI-DAG: llvm.call @tsllvm_rt_iterator_close_abrupt
// ABI-DAG: llvm.call @tsllvm_rt_iterator_collect({{.*}}) : (!llvm.ptr) -> i64
// ABI-DAG: llvm.call @tsllvm_rt_array_spread({{.*}}) : (i64, i64, !llvm.ptr, i64) -> i64

// RUN: %tsllvm build %e2e/iterators/iterator-protocol.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=CALL
// CALL-DAG: llvm.call @tsllvm_rt_invoke_spread({{.*}}) : (i64, i64, i64, !llvm.ptr, i64) -> i64

// RUN: %tsllvm build %e2e/iterators/iterator-close.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=RUNTIME
// RUNTIME-LABEL: define {{.*}}@tsllvm_rt_iterator_collect(
// RUNTIME: call {{.*}}@iterator_step(ptr {{.*}}, i1 {{.*}}true)
// RUNTIME-LABEL: define {{.*}}@collection_constructor(
// RUNTIME: call {{.*}}@iterator_step(ptr {{.*}}, i1 {{.*}}true)
// RUNTIME-LABEL: define {{.*}}@promise_combine(
// RUNTIME: call {{.*}}@iterator_step(ptr {{.*}}, i1 {{.*}}true)
// RUNTIME-LABEL: define {{.*}}@aggregate_error_call(
// RUNTIME-NOT: {{^}}}
// RUNTIME: call {{.*}}@tsllvm_rt_iterator_collect(ptr {{.*}})
// RUNTIME: {{^}}}
