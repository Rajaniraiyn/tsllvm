// RUN: tsllvm-opt %s --split-input-file --verify-diagnostics

// expected-note @+1 {{prior use here}}
func.func @bad_operand(%x: i32) {
  // expected-error @+1 {{use of value '%x' expects different type than prior uses}}
  %r = dyn.binary add %x, %x
  return
}

// -----

func.func @bad_kind(%x: !dyn.value) {
  // expected-error @+2 {{expected ::tsllvm::dyn::BinaryKind to be one of}}
  // expected-error @+1 {{failed to parse Dyn_BinaryKindAttr parameter 'value'}}
  %r = dyn.binary frobnicate %x, %x
  return
}

// -----

func.func @bad_unary(%x: !dyn.value) {
  // expected-error @+2 {{expected ::tsllvm::dyn::UnaryKind to be one of}}
  // expected-error @+1 {{failed to parse Dyn_UnaryKindAttr parameter 'value'}}
  %r = dyn.unary sqrt %x
  return
}

// -----

func.func @bad_error_kind() {
  // expected-error @+2 {{expected ::tsllvm::dyn::ErrorKind to be one of}}
  // expected-error @+1 {{failed to parse Dyn_ErrorKindAttr parameter 'value'}}
  dyn.throw_error UnknownError, "boom"
  return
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

// -----

func.func @return_hole() -> !dyn.value {
  // expected-error @+1 {{binding hole used outside an internal storage or heritage operation}}
  %hole = dyn.hole
  return %hole : !dyn.value
}

// -----

func.func @wrong_exception_return() {
  // expected-error @+1 {{requires a func.func returning a single !dyn.value}}
  dyn.return_exception
}
