// RUN: %tsllvm build %e2e/control/stack-overflow.js --emit llvm-ir -o - | FileCheck %s
// RUN: %tsllvm build %e2e/control/stack-overflow.js --emit llvm-ir --Xllvm=-tsllvm-stack-guards=0 -o - | FileCheck %s --check-prefix=OFF

// A recursive function compares the stack pointer with the thread's limit
// before its first call; its base case returns without checking. Below the
// limit, a sibling call to the overflow thunk raises the RangeError and
// returns the exception token.
// CHECK-LABEL: define internal {{.*}}i64 @tsjs_direct_{{[0-9]+}}(
// CHECK:         ret i64
// CHECK:         %[[SLOT:.*]] = call {{.*}}ptr @llvm.threadlocal.address.p0(ptr {{.*}}@tsllvm_rt_stack_limit)
// CHECK-NEXT:    %[[LIMIT:.*]] = load i64, ptr %[[SLOT]]
// CHECK-NEXT:    %[[SP:.*]] = call ptr @llvm.stackaddress.p0()
// CHECK-NEXT:    %[[WORD:.*]] = ptrtoint ptr %[[SP]] to i64
// CHECK-NEXT:    %[[BELOW:.*]] = icmp ult i64 %[[WORD]], %[[LIMIT]]
// CHECK-NEXT:    br i1 %[[BELOW]], label %stack.overflow, label %stack.ok
// CHECK:       stack.overflow:
// CHECK-NEXT:    %[[THROWN:.*]] = tail call i64 @tsllvm_rt_stack_overflow_thunk()
// CHECK-NEXT:    ret i64 %[[THROWN]]

// A cycle needs one check: mutual recursion checks in only one of its
// functions.
// CHECK-LABEL: define internal {{.*}}i64 @tsjs_even_{{[0-9]+}}(
// CHECK-NOT:     @tsllvm_rt_stack_limit
// CHECK-LABEL: define internal {{.*}}i64 @tsjs_odd_{{[0-9]+}}(
// CHECK:         call {{.*}}@llvm.threadlocal.address.p0(ptr {{.*}}@tsllvm_rt_stack_limit)

// CHECK-LABEL: define internal i64 @tsllvm_rt_stack_overflow_thunk()
// CHECK-NEXT:    call {{.*}}@tsllvm_rt_stack_overflow()
// CHECK-NEXT:    ret i64

// OFF-NOT: @tsllvm_rt_stack_guard(
// OFF-NOT: @tsllvm_rt_stack_overflow_thunk
// OFF-LABEL: define internal {{.*}}i64 @tsjs_direct_{{[0-9]+}}(
// OFF-NOT:   @tsllvm_rt_stack_limit
// OFF:       {{^}}}
