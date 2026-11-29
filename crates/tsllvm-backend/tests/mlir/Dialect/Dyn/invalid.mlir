// RUN: tsllvm-opt %s --split-input-file --verify-diagnostics

// expected-note @+1 {{prior use here}}
func.func @bad_operand(%x: i32) {
  // expected-error @+1 {{use of value '%x' expects different type than prior uses}}
  %r = dyn.binary add %x, %x
  return
}

// -----

func.func @bad_kind(%x: !dyn.value) {
  // expected-error @+1 {{expected .*BinaryKind}}
  %r = dyn.binary frobnicate %x, %x
  return
}

// -----

func.func @bad_unary(%x: !dyn.value) {
  // expected-error @+1 {{expected .*UnaryKind}}
  %r = dyn.unary sqrt %x
  return
}

// -----

func.func @bad_error_kind() {
  // expected-error @+1 {{expected .*ErrorKind}}
  dyn.throw_error UnknownError, "boom"
}

// -----

func.func @missing_global() {
  // expected-error @+1 {{expected a dyn.global binding for @missing}}
  %r = dyn.global_ref @missing
  return
}

// -----

func.func private @callee()

func.func @wrong_symbol_kind() {
  // expected-error @+1 {{expected a dyn.global binding for @callee}}
  %r = dyn.global_ref @callee
  return
}
