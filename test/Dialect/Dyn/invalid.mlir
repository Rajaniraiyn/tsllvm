// RUN: tsllvm-opt %s --split-input-file --verify-diagnostics

// expected-note @+1 {{prior use here}}
func.func @bad_operand(%x: i32) {
  // expected-error @+1 {{use of value '%x' expects different type than prior uses}}
  %r = dyn.add %x, %x
  return
}
