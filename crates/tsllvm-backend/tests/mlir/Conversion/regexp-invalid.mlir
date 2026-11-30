// RUN: tsllvm-opt %s --tsllvm-lower-to-llvm --verify-diagnostics

func.func @character_is_not_a_step(%state: !llvm.ptr, %operand: i64) -> i64 {
  // expected-error @+2 {{unknown RegExp matcher action}}
  // expected-error @+1 {{failed to legalize operation 'dyn.regexp.step'}}
  %result = dyn.regexp.step "character" %state, %operand, %operand
  return %result : i64
}
