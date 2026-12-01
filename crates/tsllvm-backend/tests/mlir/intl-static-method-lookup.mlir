// RUN: %tsllvm build %e2e/intl/with-provider/static-method-lookup.js --emit dyn -o - | FileCheck %s --implicit-check-not=dyn.intl.supported_locales

// CHECK-DAG: dyn.intl.number_value
// CHECK-DAG: dyn.intl.date_value
// CHECK-DAG: dyn.string "supportedLocalesOf"
