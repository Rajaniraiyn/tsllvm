// RUN: if [ "$(uname -s)" = Linux ]; then %tsllvm build %e2e/heap/cold-path-weights.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=POLL; fi
// RUN: if [ "$(uname -s)" = Linux ]; then %tsllvm build %e2e/objects/literal-cold-misses.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=THUNKS; fi

// POLL: define internal preserve_mostcc void @tsllvm_rt_heap_poll(
// POLL-LABEL: define internal void @tsjs_main(
// POLL: call preserve_mostcc void @tsllvm_rt_heap_poll(

// THUNKS-DAG: define internal preserve_mostcc {{[^@]*}}ptr @heap_alloc_slow(
// THUNKS-DAG: call preserve_mostcc {{.*}}ptr @heap_alloc_slow(
// THUNKS-DAG: define internal preserve_mostcc {{[^@]*}}i64 @get_literal_miss(
// THUNKS-DAG: call preserve_mostcc {{.*}}i64 @get_literal_miss(
// THUNKS-DAG: define internal preserve_mostcc {{[^@]*}}i64 @set_literal_miss(
// THUNKS-DAG: call preserve_mostcc {{.*}}i64 @set_literal_miss(
