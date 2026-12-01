// RUN: %tsllvm build %e2e/heap/cold-path-weights.js --emit=llvm-ir -O0 -o - | FileCheck %s

// CHECK: define internal {{(preserve_mostcc )?}}void @tsllvm_rt_heap_poll({{.*}}) #[[POLL:[0-9]+]]
// CHECK-LABEL: define internal void @tsjs_main(
// CHECK: call i32 @tsllvm_rt_heap_poll_due()
// CHECK-NEXT: icmp ne i32
// CHECK-NEXT: br i1 {{.*}}, !prof ![[COLLECT:[0-9]+]]
// CHECK: call {{(preserve_mostcc )?}}void @tsllvm_rt_heap_poll(
// CHECK: call i32 @tsllvm_rt_intrinsic_pristine(
// CHECK-NEXT: trunc i32
// CHECK-NEXT: br i1 {{.*}}, !prof ![[GUARD:[0-9]+]]
// CHECK: attributes #[[POLL]] = { {{.*}}cold
// CHECK-DAG: ![[COLLECT]] = !{!"branch_weights", i32 1, i32 2000}
// CHECK-DAG: ![[GUARD]] = !{!"branch_weights", i32 2000, i32 1}
