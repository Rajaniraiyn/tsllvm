// RUN: tsllvm-opt %s --tsllvm-insert-stack-guards | FileCheck %s

// An entry the runtime or a closure can call checks the limit first. Its
// local slots stay in the entry block.
// CHECK-LABEL: func.func @public
// CHECK-NEXT:    %[[SLOT:.*]] = dyn.local
// CHECK-NEXT:    %[[SECOND:.*]] = dyn.local
// CHECK-NEXT:    %[[GUARD:.*]] = dyn.stack.guard
// CHECK-NEXT:    %[[EXHAUSTED:.*]] = dyn.is_exception %[[GUARD]]
// CHECK-NEXT:    cf.cond_br %[[EXHAUSTED]], ^[[OVERFLOW:bb[0-9]+]], ^[[BODY:bb[0-9]+]]
// CHECK:       ^[[BODY]]:
// CHECK-NEXT:    dyn.undefined
// CHECK:       ^[[OVERFLOW]]:
// CHECK-NEXT:    dyn.return_exception
func.func @public() -> !dyn.value {
  %slot = dyn.local
  %undefined = dyn.undefined
  dyn.store %undefined, %slot
  %second = dyn.local
  dyn.store %undefined, %second
  return %undefined : !dyn.value
}

// A private function in a direct call cycle checks the limit.
// CHECK-LABEL: func.func private @self
// CHECK-NEXT:    dyn.stack.guard
func.func private @self(%n: !dyn.value) -> !dyn.value {
  %result = func.call @self(%n) : (!dyn.value) -> !dyn.value
  return %result : !dyn.value
}

// Mutual recursion checks in both functions.
// CHECK-LABEL: func.func private @even
// CHECK-NEXT:    dyn.stack.guard
func.func private @even(%n: !dyn.value) -> !dyn.value {
  %result = func.call @odd(%n) : (!dyn.value) -> !dyn.value
  return %result : !dyn.value
}

// CHECK-LABEL: func.func private @odd
// CHECK-NEXT:    dyn.stack.guard
func.func private @odd(%n: !dyn.value) -> !dyn.value {
  %result = func.call @even(%n) : (!dyn.value) -> !dyn.value
  return %result : !dyn.value
}

// A private function with only direct callers and no cycle runs once per
// caller frame, so it keeps a result the lowering can narrow.
// CHECK-LABEL: func.func private @helper
// CHECK-NOT:     dyn.stack.guard
// CHECK:         return
func.func private @helper(%n: !dyn.value) -> !dyn.value {
  return %n : !dyn.value
}

// CHECK-LABEL: func.func private @caller
// CHECK-NOT:     dyn.stack.guard
// CHECK:         return
func.func private @caller(%n: !dyn.value) -> !dyn.value {
  %result = func.call @helper(%n) : (!dyn.value) -> !dyn.value
  return %result : !dyn.value
}

// Without the boxed result there is no way to report the RangeError, and a
// resume entry is checked by the runtime entry that resumes it.
// CHECK-LABEL: func.func @native
// CHECK-NOT:     dyn.stack.guard
// CHECK:         return
func.func @native(%x: f64) -> f64 {
  return %x : f64
}

// CHECK-LABEL: func.func private @resume
// CHECK-NOT:     dyn.stack.guard
// CHECK:         return
func.func private @resume(%n: !dyn.value) -> !dyn.value
    attributes {dyn.resumable_entry} {
  %result = func.call @resume(%n) : (!dyn.value) -> !dyn.value
  return %result : !dyn.value
}

// CHECK-LABEL: func.func @use
func.func @use() -> !dyn.value {
  %undefined = dyn.undefined
  %a = func.call @caller(%undefined) : (!dyn.value) -> !dyn.value
  return %a : !dyn.value
}
