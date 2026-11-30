// RUN: tsllvm-opt %s --mem2reg --tsllvm-lower-to-llvm | FileCheck %s --check-prefix=TYPED
// RUN: tsllvm-opt %s --mem2reg '--tsllvm-lower-to-llvm=slot-facts=false' | FileCheck %s --check-prefix=BOXED
// RUN: %tsllvm build %e2e/bindings/scalar-bindings.js --emit=mlir-llvm -o - -C value-encoding=jsc | FileCheck %s --check-prefix=JSC

// TYPED-LABEL: llvm.func @loop(
// TYPED-NOT: llvm.bitcast
// TYPED: llvm.br ^[[HEADER:bb[0-9]+]]({{.*}} : f64, f64, i1)
// TYPED: ^[[HEADER]]({{.*}}: f64, {{.*}}: f64, {{.*}}: i1):
// TYPED-NOT: llvm.bitcast
// TYPED-NOT: llvm.call
// TYPED: llvm.fcmp "olt"
// TYPED: llvm.cond_br
// TYPED-NOT: llvm.bitcast
// TYPED-NOT: llvm.call
// TYPED: llvm.fadd
// TYPED-NOT: llvm.bitcast
// TYPED-NOT: llvm.call
// TYPED: llvm.fcmp "ogt"
// TYPED-NOT: llvm.bitcast
// TYPED-NOT: llvm.call
// TYPED: llvm.fadd
// TYPED-NEXT: llvm.br ^[[HEADER]]({{.*}} : f64, f64, i1)
// TYPED: llvm.bitcast {{.*}} : f64 to i64
// TYPED: llvm.fcmp "uno"
// TYPED: llvm.return
// BOXED-LABEL: llvm.func @loop(
// BOXED: llvm.call @tsllvm_rt_binary_lt
// BOXED: llvm.call @tsllvm_rt_binary_add
// BOXED: llvm.call @tsllvm_rt_unary_inc
func.func @loop() -> !dyn.value {
  %sum = dyn.local
  %index = dyn.local
  %keep = dyn.local
  %initial = dyn.number 2147483647.0
  %zero = dyn.number 0.0
  %limit = dyn.number 5.0
  %yes = dyn.bool true
  dyn.store %initial, %sum
  dyn.store %zero, %index
  dyn.store %yes, %keep
  cf.br ^head
^head:
  %i = dyn.load %index
  %lt = dyn.binary lt %i, %limit
  %test = dyn.truthy %lt
  cf.cond_br %test, ^test_keep, ^done
^test_keep:
  %keep_going = dyn.load %keep
  %again = dyn.truthy %keep_going
  cf.cond_br %again, ^body, ^done
^body:
  %total = dyn.load %sum
  %next = dyn.binary add %total, %i
  %gt = dyn.binary gt %next, %zero
  %inc = dyn.unary inc %i
  dyn.store %next, %sum
  dyn.store %inc, %index
  dyn.store %gt, %keep
  cf.br ^head
^done:
  %result = dyn.load %sum
  return %result : !dyn.value
}

// JSC-LABEL: llvm.func @tsjs_rounded_
// JSC: llvm.br ^[[HEAD:bb[0-9]+]]({{.*}} : f64, f64)
// JSC: ^[[HEAD]](%{{[0-9]+}}: f64 loc({{[^)]*}}), %{{[0-9]+}}: f64 loc({{[^)]*}})):
// JSC-NOT: llvm.bitcast
// JSC-NOT: llvm.call
// JSC: llvm.fcmp "olt"
// JSC-NOT: llvm.bitcast
// JSC-NOT: llvm.call
// JSC: llvm.fadd
// JSC-NOT: llvm.bitcast
// JSC-NOT: llvm.call
// JSC: llvm.{{(cond_)?br}} {{.*}}^[[HEAD]]({{.*}} : f64, f64)
// JSC: llvm.bitcast {{.*}} : f64 to i64
// JSC: llvm.return
