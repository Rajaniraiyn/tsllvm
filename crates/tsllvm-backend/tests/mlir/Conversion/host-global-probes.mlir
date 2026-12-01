// RUN: %tsllvm build %e2e/control/host-global-probes.js --emit dyn -o - | FileCheck %s --implicit-check-not=dyn.construct --implicit-check-not=navigator
// RUN: ( ! %tsllvm build "$(dirname %s)/Inputs/reachable-host-global.js" --emit dyn -o - 2>&1 ) | FileCheck %s --check-prefix=REJECT

// CHECK-DAG: dyn.realm.get "TextDecoder", 1
// CHECK-DAG: dyn.string "function"
// CHECK-DAG: dyn.string "object"
// CHECK-DAG: dyn.string "right"
// CHECK-DAG: dyn.string "left"
// REJECT: not supported yet: the global `navigator`
