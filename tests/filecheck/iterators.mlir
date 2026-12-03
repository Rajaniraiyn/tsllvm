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

// Check each function independently because LTO can reorder definitions.
// RUN: ir=$(mktemp) && trap 'rm -f "$ir"' EXIT && %tsllvm build %e2e/iterators/iterator-close.js --emit=llvm-ir -O0 -o "$ir" && for prefix in COLLECT COLLECTION PROMISE AGGREGATE; do FileCheck %s --check-prefix="$prefix" < "$ir" || exit 1; done
// COLLECT-LABEL: define {{.*}}@tsllvm_rt_iterator_collect(
// COLLECT-NOT: {{^}}}
// COLLECT: call {{.*}}@iterator_step(ptr {{.*}}, i1 {{.*}}true)
// COLLECTION-LABEL: define {{.*}}@collection_constructor(
// COLLECTION-NOT: {{^}}}
// COLLECTION: call {{.*}}@iterator_step(ptr {{.*}}, i1 {{.*}}true)
// PROMISE-LABEL: define {{.*}}@promise_combine(
// PROMISE-NOT: {{^}}}
// PROMISE: call {{.*}}@iterator_step(ptr {{.*}}, i1 {{.*}}true)
// AGGREGATE-LABEL: define {{.*}}@aggregate_error_call(
// AGGREGATE-NOT: {{^}}}
// AGGREGATE: call {{.*}}@tsllvm_rt_iterator_collect(ptr {{.*}})
// AGGREGATE: {{^}}}
