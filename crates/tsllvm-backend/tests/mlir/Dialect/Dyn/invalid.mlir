// RUN: tsllvm-opt %s --split-input-file --verify-diagnostics

// expected-note @+1 {{prior use here}}
func.func @bad_operand(%x: i32) {
  // expected-error @+1 {{use of value '%x' expects different type than prior uses}}
  %r = dyn.binary "add" %x, %x
  return
}

// -----

func.func @bad_kind(%x: !dyn.value) {
  // expected-error @+1 {{unknown binary operator 'frobnicate'}}
  %r = dyn.binary "frobnicate" %x, %x
  return
}

// -----

func.func @bad_unary(%x: !dyn.value) {
  // expected-error @+1 {{unknown unary operator 'sqrt'}}
  %r = dyn.unary "sqrt" %x
  return
}
