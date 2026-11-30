// RUN: %tsllvm build --script %e2e/bindings/annex-b-if.js --emit=dyn -o - | FileCheck %s
// RUN: (if %tsllvm parse --strict %e2e/bindings/annex-b-if.js; then exit 1; fi) 2>&1 | FileCheck %s --check-prefix=STRICT

// CHECK-DAG: dyn.closure @tsjs_selected_
// CHECK-DAG: dyn.closure @tsjs_found_
// CHECK-DAG: dyn.closure @tsjs_escaped_
// CHECK-DAG: dyn.closure @tsjs_alreadyDeclared_
// STRICT: error[TSL1001]: Invalid function declaration
