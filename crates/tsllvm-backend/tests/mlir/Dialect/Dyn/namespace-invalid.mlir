// RUN: tsllvm-opt %s --verify-diagnostics

func.func @reader(%value: !dyn.value) -> !dyn.value {
  return %value : !dyn.value
}

func.func @install(%namespace: !dyn.value, %key: !dyn.value) {
  // expected-error @+1 {{expected a namespace reader of type}}
  dyn.namespace.export %namespace, %key, @reader
  return
}
