// RUN: tsllvm-opt %s --split-input-file --verify-diagnostics

func.func @unknown_call() {
  // expected-error @+1 {{unknown intrinsic ID 9999}}
  %value = dyn.intrinsic.call 9999 ()
  return
}

// -----

func.func @unknown_identity() {
  // expected-error @+1 {{unknown intrinsic ID 9999}}
  %value = dyn.intrinsic.value 9999
  return
}

// -----

func.func @unknown_watchpoint() {
  // expected-error @+1 {{unknown intrinsic ID 9999}}
  %pristine = dyn.intrinsic.pristine 9999
  return
}

// -----

func.func @internal_identity() {
  // expected-error @+1 {{expected an intrinsic with a JavaScript binding}}
  %value = dyn.intrinsic.value 80
  return
}
