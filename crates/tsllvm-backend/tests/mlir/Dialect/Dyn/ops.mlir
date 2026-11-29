// RUN: tsllvm-opt %s | tsllvm-opt | FileCheck %s
// RUN: tsllvm-opt %s --emit-bytecode | tsllvm-opt | FileCheck %s

// CHECK: dyn.global @g
dyn.global @g

// CHECK-LABEL: func.func @ops
func.func @ops(%a: !dyn.value) -> !dyn.value {
  // CHECK: dyn.undefined
  %u = dyn.undefined
  // CHECK: dyn.null
  %n0 = dyn.null
  // CHECK: dyn.bool true
  %t = dyn.bool true
  // CHECK: dyn.number 1.5
  %n = dyn.number 1.5
  // CHECK: dyn.number 0x7FF0000000000000
  %inf = dyn.number 0x7FF0000000000000
  // CHECK: dyn.string "h\C3\A9llo"
  %s = dyn.string "h\C3\A9llo"
  // CHECK: dyn.binary add %{{.*}}, %{{.*}}
  %r = dyn.binary add %u, %n
  // CHECK: dyn.unary typeof %{{.*}}
  %ty = dyn.unary typeof %r
  // CHECK: dyn.truthy %{{.*}}
  %c = dyn.truthy %ty
  // CHECK: dyn.is_nullish %{{.*}}
  %nullish = dyn.is_nullish %a
  // CHECK: dyn.local
  %slot = dyn.local
  // CHECK: dyn.store %{{.*}}, %{{.*}}
  dyn.store %a, %slot
  // CHECK: dyn.load
  %l = dyn.load %slot
  // CHECK: dyn.global_ref @g
  %gr = dyn.global_ref @g
  %h = dyn.hole
  // CHECK: dyn.check_init %{{.*}}, "x"
  %ci = dyn.check_init %h, "x"
  // CHECK: dyn.print(%{{.*}}, %{{.*}})
  dyn.print(%s, %l)
  // CHECK: dyn.print(){{$}}
  dyn.print()
  // CHECK-NEXT: dyn.undefined
  %after = dyn.undefined
  return %r : !dyn.value
}

// CHECK-LABEL: func.func @throws
func.func @throws() {
  // CHECK: dyn.throw_error TypeError, "boom"
  dyn.throw_error TypeError, "boom"
  return
}

// CHECK-LABEL: func.func @rethrow(
func.func @rethrow(%value: !dyn.value) -> !dyn.value {
  // CHECK: dyn.raise
  dyn.raise %value
  // CHECK: dyn.take_exception
  %payload = dyn.take_exception
  // CHECK: dyn.exception_token
  %token = dyn.exception_token
  // CHECK: dyn.is_exception
  %threw = dyn.is_exception %token
  cf.cond_br %threw, ^uncaught, ^done
^uncaught:
  // CHECK: dyn.report_exception
  dyn.report_exception
^done:
  return %payload : !dyn.value
}
