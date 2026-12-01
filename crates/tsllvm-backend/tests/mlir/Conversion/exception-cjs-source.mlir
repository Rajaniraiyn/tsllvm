// RUN: %tsllvm build %e2e/control/exception-uncaught-cjs-primitive.cjs --emit=mlir-llvm -o - | FileCheck %s
// RUN: %tsllvm build %e2e/control/exception-uncaught-cjs-primitive.cjs --emit=dyn -o - | FileCheck %s --check-prefix=EXCERPT
// RUN: %tsllvm build %e2e/control/exception-uncaught-iterator.cjs --emit=dyn -o - | FileCheck %s --check-prefix=ITERATOR
// RUN: %tsllvm build %e2e/control/exception-uncaught-event-rejection.cjs --emit=dyn -o - | FileCheck %s --check-prefix=EVENT

// CHECK: llvm.call @tsllvm_rt_exception_site()
// CHECK: llvm.call @tsllvm_rt_take_exception()
// CHECK: llvm.call @tsllvm_rt_resume_raise
// CHECK: llvm.call @tsllvm_rt_raise_at

// EXCERPT: dyn.raise_at {{.*}}, "\0A[[FILE:[^"]*exception-uncaught-cjs-primitive.cjs]]:3\0A\09throw 23n;\0A\09^\0A" loc("[[FILE]]":3:2)

// ITERATOR: dyn.array.invoke {{.*}} "Array.from"
// ITERATOR-DAG: dyn.raise_at {{.*}}, "\0A{{[^"]*}}:10\0A        throw \22close\22;\0A        ^\0A"
// ITERATOR-DAG: dyn.raise_at {{.*}}, "\0A{{[^"]*}}:17\0A  throw 7;\0A  ^\0A"

// EVENT: dyn.raise_at {{.*}}, "\0A[[EVENT_FILE:[^"]*exception-uncaught-event-rejection.cjs]]:8\0A  throw 11;\0A  ^\0A" loc("[[EVENT_FILE]]":8:3)
