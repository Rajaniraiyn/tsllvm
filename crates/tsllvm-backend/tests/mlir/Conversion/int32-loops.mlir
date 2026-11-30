// RUN: tsllvm-opt %s --mem2reg --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=INT
// RUN: tsllvm-opt %s --mem2reg '--tsllvm-lower-to-llvm=slot-facts=false' | FileCheck %s --check-prefix=BOXED
// RUN: %tsllvm build %e2e/bindings/int32-loop-overflow.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=SOURCE

// INT-LABEL: llvm.func @overflow(
// INT: llvm.br ^[[FAST:bb[0-9]+]]({{.*}} : i32, i32)
// INT: ^[[FAST]]({{.*}}: i32, {{.*}}: i32):
// INT-NOT: llvm.call
// INT: llvm.icmp "slt"
// INT: llvm.cond_br
// INT: llvm.intr.sadd.with.overflow
// INT: llvm.intr.sadd.with.overflow
// INT: llvm.cond_br {{.*}}, ^[[RESUME:bb[0-9]+]], ^[[FAST]]({{.*}} : i32, i32)
// INT: ^[[RESUME]]:
// INT: llvm.sitofp {{.*}} : i32 to f64
// INT: llvm.sitofp {{.*}} : i32 to f64
// INT: llvm.br ^[[GENERIC:bb[0-9]+]]({{.*}} : f64, f64)
// INT: ^[[GENERIC]]({{.*}}: f64, {{.*}}: f64):
// INT: llvm.fcmp "olt"
// INT: llvm.fadd
// INT: llvm.br ^[[GENERIC]]({{.*}} : f64, f64)
// BOXED-LABEL: llvm.func @overflow(
// BOXED-NOT: llvm.intr.sadd.with.overflow
// BOXED: llvm.call @tsllvm_rt_binary_add
// BOXED: llvm.return
func.func @overflow() -> !dyn.value {
  %index = dyn.local
  %total = dyn.local
  %zero = dyn.number 0.0
  %limit = dyn.number 5.0
  %initial = dyn.number 2147483646.0
  dyn.store %zero, %index
  dyn.store %initial, %total
  cf.br ^header
^header:
  %i = dyn.load %index
  %sum = dyn.load %total
  %cond = dyn.binary lt %i, %limit
  %again = dyn.truthy %cond
  cf.cond_br %again, ^body, ^exit
^body:
  %next = dyn.binary add %sum, %i
  %inc = dyn.unary inc %i
  dyn.store %next, %total
  dyn.store %inc, %index
  cf.br ^header
^exit:
  return %sum : !dyn.value
}

// SOURCE-LABEL: llvm.func @tsjs_positive_
// SOURCE: llvm.intr.sadd.with.overflow
// SOURCE: llvm.sitofp
// SOURCE: llvm.fadd
// SOURCE-LABEL: llvm.func @tsjs_negative_
// SOURCE: llvm.intr.ssub.with.overflow
// SOURCE-LABEL: llvm.func @tsjs_signedZero_
// SOURCE-NOT: llvm.intr.sadd.with.overflow
// SOURCE: llvm.fcmp "olt"
// SOURCE: llvm.fdiv
