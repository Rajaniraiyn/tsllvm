// RUN: tsllvm-opt %s --split-input-file --verify-diagnostics

func.func @bad_entry(%v: !dyn.value) -> !dyn.value {
  // expected-error @+1 {{expected a closure entry of type}}
  %r = dyn.closure @bad_entry, "f", "() => 1", 0, false () : () -> !dyn.value
  return %r : !dyn.value
}

// -----

func.func @entry(%s: !dyn.value, %receiver: !dyn.value, %a: !dyn.args, %n: i64, %new_target: !dyn.value) -> !dyn.value {
  return %s : !dyn.value
}

func.func @stack_capture() -> !dyn.value {
  %slot = dyn.local
  // expected-error @+1 {{cannot capture a stack slot}}
  %r = dyn.closure @entry, "f", "() => 1", 0, false (%slot) : (!dyn.ref) -> !dyn.value
  return %r : !dyn.value
}

// -----

func.func @entry(%s: !dyn.value, %receiver: !dyn.value, %a: !dyn.args, %n: i64, %new_target: !dyn.value) -> !dyn.value {
  return %s : !dyn.value
}

func.func @mismatch(%v: !dyn.value) {
  %f = dyn.closure @entry, "f", "() => 1", 0, false (%v) : (!dyn.value) -> !dyn.value
  // expected-error @+1 {{result type must match the captured operand type}}
  %r = dyn.capture %f, 0 : !dyn.ref
  return
}

// -----

func.func @negative_argument(%args: !dyn.args, %count: i64) {
  // expected-error @+1 {{argument index must be nonnegative}}
  %r = dyn.arg %args, %count, -1
  return
}
