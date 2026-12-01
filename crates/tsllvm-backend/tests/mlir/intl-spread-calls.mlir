// RUN: %tsllvm build %e2e/intl/with-provider/spread-calls.js --emit dyn -o - | FileCheck %s

// CHECK-DAG: dyn.intl.number_value
// CHECK-DAG: dyn.intl.canonicalizer_value
// CHECK-DAG: dyn.intl.supported_values_value
// CHECK-DAG: dyn.intl.date_value
// CHECK-DAG: dyn.intl.segmenter_value
// CHECK-DAG: dyn.array.spread
// CHECK-DAG: dyn.invoke_spread
// CHECK-DAG: dyn.construct_spread
